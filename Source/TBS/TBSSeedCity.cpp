#include "TBSSeedCity.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "TBSBuilding.h"
#include "TBSCity.h"
#include "TBSInteriors.h"
#include "TBSSeedPlan.h"

namespace
{
	constexpr float Kerb = 0.15f, Slab = 0.16f;
	FString Chosen;

	/** One straight stretch of an outline. Outlines run so that the street is on the left. */
	struct FEdge
	{
		FVector2D P, D, Out;
		float Long = 0, Yaw = 0;
		/** A square outside corner at its end, which a corner piece fills. */
		bool bCorner = false;
	};
	struct FOpening { FVector2D At, Out; };

	TArray<FEdge> Edges(const TArray<FVector2D>& Ring)
	{
		TArray<FEdge> List;
		for (int32 Index = 0; Index < Ring.Num(); ++Index)
		{
			const FVector2D Way = Ring[(Index + 1) % Ring.Num()] - Ring[Index];
			FEdge& Edge = List.AddDefaulted_GetRef();
			Edge.P = Ring[Index];
			Edge.Long = Way.Size();
			Edge.D = Way / Edge.Long;
			Edge.Out = FVector2D(-Edge.D.Y, Edge.D.X);
			Edge.Yaw = FMath::RadiansToDegrees(FMath::Atan2(Edge.Out.Y, Edge.Out.X));
		}
		for (int32 Index = 0; Index < List.Num(); ++Index)
		{
			const FEdge& Next = List[(Index + 1) % List.Num()];
			List[Index].bCorner = FVector2D::CrossProduct(List[Index].D, Next.D) < -0.9 && List[Index].Long > 2.7f && Next.Long > 2.7f;
		}
		return List;
	}

	/** Gathers pieces and boxes, then hands them to one actor. Metres, from the actor's own place. */
	struct FHeap
	{
		const ATBSCity& City;
		TMap<UStaticMesh*, TArray<FTransform>> Facade, Things;
		TMap<TPair<FName, bool>, TArray<FTransform>> Boxes;
		TArray<FTransform> Walls;
		/** Water that only someone who can walk on it may cross. */
		TArray<FTransform> Shores;

		void Box(FName Look, float X, float Y, float Z, float W, float D, float H, bool bSolid = false, float Yaw = 0)
		{
			if (W > 0.004f && D > 0.004f && H > 0.004f) Boxes.FindOrAdd({ Look, bSolid }).Add(FTransform(FRotator(0, Yaw, 0), FVector(X, Y, Z + H / 2) * 100, FVector(W, D, H)));
		}
		/** Stops people and bullets, but is not drawn. */
		void Wall(float X, float Y, float Z, float W, float D, float H, float Yaw = 0)
		{
			Walls.Add(FTransform(FRotator(0, Yaw, 0), FVector(X, Y, Z + H / 2) * 100, FVector(W, D, H)));
		}
		void Thing(FName Name, float X, float Y, float Z, float Yaw, float Scale = 1)
		{
			if (UStaticMesh* Mesh = City.Kit.FindRef(Name)) Things.FindOrAdd(Mesh).Add(FTransform(FRotator(0, Yaw, 0), FVector(X, Y, Z) * 100, FVector(Scale)));
			else ensureMsgf(false, TEXT("the kit has no %s"), *Name.ToString());
		}

		void Give(ATBSBuilding& Actor, bool bBlue = false)
		{
			UStaticMesh* Cube = City.Meshes.FindRef(TEXT("cube"));
			for (const TPair<UStaticMesh*, TArray<FTransform>>& Group : Facade)
			{
				UInstancedStaticMeshComponent* Pieces = Actor.AddPieces(Group.Key, Group.Value, nullptr, false);
				if (!Pieces) continue;
				Pieces->ComponentTags.Add(TEXT("Facade"));
				if (!bBlue) continue;
				const TArray<FStaticMaterial>& Slots = Group.Key->GetStaticMaterials();
				for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
					if (Slots[Slot].MaterialInterface)
						if (UMaterialInterface* Blue = City.Materials.FindRef(Slots[Slot].MaterialInterface->GetFName())) Pieces->SetMaterial(Slot, Blue);
			}
			for (const TPair<UStaticMesh*, TArray<FTransform>>& Group : Things)
			{
				UInstancedStaticMeshComponent* Pieces = Actor.AddPieces(Group.Key, Group.Value, nullptr, false);
				// The hills are too far off for their own shadows, which break into dark patches there.
				if (Pieces && Group.Key == City.Kit.FindRef(TEXT("horizon"))) Pieces->SetCastShadow(false);
			}
			for (const TPair<TPair<FName, bool>, TArray<FTransform>>& Group : Boxes)
			{
				UMaterialInterface* Look = City.Materials.FindRef(Group.Key.Key);
				if (ensureMsgf(Look, TEXT("no material called %s"), *Group.Key.Key.ToString())) Actor.AddPieces(Cube, Group.Value, Look, Group.Key.Value);
			}
			if (Walls.Num()) Actor.AddBlocks(Cube, Walls);
			if (Shores.Num()) Actor.AddBlocks(Cube, Shores, true);
		}
	};

	ATBSBuilding* Raise(UWorld& World, float X, float Y, int32 Site = INDEX_NONE)
	{
		FActorSpawnParameters How;
		How.ObjectFlags = RF_Transient;
		How.bDeferConstruction = true;
		const FTransform Where(FVector(X, Y, 0) * 100);
		ATBSBuilding* Actor = World.SpawnActor<ATBSBuilding>(ATBSBuilding::StaticClass(), Where, How);
		if (Site != INDEX_NONE) Actor->Sites = { Site };
		return Actor;
	}

	float Span(const UStaticMesh* Mesh)
	{
		return FMath::RoundToFloat(-Mesh->GetBoundingBox().Min.Y / 50) / 2;
	}

	/** One storey of wall pieces round an outline, as city_layout.py lays them. Leaves out the pieces where doors go. */
	void Storey(FHeap& Heap, const TArray<FEdge>& Ring, float Z, float Rise, float Stretch, const TArray<TObjectPtr<UStaticMesh>>& Row, UStaticMesh* Corner, FName Post,
		int32 Offset = 0, const TArray<FOpening>* Doors = nullptr, TArray<FTBSWay>* Ways = nullptr)
	{
		if (Row.IsEmpty() || !Row[0]) return;
		for (int32 Index = 0; Index < Ring.Num(); ++Index)
		{
			const FEdge& Edge = Ring[Index];
			const float A = Ring[(Index + Ring.Num() - 1) % Ring.Num()].bCorner ? 1 : 0, B = Edge.bCorner ? 1 : 0, Inner = Edge.Long - A - B;
			const auto At = [&](float Along) { return Edge.P + Edge.D * Along; };
			if (Inner < 1.2f)
			{
				const FVector2D Mid = At(A + Inner / 2) - Edge.Out * 0.1;
				if (Inner > 0.05f) Heap.Box(Post, Mid.X, Mid.Y, Z, 0.3f, Inner + 0.04f, Rise, false, Edge.Yaw);
			}
			else
			{
				int32 Count = FMath::Max(1, FMath::RoundToInt32(Inner / Span(Row[0])));
				float Door = -1;
				if (Doors)
					for (const FOpening& Opening : *Doors)
						if (FMath::Abs((Opening.At - Edge.P) | Edge.Out) < 0.1f && (Opening.Out | Edge.Out) > 0.9f) Door = (Opening.At - Edge.P) | Edge.D;
				// An odd number of pieces puts one in the middle, where the door goes.
				if (Door >= 0 && FMath::Abs(Door - Edge.Long / 2) < 0.1f) Count |= 1;
				const float Wide = Inner / Count;
				for (int32 K = 0; K < Count; ++K)
				{
					const float From = A + K * Wide;
					if (Door >= From && Door < From + Wide && Ways)
					{
						// The surround of a front door: posts, clear panes, a pane above and a canopy.
						const FVector2D Mid = At(From + Wide / 2);
						const float W = FMath::Min(2.4f, Wide - 0.3f), H = FMath::Min(2.7f, Rise - 0.35f), Spare = (Wide - W) / 2 - 0.1f;
						const auto Part = [&](FName Look, float Along, float Low, float Deep, float Across, float Tall, float Forward = 0)
						{
							const FVector2D Spot = Mid + Edge.D * Along + Edge.Out * Forward;
							Heap.Box(Look, Spot.X, Spot.Y, Z + Low, Deep, Across, Tall, false, Edge.Yaw);
						};
						for (const float Side : { -1.f, 1.f })
						{
							Part(TEXT("metal"), Side * (W / 2 + 0.05f), 0, 0.22f, 0.1f, Rise);
							Part(TEXT("glass"), Side * (W / 2 + 0.1f + Spare / 2), 0, 0.06f, Spare, H);
						}
						Part(TEXT("metal"), 0, H, 0.24f, Wide, 0.14f);
						Part(TEXT("glass"), 0, H + 0.14f, 0.06f, Wide, Rise - H - 0.14f);
						Part(TEXT("metal"), 0, H + 0.02f, 1, W + 0.7f, 0.1f, 0.45f);
						FTBSWay& Way = Ways->AddDefaulted_GetRef();
						Way.At = Mid;
						Way.Out = Edge.Out;
						Way.Wide = W;
						Way.High = H;
						continue;
					}
					UStaticMesh* Piece = Row[(K + Offset + Index) % Row.Num()];
					const FVector2D Spot = At(From);
					Heap.Facade.FindOrAdd(Piece).Add(FTransform(FRotator(0, Edge.Yaw, 0), FVector(Spot, Z) * 100, FVector(1, Wide / Span(Piece), Stretch)));
				}
			}
			if (Edge.bCorner && Corner)
			{
				const FVector2D Spot = At(Edge.Long - (Corner->GetBoundingBox().Max.Y > 50 ? 0 : 1));
				Heap.Facade.FindOrAdd(Corner).Add(FTransform(FRotator(0, Edge.Yaw, 0), FVector(Spot, Z) * 100, FVector(1, 1, Stretch)));
			}
		}
	}

	const FTBSFamily* Family(const ATBSCity& City, const TBSSeed::FLot& Lot)
	{
		static const TArray<FName> Tall = { TEXT("green"), TEXT("stone"), TEXT("blue"), TEXT("homes"), TEXT("pale"), TEXT("grid"), TEXT("brick"), TEXT("green"), TEXT("blue") },
			Low = { TEXT("brick"), TEXT("stone"), TEXT("creative"), TEXT("pale"), TEXT("civic") };
		const uint32 N = Lot.Seed >> 4;
		FName Want = Lot.Levels > 4 ? Tall[N % Tall.Num()] : Low[N % Low.Num()];
		if (Lot.Type == 1) Want = TEXT("hotel");
		else if (Lot.Type == 8 && N % 2) Want = TEXT("homes");
		else if (Lot.Type == 3 || Lot.Type == 4) Want = N % 2 ? TEXT("civic") : TEXT("stone");
		const FTBSFamily* Found = City.Families.FindByPredicate([Want](const FTBSFamily& One) { return One.Id == Want; });
		return Found ? Found : City.Families.GetData();
	}

	FTBSSite Building(ATBSCity& City, const TBSSeed::FLot& Lot, int32 Index)
	{
		const float W = Lot.W, D = Lot.D, Roof = Kerb + 4 * Lot.Levels;
		FTBSSite Site;
		Site.Id = FString::Printf(TEXT("%d,%d"), Lot.X, Lot.Y);
		Site.Title = Lot.Name;
		Site.Type = Lot.Type;
		Site.Seed = Lot.Seed;
		Site.At = FVector2D(Lot.X, Lot.Y);
		Site.Roof = Roof;
		Site.bLift = true;
		Site.Lift = FVector2D(4, 0);
		Site.bClassic = true;
		Site.Half = FVector2D(W, D);
		Site.Shape = Lot.Shape;
		for (int32 Level = 0; Level < Lot.Levels; ++Level) Site.Floors.Add(Kerb + 4 * Level);

		const bool bEll = Lot.Shape == TEXT("ell"), bCourt = Lot.Shape == TEXT("court");
		TArray<TArray<FVector2D>> Rings;
		if (bEll) Rings.Add({ { -W, -D }, { -W, D }, { W, D }, { W, 0 }, { 8, 0 }, { 8, -D } });
		else Rings.Add({ { -W, -D }, { -W, D }, { W, D }, { W, -D } });
		if (bCourt) Rings.Add({ { 8, -5 }, { 15, -5 }, { 15, 5 }, { 8, 5 } });
		TArray<FOpening> Doors = { { FVector2D(0, D), FVector2D(0, 1) }, { FVector2D(0, -D), FVector2D(0, -1) } };
		if (Lot.B < 0) Doors.Swap(0, 1);
		if (bCourt) Doors.Add({ FVector2D(8, 0), FVector2D(1, 0) });

		const FTBSFamily& Look = *Family(City, Lot);
		FHeap Heap{ City };
		TArray<FTBSWay> Ways;
		// Enough whole rows to a floor that each stays near its own height.
		const int32 Per = FMath::Max(1, FMath::RoundToInt32(4 / Look.Upper));
		const float Rise = 4.f / Per, Fit = Rise / Look.Upper;
		const auto Walls = [&](const TArray<FEdge>& Ring, float Z, int32 Rows)
		{
			for (int32 Row = 0; Row < Rows; ++Row, Z += Rise)
				Storey(Heap, Ring, Z, Rise, Fit, Look.Rows[Row % Look.Rows.Num()].Pieces, Look.Corner, Look.Post, Row);
			Storey(Heap, Ring, Z, 0.3f, 1, { Look.Trim }, Look.TrimCorner, Look.Post);
			return Z;
		};
		for (const TArray<FVector2D>& Points : Rings)
		{
			const TArray<FEdge> Ring = Edges(Points);
			Storey(Heap, Ring, Kerb, 4, 4 / Look.Ground, { Look.Base }, Look.BaseCorner, Look.Post, 0, &Doors, &Ways);
			if (Look.Middle) Storey(Heap, Ring, Kerb + 4 - 4 / 6.f, 1, 1, { Look.Middle }, Look.MiddleCorner, Look.Post);
			Walls(Ring, Kerb + 4, Per * (Lot.Levels - 1));
			for (const FEdge& Edge : Ring)
			{
				FTBSWall& Wall = Site.Walls.AddDefaulted_GetRef();
				Wall.P = Site.At + Edge.P;
				Wall.Q = Site.At + Edge.P + Edge.D * Edge.Long;
				// Plain walls to walk into, with a hole for the door.
				const auto Block = [&](float From, float To, float Low, float High)
				{
					const FVector2D Mid = Edge.P + Edge.D * (From + To) / 2 - Edge.Out * 0.05;
					if (To - From > 0.02f) Heap.Wall(Mid.X, Mid.Y, Low, 0.1f, To - From, High - Low, Edge.Yaw);
				};
				const FTBSWay* Way = Ways.FindByPredicate([&Edge](const FTBSWay& One)
					{ return FMath::Abs((One.At - Edge.P) | Edge.Out) < 0.1f && (One.Out | Edge.Out) > 0.9f; });
				if (!Way) { Block(0, Edge.Long, 0, Roof); continue; }
				const float At = (Way->At - Edge.P) | Edge.D;
				Block(0, At - Way->Wide / 2, 0, Roof);
				Block(At + Way->Wide / 2, Edge.Long, 0, Roof);
				Block(At - Way->Wide / 2, At + Way->Wide / 2, Kerb + Way->High, Roof);
			}
		}
		for (FTBSWay& Way : Ways)
		{
			Way.At += Site.At;
			Site.Ways.Add(Way);
		}

		// Floors with holes for the stairs and the lift, and the roof.
		static const FName Finish[11] = { TEXT("carpet"), TEXT("carpet"), TEXT("marble"), TEXT("marble"), TEXT("marble"), TEXT("marble"), TEXT("marble"), TEXT("concrete"),
			TEXT("carpet"), TEXT("carpet"), TEXT("concrete") };
		for (int32 Level = 0; Level <= Lot.Levels; ++Level)
		{
			const bool bTop = Level == Lot.Levels;
			const float Z = Kerb + 4 * Level + (Level && !bTop ? 0 : 0.01f);
			const auto Plate = [&](float L, float T, float R, float B)
			{
				Heap.Box(bTop ? FName(TEXT("roof")) : Finish[Lot.Type], (L + R) / 2, (T + B) / 2, Z - 0.02f, R - L, B - T, 0.02f, true);
				if (Level) Heap.Box(TEXT("ceiling"), (L + R) / 2, (T + B) / 2, Z - Slab, R - L, B - T, Slab - 0.02f, true);
			};
			for (const FIntRect& Rect : Lot.Rects)
			{
				// Kept just inside the wall pieces.
				const float L = Rect.Min.X + (Rect.Min.X == -Lot.W ? 0.1f : 0), T = Rect.Min.Y + 0.1f * (Rect.Min.Y == -Lot.D), R = Rect.Max.X - (Rect.Max.X == Lot.W ? 0.1f : 0),
					B = Rect.Max.Y - 0.1f * (Rect.Max.Y == Lot.D);
				float Left = L;
				if (Level && !bTop && Rect.Min.X < 0)
					for (const FVector& Hole : { FVector(-3, 2, 5), FVector(4, 1.65, 1.65) })
					{
						Plate(Left, T, Hole.X - Hole.Y, B);
						// The floor runs up to the lift's doors, so there is no gap to fall through.
						Plate(Hole.X - Hole.Y, T, Hole.X + Hole.Y, Hole.X > 0 ? -1.4f : -Hole.Z);
						Plate(Hole.X - Hole.Y, Hole.Z, Hole.X + Hole.Y, B);
						Left = Hole.X + Hole.Y;
					}
				Plate(Left, T, R, B);
			}
			if (Level + 1 >= Lot.Levels) continue;
			for (int32 Step = 0; Step < 20; ++Step)
				Heap.Box(TEXT("concrete"), -3, -4.75f + Step * 0.5f, Z + Step * 0.2f, 3.58f, 0.5f, 0.2f, true);
		}
		// The stairwell is there on every storey, so looking up or down it never shows an empty shell.
		for (const float Side : { -1.f, 1.f }) Heap.Box(TEXT("plaster"), -3 + Side * 1.89f, 0, Kerb, 0.2f, 10, 4 * Lot.Levels - Slab, true);
		Heap.Box(TEXT("plaster"), -3, 5, Kerb, 3.98f, 0.12f, 3.8f, true);
		Heap.Box(TEXT("plaster"), -3, -5, Roof - 4, 3.98f, 0.12f, 3.8f, true);

		// Taller buildings carry a closed upper part, one metre in from the edge.
		if (Lot.Shape == TEXT("block") && Lot.Levels >= 5)
		{
			const float X = W - 1, Y = D - 1, Tall = 65 * (0.18f + (Lot.Seed % 7) * 0.06f);
			const float Top = Walls(Edges({ { -X, -Y }, { -X, Y }, { X, Y }, { X, -Y } }), Roof, FMath::Max(1, FMath::RoundToInt32(Tall / Rise)));
			Heap.Box(TEXT("roof"), 0, 0, Top - 0.1f, 2 * X - 0.2f, 2 * Y - 0.2f, 0.1f, true);
			Heap.Wall(0, 0, Roof, 2 * X, 2 * Y, Top - Roof);
			Heap.Thing(TEXT("roof_unit"), -X / 2, 0, Top, 90 * (Lot.Seed % 4));
			Heap.Thing(TEXT("roof_unit2"), X / 2, Y / 3, Top, 90 * (Lot.Seed / 4 % 4));
		}
		else
		{
			Heap.Thing(TEXT("roof_unit"), -W / 2, D / 3, Roof + 0.01f, 90 * (Lot.Seed % 4));
			if (Lot.Levels > 2) Heap.Thing(TEXT("roof_tank"), -W / 2, -D / 2, Roof + 0.01f, 90 * (Lot.Seed / 4 % 4));
		}
		ATBSBuilding* Actor = Raise(*City.GetWorld(), Lot.X, Lot.Y, Index);
		Heap.Give(*Actor, Look.bBlue);
		Actor->FinishSpawning(Actor->GetActorTransform());
		Site.Settle();
		return Site;
	}

	void Streets(ATBSCity& City, const TBSSeed::FPlan& Plan)
	{
		FHeap Ground{ City }, Things{ City };
		Ground.Thing(TEXT("asphalt"), 0, 0, 0, 0);
		Ground.Wall(0, 0, -1, 1100, 1100, 1);
		for (const TBSSeed::FBlock& Block : Plan.Blocks)
		{
			Ground.Box(TEXT("pavement"), Block.X, Block.Y, 0.01f, Block.W, Block.D, Kerb - 0.01f, true);
			TBSSeed::FStream Parked(FString::Printf(TEXT("%s/parked/%d/%d"), *Plan.Seed, Block.X, Block.Y));
			for (const float Side : { -1.f, 1.f })
				for (const bool bAlongX : { true, false })
				{
					const float Long = bAlongX ? Block.W : Block.D, Edge = (bAlongX ? Block.D : Block.W) / 2.f;
					const auto Stripe = [&](FName Look, float Offset, float Low, float Across, float L, float Thick, float Wide)
					{
						const float U = Side * Across;
						Ground.Box(Look, Block.X + (bAlongX ? Offset : U), Block.Y + (bAlongX ? U : Offset), Low, bAlongX ? L : Wide, bAlongX ? Wide : L, Thick);
					};
					Stripe(TEXT("kerb"), 0, 0, Edge - 0.15f, Long + 0.02f, Kerb + 0.008f, 0.32f);
					Stripe(TEXT("yellow"), 0, 0, Edge + 9.83f, Long, 0.012f, 0.14f);
					for (const float End : { -1.f, 1.f }) Stripe(TEXT("tactile"), End * (Long / 2 - 3), Kerb, Edge - 0.9f, 3, 0.012f, 0.8f);
					for (float K = 4; K < Long - 1; K += 8) Stripe(TEXT("paint"), K - Long / 2, 0, Edge + 5, 4, 0.012f, 0.14f);
					for (float K = -8; K <= 8; K += 2) Stripe(TEXT("paint"), Long / 2 + 2, 0, Edge + 10 + K, 3, 0.012f, 1);
					// Parked cars along the kerb. The mission's two avenues stay clear.
					const float Line = (bAlongX ? Block.Y : Block.X) + Side * (Edge + 10);
					for (float K = -Long / 2 + 12; K < Long / 2 - 12; K += 7.2f)
					{
						const double Roll = Parked.Next(), Kind = Parked.Next(), Lean = Parked.Next();
						if (Roll > 0.36 || City.Cars.IsEmpty()) continue;
						const float Across = Side * (Edge + 1.35f);
						const FVector2D Spot(Block.X + (bAlongX ? K : Across), Block.Y + (bAlongX ? Across : K));
						if (FMath::Abs(Line) < 1 && FMath::Max(FMath::Abs(Spot.X), FMath::Abs(Spot.Y)) < 160) continue;
						const float Yaw = (bAlongX ? 90 : 0) + (Side > 0 ? 180 : 0) + float(Lean - 0.5) * 3;
						const FTransform Where(FRotator(0, Yaw, 0), FVector(Spot, 0.01) * 100);
						const FTBSCar& Car = City.Cars[FMath::Min(City.Cars.Num() - 1, FMath::FloorToInt32(Kind * City.Cars.Num()))];
						for (int32 Part = 0; Part < Car.Parts.Num(); ++Part) Things.Things.FindOrAdd(Car.Parts[Part]).Add(Car.Places[Part] * Where);
						Things.Wall(Spot.X, Spot.Y, 0, 1.95f, 4.7f, 1.45f, Yaw);
					}
				}
		}
		const auto Tree = [&](double X, double Y, double Size)
		{
			Things.Thing(Size * 7 - FMath::FloorToDouble(Size * 7) < 0.5 ? TEXT("tree1") : TEXT("tree2"), X, Y, Kerb, float(Size * 360), 0.75f + 0.4f * float(Size));
			Things.Wall(X, Y, 0, 0.42f, 0.42f, 5);
		};
		const auto Pole = [&](FName Name, float X, float Y, float Yaw)
		{
			Things.Thing(Name, X, Y, Kerb, Yaw);
			Things.Wall(X, Y, 0, 0.32f, 0.32f, 7.5f);
			if (Name == TEXT("signal")) City.Streets.Poles.Add({ FVector(X, Y, Kerb) * 100, Yaw });
		};
		const auto Bench = [&](float X, float Y, float Yaw)
		{
			Things.Thing(TEXT("bench"), X, Y, Kerb, Yaw);
			Things.Wall(X, Y, 0, 0.8f, 2.1f, 0.95f, Yaw);
		};
		for (const TBSSeed::FTile& Tile : Plan.Tiles)
		{
			const float X = Tile.X, Y = Tile.Y;
			TBSSeed::FStream Random(FString::Printf(TEXT("trees/%u"), Tile.Salt));
			for (const float A : { -1.f, 1.f })
				for (const float B : { -1.f, 1.f })
				{
					const double Tx = X + A * 36.6, Ty = Y + B * 20;
					Tree(Tx, Ty, Tile.Salt ? Random.Next() : FMath::Abs(FMath::Sin(Tx * 21 + Ty * 57)));
					if (Tile.Land != TEXT("park")) continue;
					Ground.Box(TEXT("grass"), X + A * 17, Y + B * 17, Kerb - 0.05f, 29, 29, 0.065f);
					for (int32 Index = 0; Index < 6; ++Index)
					{
						const double Px = X + A * (6 + Index % 3 * 9 + Random.Next() * 4), Py = Y + B * (8 + Index / 3 * 12 + Random.Next() * 6);
						Tree(Px, Py, Random.Next());
					}
					Bench(X + A * 12, Y + B * 3, -90 * B);
				}
			if (Tile.Land == TEXT("park"))
				for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, 1) })
				{
					// Two triangles for each lawn on the radar, corner by corner.
					for (const float B : { -1.f, 1.f })
					{
						const FVector2D Mid(X + Corner.X * 17, Y + B * 17);
						const FVector2D P[4] = { Mid + FVector2D(-14.5, -14.5), Mid + FVector2D(14.5, -14.5), Mid + FVector2D(14.5, 14.5), Mid + FVector2D(-14.5, 14.5) };
						for (const int32 I : { 0, 1, 2, 0, 2, 3 }) City.Parks.Add(P[I] * 100);
					}
				}
			if (Tile.Land == TEXT("harbor"))
			{
				// An enclosed marina with a central pier and a quay round it.
				for (const float Side : { -1.f, 1.f })
				{
					Ground.Box(TEXT("water"), X + Side * 16, Y, Kerb - 0.05f, 28, 60, 0.07f);
					Things.Shores.Add(FTransform(FRotator::ZeroRotator, FVector(X + Side * 16, Y, 2) * 100, FVector(28, 60, 4)));
					for (const float S : { -1.f, 1.f })
					{
						Ground.Box(TEXT("kerb"), X + Side * 16, Y + S * 30, Kerb, 28, 0.36f, 0.45f);
						Ground.Box(TEXT("kerb"), X + Side * 16 + S * 14, Y, Kerb, 0.36f, 60, 0.45f);
					}
					for (float K = -24; K <= 24; K += 8)
					{
						Ground.Box(TEXT("metal"), X + Side * 1.8f, Y + K, Kerb, 0.35f, 0.35f, 1.05f, true);
						Ground.Box(TEXT("yellow"), X + Side * 1.8f, Y + K, Kerb + 0.9f, 0.39f, 0.39f, 0.17f);
					}
				}
				for (int32 K = -30; K < 30; ++K) Ground.Box(TEXT("timber"), X, Y + K + 0.5f, Kerb, 3.7f, 0.96f, 0.02f);
			}
			// Street furniture stands where the browser game has it.
			for (const float S : { -1.f, 1.f })
			{
				const float Edge = X + S * 38, Out = S > 0 ? 0 : 180;
				const bool bAvenue = Plan.RoadsX.Contains(Tile.X + int32(S) * 50), bStreet = Plan.RoadsY.Contains(Tile.Y + int32(S) * 50);
				Pole(TEXT("lamp"), Edge, Y, Out);
				Pole(TEXT("lamp"), X + 10 * S, Y + S * 38, S * 90);
				if (bAvenue && bStreet) Pole(TEXT("signal"), Edge, Y + S * 36, Out);
				if (bStreet && Plan.RoadsX.Contains(Tile.X - int32(S) * 50)) Pole(TEXT("signal"), X - S * 36, Y + S * 38, S * 90);
				Bench(Edge, Y + S * 25, Out);
				Things.Thing(TEXT("hydrant"), X + S * 39, Y - S * 32, Kerb, 0);
				Things.Wall(X + S * 39, Y - S * 32, 0, 0.5f, 0.5f, 1.05f);
				if (bAvenue)
				{
					Things.Thing(TEXT("stop"), Edge, Y - S * 14, Kerb, Out);
					Things.Wall(Edge, Y - S * 14, 0, 0.3f, 4.2f, 2.7f, Out);
				}
			}
			for (const TBSSeed::FLot& Lot : Tile.Lots)
			{
				const float Side = Lot.Seed % 2 ? 7 : -7, Face = Lot.B;
				Things.Thing(TEXT("planter"), Lot.X + Side, Lot.Y + Face * (Lot.D + 4.5f), Kerb, 0);
				Things.Wall(Lot.X + Side, Lot.Y + Face * (Lot.D + 4.5f), 0, 1.35f, 1.35f, 0.8f);
				if (Lot.Shape == TEXT("court"))
				{
					Ground.Box(TEXT("water"), Lot.X + 11.5f, Lot.Y, Kerb, 5, 4, 0.22f);
					for (const float S : { -1.f, 1.f })
					{
						Ground.Box(TEXT("concrete"), Lot.X + 11.5f + S * 2.55f, Lot.Y, Kerb, 0.1f, 4.2f, 0.27f, true);
						Ground.Box(TEXT("concrete"), Lot.X + 11.5f, Lot.Y + S * 2.05f, Kerb, 5, 0.1f, 0.27f, true);
						Things.Thing(TEXT("planter"), Lot.X + 11.5f, Lot.Y + S * 3.4f, Kerb, 0);
					}
				}
				if (Lot.Shape == TEXT("ell")) Things.Thing(TEXT("planter"), Lot.X + 12, Lot.Y - 6, Kerb, 0);
			}
		}
		// Beyond the edge of the district, where nobody can go: the same grid of streets with plain buildings, then hills.
		TBSSeed::FStream Far(Plan.Seed + TEXT("/skyline"));
		const auto Stand = [&Things, &Far](const TArray<TObjectPtr<UStaticMesh>>& From, float X, float Y)
		{
			if (UStaticMesh* Mesh = From[FMath::Min(From.Num() - 1, FMath::FloorToInt32(Far.Next() * From.Num()))])
				Things.Things.FindOrAdd(Mesh).Add(FTransform(FRotator(0, 90 * FMath::FloorToInt32(Far.Next() * 4), 0), FVector(X, Y, 0) * 100));
		};
		Things.Thing(TEXT("horizon"), 0, 0, 0, 0);
		constexpr int32 Reach = 15;
		for (int32 I = -Reach; I < Reach && City.Skyline.Num() && City.Suburb.Num(); ++I)
			for (int32 J = -Reach; J < Reach; ++J)
			{
				const float X = I * 100 + 50, Y = J * 100 + 50, Away = FMath::Max(FMath::Abs(X), FMath::Abs(Y));
				if (Away < 500) continue;
				Ground.Box(TEXT("pavement"), X, Y, 0.01f, 80, 80, Kerb - 0.01f);
				if (Far.Next() < FMath::GetMappedRangeValueClamped(FVector2f(550, 1100), FVector2f(0.4f, 0.03f), Away)) { Stand(City.Skyline, X, Y); continue; }
				for (const float A : { -1.f, 1.f }) for (const float B : { -1.f, 1.f }) if (Far.Next() < 0.88) Stand(City.Suburb, X + A * 20, Y + B * 20);
			}
		for (FHeap* Heap : { &Ground, &Things })
		{
			ATBSBuilding* Actor = Raise(*City.GetWorld(), 0, 0);
			Heap->Give(*Actor);
			Actor->FinishSpawning(Actor->GetActorTransform());
		}
	}
}

void TBSSeedCity::Want(const FString& Seed)
{
	Chosen = TBSSeed::Normalize(Seed);
}

FString TBSSeedCity::Wanted()
{
	FString Asked = Chosen;
	if (Asked.IsEmpty()) FParse::Value(FCommandLine::Get(), TEXT("TBSSeed="), Asked);
	return TBSSeed::Normalize(Asked);
}

void TBSSeedCity::Build(ATBSCity& City, const FString& Seed)
{
	const double Began = FPlatformTime::Seconds();
	const TBSSeed::FPlan Plan = TBSSeed::Make(Seed);
	if (!ensureMsgf(City.Families.Num(), TEXT("the city has no wall families"))) return;
	City.Roads.Reset();
	City.RoadWidths.Reset();
	City.Parks.Reset();
	City.Sites.Reset();
	City.Streets = FTBSStreets();
	City.Streets.Stop = 1600;
	for (const TBSSeed::FBlock& Block : Plan.Blocks)
	{
		// Between the walls and the trees.
		const FVector2D Half(Block.W / 2. - 4.7, Block.D / 2. - 4.7), At(Block.X, Block.Y);
		FTBSTrail& Walk = City.Streets.Walks.AddDefaulted_GetRef();
		Walk.bLoop = true;
		for (const FVector2D& Corner : { FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1) }) Walk.Points.Add((At + Half * Corner) * 100);
	}
	for (const bool bAlongX : { true, false })
		for (const int32 Road : bAlongX ? Plan.RoadsY : Plan.RoadsX)
		{
			if (FMath::Abs(Road) >= 500) continue;
			FTBSTrail& Route = City.Streets.Routes.AddDefaulted_GetRef();
			Route.Width = 1030;
			Route.Points = bAlongX ? TArray<FVector2D>{ FVector2D(-50000, Road * 100), FVector2D(50000, Road * 100) } : TArray<FVector2D>{ FVector2D(Road * 100, -50000), FVector2D(Road * 100, 50000) };
			if (!bAlongX) for (const int32 Y : Plan.RoadsY) if (FMath::Abs(Y) < 500) City.Streets.Junctions.Add(FVector2D(Road, Y) * 100);
		}
	for (const int32 X : Plan.RoadsX) City.Roads.Add(FVector4(X, -510, X, 510) * 100);
	for (const int32 Y : Plan.RoadsY) City.Roads.Add(FVector4(-510, Y, 510, Y) * 100);
	City.RoadWidths.Init(2000, City.Roads.Num());
	City.PlaceName = Plan.bClassic ? FString(TEXT("CENTRAL DISTRICT")) : TEXT("SEED  \u00B7  ") + Plan.Seed;
	for (const TBSSeed::FTile& Tile : Plan.Tiles)
		for (const TBSSeed::FLot& Lot : Tile.Lots) City.Sites.Add(Building(City, Lot, City.Sites.Num()));
	Streets(City, Plan);
	UE_LOG(LogTemp, Display, TEXT("seeds: %s stands, %d buildings in %.0f ms"), *Plan.Seed, City.Sites.Num(), (FPlatformTime::Seconds() - Began) * 1000);
}
