#include "TBSSite.h"

namespace
{
	constexpr float Slab = 0.16f;

	/** Gathers a storey's pieces. Lengths are metres; X and Y are the browser game's x and z. */
	struct FMaker
	{
		const FTBSSite& Site;
		const int32 Floor;
		const float High;
		FTBSStorey& Out;
		const TArray<FTBSWall>& Outline;
		int32 Stock;
		/** The outer walls by the 4 m strips they cross from north to south, so a palace with 1,500 walls is quick to ask. */
		TArray<TArray<int32>> Strips;
		double North = 1e12;

		FMaker(const FTBSSite& InSite, int32 InFloor, FTBSStorey& InOut)
			: Site(InSite), Floor(InFloor), High(InSite.Height(InFloor) - Slab), Out(InOut), Outline(InSite.Outline(InFloor)), Stock(int32(InSite.Seed % 997) + InFloor * 7)
		{
			double South = -1e12;
			for (const FTBSWall& Wall : Outline)
			{
				North = FMath::Min3(North, Wall.P.Y, Wall.Q.Y);
				South = FMath::Max3(South, Wall.P.Y, Wall.Q.Y);
			}
			if (Outline.Num()) Strips.SetNum(int32((South - North) / 4) + 1);
			for (int32 Index = 0; Index < Outline.Num(); ++Index)
				for (int32 Strip = int32((FMath::Min(Outline[Index].P.Y, Outline[Index].Q.Y) - North) / 4); Strip <= int32((FMath::Max(Outline[Index].P.Y, Outline[Index].Q.Y) - North) / 4); ++Strip)
					Strips[Strip].Add(Index);
		}
		/** The same answer as FTBSSite::Contains. */
		bool Holds(const FVector2D& Place) const
		{
			bool bIn = false;
			const int32 Strip = FMath::FloorToInt32((Place.Y - North) / 4);
			if (!Strips.IsValidIndex(Strip)) return false;
			for (const int32 Index : Strips[Strip])
			{
				const FTBSWall& Wall = Outline[Index];
				if ((Wall.P.Y > Place.Y) == (Wall.Q.Y > Place.Y)) continue;
				if (Place.X < Wall.P.X + (Wall.Q.X - Wall.P.X) * (Place.Y - Wall.P.Y) / (Wall.Q.Y - Wall.P.Y)) bIn = !bIn;
			}
			return bIn;
		}

		/** A box by its middle, standing on Z. */
		void Box(FName Look, float X, float Y, float Z, float W, float D, float H, bool bSolid = true, float Yaw = 0)
		{
			if (W > 0.01f && D > 0.01f && H > 0.005f) Out.Blocks.Add({ Look, FVector(X, Y, Z + H / 2), FVector(W, D, H), Yaw, bSolid });
		}
		void Put(FName Kind, float X, float Y, float Facing = 0, float Z = 0, float Scale = 1, bool bSolid = true)
		{
			Out.Things.Add({ Kind, FVector(X, Y, Z), Facing, FVector(Scale), bSolid });
		}
		void Lamp(float X, float Y, float Long, float Wide, float Lumens = 110000, float Reach = 9)
		{
			Box(TEXT("lamp"), X, Y, High - 0.05f, Long, Wide, 0.04f, false);
			Out.Lamps.Add({ FVector(X, Y, High - 0.09f), FVector2D(Long, Wide), Lumens, Reach });
		}
		bool Inside(float X, float Y, float Margin = 0) const
		{
			for (const FVector2D& Way : { FVector2D(0, 0), FVector2D(Margin, 0), FVector2D(-Margin, 0), FVector2D(0, Margin), FVector2D(0, -Margin) })
				if (!Holds(Site.ToWorld(FVector2D(X, Y) + Way))) return false;
			return true;
		}
		int32 Pick(int32 Count) { return Count ? (Stock = (Stock * 31 + 17) % 9973) % Count : 0; }

		/** Boards round a spine, with goods on both sides, as long as Long along X. */
		void Shelves(float X, float Y, float Long, int32 Type)
		{
			if (Type == 5)
			{
				// Clothes on rails, with folded piles below.
				const int32 Bays = FMath::Max(1, FMath::RoundToInt32(Long / 2.05f));
				for (int32 Bay = 0; Bay < Bays; ++Bay)
				{
					const float At = X + ((Bay + 0.5f) / Bays - 0.5f) * Long;
					Put(TEXT("rail"), At, Y, 0);
					Put(Pick(2) ? TEXT("clothes") : TEXT("clothes2"), At, Y, 90, 0.72f, 0.55f, false);
					for (const float Side : { -0.5f, 0.5f }) Put(Pick(2) ? TEXT("pants") : TEXT("stack"), At + Side, Y, 0, 0.18f, 1, false);
				}
				return;
			}
			Box(TEXT("metal"), X, Y, 0, Long, 0.05f, 1.75f);
			for (int32 Tier = 0; Tier < 4; ++Tier)
			{
				const float Z = 0.12f + Tier * 0.45f;
				Box(TEXT("timber"), X, Y, Z - 0.04f, Long, 0.86f, 0.04f);
				if (Type == 10) continue;
				static const FName Food[] = { TEXT("food1"), TEXT("food2"), TEXT("food3"), TEXT("food4"), TEXT("food5"), TEXT("food6"), TEXT("bottle"), TEXT("soda") };
				const FName Goods = Tier == 2 && Pick(3) == 0 ? FName(TEXT("bookrow")) : Food[Pick(8)];
				const float Step = Goods == TEXT("bookrow") ? 0.66f : 0.27f;
				const int32 Count = FMath::FloorToInt32((Long - 0.1f) / Step);
				for (int32 Index = 0; Index < Count; ++Index)
					for (const float Side : { -0.24f, 0.24f })
						Put(Goods, X + (Index - (Count - 1) * 0.5f) * Step, Y + Side, 90, Z, 1, false);
			}
			if (Type == 10)
				for (float At = -Long / 2 + 0.8f; At < Long / 2 - 0.4f; At += 1.55f)
				{
					Box(TEXT("card"), X + At, Y, 0.12f, 1.2f, 0.8f, 0.4f);
					if (Pick(3)) Box(TEXT("card"), X + At, Y, 1.02f, 1.1f, 0.78f, 0.4f, false);
				}
		}
		void Till(float X, float Y, float Facing)
		{
			Put(TEXT("counter"), X, Y, Facing);
			Put(TEXT("till"), X, Y, Facing, 1.1f, 1, false);
		}
		void Bed(float X, float Y)
		{
			Box(TEXT("timber"), X, Y - 1.5f, 0.05f, 2.05f, 2.75f, 0.3f);
			Box(TEXT("white"), X, Y - 1.5f, 0.35f, 1.95f, 2.65f, 0.24f);
			Box(TEXT("cloth_blue"), X, Y - 1.05f, 0.59f, 2.02f, 1.75f, 0.06f, false);
			for (const float Side : { -0.48f, 0.48f }) Box(TEXT("white"), X + Side, Y - 2.5f, 0.59f, 0.72f, 0.44f, 0.13f, false);
			Box(TEXT("timber"), X, Y - 2.93f, 0, 2.15f, 0.1f, 1.15f);
		}
		void Dining(float X, float Y, bool bRound)
		{
			Put(bRound ? TEXT("round_table") : TEXT("dining_table"), X, Y);
			for (const float Side : { -1.f, 1.f })
				for (const float At : bRound ? TArray<float>{ 0 } : TArray<float>{ -0.5f, 0.5f })
				{
					Put(bRound ? TEXT("round_chair") : TEXT("dining_chair"), X + At, Y + Side * (bRound ? 0.95f : 0.82f), -90 * Side);
					Put(TEXT("plate"), X + At, Y + Side * (bRound ? 0.4f : 0.28f), 0, bRound ? 0.78f : 0.8f, 1, false);
					Put(TEXT("mug"), X + At + 0.24f, Y + Side * 0.24f, 40, bRound ? 0.78f : 0.8f, 1, false);
				}
		}
		/** A worktop along X with a hood, an oven and a fridge. */
		void Kitchen(float X, float Y)
		{
			Put(TEXT("kitchen_sink"), X - 1.1f, Y - 2.6f, 90);
			Put(TEXT("kitchen"), X + 0.95f, Y - 2.6f, 90);
			Put(TEXT("coffee_machine"), X + 0.6f, Y - 2.7f, 90, 1.0f, 1, false);
			Put(TEXT("oven"), X + 1.4f, Y - 2.6f, 90, 1.0f, 0.75f, false);
			Put(TEXT("fridge"), X - 2.4f, Y + 2.8f, -90);
			Box(TEXT("steel"), X + 0.95f, Y - 2.6f, 2.3f, 1.9f, 0.9f, 0.45f, false);
			Box(TEXT("steel"), X + 0.3f, Y + 2.6f, 0, 3.4f, 0.9f, 0.92f);
			for (int32 Index = 0; Index < 5; ++Index) Put(TEXT("plate"), X - 0.7f + 0.4f * Index, Y + 2.6f, 0, 0.92f, 1, false);
		}
		void Restroom(float X, float Y)
		{
			Box(TEXT("timber"), X, Y - 2.9f, 0.45f, 2.6f, 0.6f, 0.42f);
			Box(TEXT("steel"), X, Y - 3.35f, 1.1f, 2.5f, 0.03f, 1.0f, false);
			for (const float Side : { -1.f, 1.f })
			{
				Box(TEXT("white"), X + Side * 0.7f, Y - 2.9f, 0.87f, 0.6f, 0.42f, 0.1f, false);
				Box(TEXT("white"), X + Side, Y + 2.2f, 0, 0.42f, 0.66f, 0.42f);
				Box(TEXT("white"), X + Side, Y + 2.7f, 0, 0.42f, 0.22f, 0.86f);
			}
			Box(TEXT("plaster"), X, Y + 2.2f, 0, 0.1f, 2.4f, 2.1f);
		}
		void Desk(float X, float Y, float Side)
		{
			const float Facing = Side > 0 ? 0 : 180;
			Put(TEXT("desk"), X, Y, Facing);
			// The desk is L-shaped: its long top is the 0.7 m on the side of the chair.
			Put(TEXT("monitor"), X + Side * 0.43f, Y, Facing, 0.81f, 1, false);
			Put(TEXT("chair"), X + Side * 1.15f, Y + 0.1f, Facing + 180 + (Pick(3) - 1) * 20);
		}
		void Lounge(float X, float Y, float Facing)
		{
			const FVector2D Way = FVector2D(1, 0).GetRotated(Facing);
			Put(TEXT("sofa"), X, Y, Facing);
			Put(TEXT("coffee"), X + Way.X * 1.35f, Y + Way.Y * 1.35f, Facing);
		}
		void Plant(float X, float Y, float Scale = 0.62f)
		{
			Put(TEXT("pot"), X, Y);
			Put(TEXT("shrub"), X, Y, 37 * (X + Y), 0.62f, Scale, false);
		}

		/** The inside of the outer walls: windows where there is a street, plaster where a neighbour stands. */
		void Shell()
		{
			const float Low = Floor ? 0.12f : 0.3f, Head = High - (High > 4 ? 0.9f : 0.35f);
			for (const FTBSWall& Wall : Outline)
			{
				const FVector2D P = Site.ToLocal(Wall.P), Q = Site.ToLocal(Wall.Q), Way = Q - P;
				const float Long = Way.Size();
				if (Long < 0.05f) continue;
				const FVector2D Dir = Way / Long, In(Dir.Y, -Dir.X);
				const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
				const auto Piece = [&](FName Look, float From, float To, float Z0, float Z1, float Thick, bool bSolid, float Deep = 0.14f)
				{
					const FVector2D Mid = P + Dir * (From + To) / 2 + In * Deep;
					Box(Look, Mid.X, Mid.Y, Z0, To - From, Thick, Z1 - Z0, bSolid, Yaw);
				};
				const auto Stretch = [&](float From, float To)
				{
					if (To - From < 0.03f) return;
					if (Wall.Top > Site.Floors[Floor] + 0.6f * High || To - From < 0.5f)
					{
						Piece(TEXT("plaster"), From, To, 0, High, 0.14f, true);
						return;
					}
					Piece(TEXT("plaster"), From, To, 0, Low, 0.14f, true);
					Piece(TEXT("plaster"), From, To, Head, High, 0.14f, true);
					Piece(TEXT("glass"), From, To, Low, Head, 0.02f, true);
					if (Floor) Piece(TEXT("film"), From, To, Low, Head, 0.005f, false, 0.17f);
					const int32 Count = FMath::Max(1, FMath::RoundToInt32((To - From) / 2.4f));
					for (int32 Index = 0; Index <= Count; ++Index)
					{
						const float At = FMath::Clamp(From + (To - From) * Index / Count, From + 0.035f, To - 0.035f);
						Piece(TEXT("metal"), At - 0.035f, At + 0.035f, Low, Head, 0.14f, false);
					}
				};
				// Leave the doorway open.
				float From = 0;
				if (!Floor)
					for (const FTBSWay& Door : Site.Ways)
					{
						const FVector2D At = Site.ToLocal(Door.At) - P;
						const float Along = At | Dir;
						if (FMath::Abs(At | In) > 0.4f || Along < 0 || Along > Long) continue;
						Stretch(From, Along - Door.Wide / 2 - 0.1f);
						Piece(TEXT("plaster"), FMath::Max(From, Along - Door.Wide / 2 - 0.1f), FMath::Min(Long, Along + Door.Wide / 2 + 0.1f), Door.High + 0.14f, High, 0.14f, true);
						From = Along + Door.Wide / 2 + 0.1f;
					}
				Stretch(From, Long);
			}
		}

		/** The walls round the lift. Its doors face the browser game's -z. */
		void Shaft()
		{
			if (!Site.bLift) return;
			const float X = Site.Lift.X, Y = Site.Lift.Y, Top = FMath::Min(2.42f, High - 0.05f);
			for (const float Side : { -1.f, 1.f })
			{
				Box(TEXT("plaster"), X + Side * 1.56f, Y + 0.02f, 0, 0.16f, 3.2f, High);
				Box(TEXT("steel"), X + Side * 1.24f, Y - 1.56f, 0, 0.8f, 0.16f, Top);
			}
			Box(TEXT("plaster"), X, Y + 1.55f, 0, 2.96f, 0.14f, High);
			Box(TEXT("steel"), X, Y - 1.56f, Top, 3.28f, 0.16f, High - Top);
			Box(TEXT("panel"), X + 1.3f, Y - 1.66f, 1.05f, 0.12f, 0.03f, 0.26f, false);
			Lamp(X, Y - 3.0f, 1.6f, 0.4f, 80000, 8);
		}
	};

	/** Rooms that the mapped cities bring along, by the rules of seattle-interior.js. */
	void Mapped(FMaker& M)
	{
		const FTBSSite& Site = M.Site;
		const bool bTower = M.Floor >= Site.TowerFloor && Site.TowerWalls.Num();
		const TArray<FVector>& Rooms = bTower ? Site.TowerRooms : Site.Rooms;
		const TArray<FVector2D>& Fixtures = bTower ? Site.TowerFixtures : Site.Fixtures;
		const int32 Kind = M.Floor && Site.Type == 2 ? 0 : Site.Type;
		const bool bHome = Kind == 1 || Kind == 8 || Kind == 9, bDining = Kind == 2, bShop = (Kind >= 5 && Kind <= 7) || Kind == 10;
		const float High = M.High;
		const FName Finish = bDining ? TEXT("brick") : TEXT("plaster");
		for (int32 Index = 0; Index < Rooms.Num(); ++Index)
		{
			const float X = Rooms[Index].X, Y = Rooms[Index].Y, Side = Rooms[Index].Z;
			for (const float End : { -1.f, 1.f })
			{
				M.Box(Finish, X, Y + End * 3.52f, 0, 6.55f, 0.15f, High);
				M.Box(Finish, X - Side * 3.2f, Y + End * 2.12f, 0, 0.16f, 2.66f, High);
			}
			M.Box(Finish, X + Side * 3.2f, Y, 0, 0.16f, 6.9f, High);
			const float Top = FMath::Min(2.45f, High - 0.1f);
			M.Box(TEXT("timber"), X - Side * 3.2f, Y, Top, 0.2f, 1.58f, High - Top);
			M.Out.Panels.Add({ FVector(X - Side * 3.2f, Y, Top / 2), FVector(0.07f, 1.58f, Top - 0.02f), 1.62f });
			M.Lamp(X, Y, 2, 0.4f);

			const int32 Style = (Index + M.Floor + int32(Site.Seed % 3)) % 3;
			if (bHome && (Kind != 1 || M.Floor))
			{
				M.Bed(X, Y);
				M.Lounge(X, Y + 2.8f, -90);
			}
			else if (bDining)
			{
				if (Index == 1) M.Kitchen(X, Y);
				else if (Index == 2) M.Restroom(X, Y);
				else for (const float At : { -1.7f, 1.7f }) M.Dining(X, Y + At, Style == 1);
			}
			else if (bShop)
			{
				for (const float Row : { -2.f, 2.f })
				{
					if (Kind != 10 && !Index && Row > 0)
					{
						M.Till(X - 0.6f, Y + Row, -90);
						M.Put(TEXT("vending"), X + 1.95f, Y + Row + 0.7f, -90);
					}
					else M.Shelves(X, Y + Row, 4.7f, Kind);
				}
			}
			else if ((Kind == 4 || Kind == 1) && !M.Floor)
			{
				M.Put(TEXT("reception"), X, Y - 1.5f, 90);
				M.Put(TEXT("chair"), X, Y - 2.7f, 90);
				M.Lounge(X, Y + 2.85f, -90);
			}
			else
			{
				for (const float Row : { -1.72f, 1.72f }) M.Desk(X + Side * 0.4f, Y + Row, -Side);
				if (Style == 0) M.Put(TEXT("whiteboard"), X, Y + 3.4f, -90, 0.9f, 1, false);
			}
			if (Style == 1 && !bDining && !bShop) M.Put(TEXT("shelving"), X + Side * 2.8f, Y, Side > 0 ? 180 : 0);
			else if (!bDining) M.Plant(X + Side * 2.75f, Y + 3.05f, 0.5f);
		}
		for (int32 Index = 0; Index < Fixtures.Num(); ++Index)
		{
			const float X = Fixtures[Index].X, Y = Fixtures[Index].Y;
			if (bShop)
			{
				if (!Index && Kind != 10) M.Till(X, Y, -90);
				else M.Shelves(X, Y, 1.9f, Kind);
			}
			else if (!Index && !bDining) M.Put(TEXT("shelving"), X, Y, 90);
			else if (bHome) M.Put(Index % 2 ? TEXT("coffee") : TEXT("sofa"), X, Y, 90, 0, 0.85f);
			else if (bDining)
			{
				if (Index) M.Dining(X, Y, true);
				else M.Till(X, Y, -90);
			}
			else M.Desk(X, Y, 1);
			M.Lamp(X, Y, 1.5f, 0.3f, 80000, 8);
		}
		// Light the hall between the rooms.
		FBox2D Bounds(ForceInit);
		for (const FTBSWall& Wall : M.Outline) Bounds += Site.ToLocal(Wall.P);
		TArray<FVector2D> Spots;
		for (float X = Bounds.Min.X + 2.5f; X < Bounds.Max.X - 1; X += 6)
			for (float Y = Bounds.Min.Y + 2.5f; Y < Bounds.Max.Y - 1; Y += 6)
			{
				if (!M.Inside(X, Y, 1.1f)) continue;
				if (Site.bLift && FMath::Abs(X - Site.Lift.X) < 2.4f && FMath::Abs(Y - Site.Lift.Y) < 2.4f) continue;
				if (Rooms.ContainsByPredicate([&](const FVector& Room) { return FMath::Abs(Room.X - X) < 4 && FMath::Abs(Room.Y - Y) < 4; })) continue;
				Spots.Add(FVector2D(X, Y));
			}
		if (Spots.IsEmpty() && Rooms.IsEmpty() && Fixtures.IsEmpty())
		{
			const FVector2D Way = Site.Ways.Num() ? Site.ToLocal(Site.Ways[0].At - Site.Ways[0].Out * 1.8f) : FVector2D::ZeroVector;
			Spots.Add(Way);
		}
		for (const FVector2D& Spot : Spots) M.Lamp(Spot.X, Spot.Y, 1.6f, 0.3f, 90000, 10);
	}

	/** The rooms of a seeded city, by the rules of rooms.js. Two wings lie either side of a lobby 16 m wide. */
	struct FClassic
	{
		FMaker& M;
		const float W, D;

		void Wall(float X, float Y, float Wide, float Deep, FName Look = TEXT("plaster"))
		{
			M.Box(Look, X, Y, 0, Wide, Deep, M.High);
			M.Box(TEXT("timber"), X, Y, 0, Wide + 0.03f, Deep + 0.03f, 1.1f, false);
		}
		void Doorway(float X, float Y, float Span, float Gap, FName Look = TEXT("plaster"))
		{
			const float Long = (Span - Gap) / 2;
			for (const float Side : { -1.f, 1.f }) Wall(X, Y + Side * (Gap + Long) / 2, 0.22f, Long, Look);
			M.Box(Look, X, Y, 2.6f, 0.22f, Gap, M.High - 2.6f);
			M.Out.Panels.Add({ FVector(X, Y, 1.28f), FVector(0.08f, Gap, 2.5f), -Gap });
		}
		TArray<FVector> Wings() const
		{
			TArray<FVector> Rows = { FVector(-1, -D, D) };
			if (M.Site.Shape == TEXT("court")) Rows.Append({ FVector(1, -D, -5), FVector(1, 5, D) });
			else Rows.Add(FVector(1, M.Site.Shape == TEXT("ell") ? 0 : -D, D));
			return Rows;
		}
		void Rooms()
		{
			const int32 Type = M.Site.Type;
			const bool bSuites = Type == 1 || Type == 8 || Type == 9, bShops = (Type >= 5 && Type <= 7) || Type == 10;
			const bool bPrivate = bSuites && (M.Floor || Type != 1);
			for (const FVector& Wing : Wings())
			{
				const float S = Wing.X, Start = Wing.Y, End = Wing.Z;
				const int32 Count = End - Start < 20 ? 1 : bShops && Type != 6 ? 1 : FMath::CeilToInt32((End - Start) / 18);
				const float Span = (End - Start - 0.8f) / Count, X = S * 8, Mid = S * (W + 8) / 2;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const float Y = Start + 0.4f + Span * (Index + 0.5f);
					if (Index) Wall((X + S * (W - 0.4f)) / 2, Y - Span / 2, W - 0.4f - 8, 0.2f);
					Doorway(X, Y, Span, bShops ? 3.2f : 1.8f);
					for (float At = -Span / 2 + 3; At < Span / 2 - 1; At += 6) M.Lamp(Mid, Y + At, 2, 0.4f);
					if (bPrivate && Span > 10)
					{
						M.Bed(Mid, Y - 1.9f);
						M.Lounge(Mid, Y + 4.2f, -90);
						M.Put(TEXT("shelving"), S * 8.7f, Y - 4, S > 0 ? 0 : 180);
					}
					else if (bShops)
					{
						for (float Row = -Span / 2 + 2.6f; Row < Span / 2 - 1; Row += Type == 10 ? 3.6f : 3.4f)
							if (FMath::Abs(Row) >= 2.1f) M.Shelves(Mid, Y + Row, FMath::Min(Type == 10 ? W - 10.6f : 5.6f, W - 10.6f), Type);
					}
					else if (!Type && Index == 1)
					{
						M.Put(TEXT("boardroom"), Mid, Y, 90);
						for (const float Along : { -1.6f, 0.f, 1.6f })
							for (const float Side : { -1.f, 1.f }) M.Put(TEXT("chair"), Mid + Along, Y + Side * 1.9f, -90 * Side);
					}
					else if (bSuites || (Type == 4 && !M.Floor))
					{
						M.Put(TEXT("reception"), Mid, Y - 3.6f, 90);
						M.Lounge(Mid, Y + 4, -90);
					}
					else
					{
						const TArray<float> Rows = Span > 12 ? TArray<float>{ -4, 0, 4 } : TArray<float>{ 0 };
						for (const float Row : Rows) M.Desk(Mid, Y + Row, S);
						if (Type == 3) M.Put(TEXT("storage"), S * (W - 1.2f), Y, S > 0 ? 180 : 0);
						else M.Put(TEXT("shelving"), S * (W - 0.9f), Y + Span / 2 - 2, S > 0 ? 180 : 0);
					}
				}
			}
			if (bShops && Type != 10) M.Till(-5.4f, D - 3.2f, -90);
			if (M.Floor) return;
			if (!bShops) M.Put(TEXT("reception"), -5.6f, D - 3.4f, -90);
			M.Put(TEXT("shelving"), 5, D - 0.7f, -90);
		}
		/** restaurant.js: tables to the east, and to the west two restrooms, a waiting corner and the kitchen. */
		void Restaurant()
		{
			const FName Look = TEXT("brick");
			const float Face = M.Site.Ways.Num() && M.Site.Ways[0].Out.Y < 0 ? -1 : 1;
			M.Till(4.6f, Face * (D - 3), -90 * Face);
			M.Lounge(-5, Face * (D - 1.4f), -90 * Face);
			for (const float S : { -1.f, 1.f })
				for (const float Edge : { 4.8f, 9.2f }) if (Edge < D - 0.5f) M.Box(TEXT("timber"), 8, S * Edge, 0, 0.36f, 0.36f, M.High);
			const int32 Columns = FMath::Max(1, FMath::FloorToInt32((W - 8.4f) / 3.4f));
			for (int32 Index = 0; Index < Columns; ++Index)
			{
				const float X = 8 + (W - 8.4f) * (Index + 0.5f) / Columns;
				for (const float Y : { -D + 3.4f, -3.4f, 3.4f, D - 3.4f })
				{
					M.Dining(X, Y, Index % 2 == 1);
					M.Lamp(X, Y, 0.8f, 0.8f, 60000, 7);
				}
			}
			const float Back = FMath::Max(-W + 0.4f, -14.f), Wide = -8 - Back;
			for (const float Y : { 0.f, 4.4f, 8.8f }) if (Y < D - 0.4f) Wall(Back + Wide / 2, Y, Wide, 0.18f, Look);
			if (Back > -W + 0.5f) Wall(Back, 4.4f, 0.2f, 8.8f, Look);
			for (const float Y : { 2.2f, 6.6f })
			{
				Doorway(-8, Y, 4.4f, 1.4f, Look);
				M.Box(TEXT("white"), Back + 1.1f, Y - 1.3f, 0, 0.42f, 0.66f, 0.42f);
				M.Box(TEXT("white"), Back + 1.1f, Y - 1.8f, 0, 0.42f, 0.22f, 0.86f);
				M.Box(TEXT("timber"), -10, Y + 1.63f, 0, 1.5f, 0.67f, 0.88f);
				M.Box(TEXT("white"), -10, Y + 1.6f, 0.88f, 0.7f, 0.45f, 0.08f, false);
				M.Lamp(-11, Y, 1, 0.3f, 50000, 6);
			}
			const float Long = D - 0.4f, End = -W + 1.2f;
			Doorway(-8, -Long / 2, Long, 1.9f, Look);
			for (float Y = -1.6f; Y > -D + 2.4f; Y -= 2.05f) M.Put(FMath::Abs(Y + 3.65f) < 0.1f ? TEXT("kitchen_sink") : TEXT("kitchen"), End, Y, 0);
			M.Box(TEXT("steel"), End, -D / 2, 2.3f, 1.2f, 3.6f, 0.45f, false);
			for (float X = End + 1.6f; X < -9.3f; X += 1.3f) M.Put(TEXT("fridge"), X, -D + 1.1f, 90);
			for (float X = End + 2.8f; X < -10; X += 3.6f)
			{
				M.Box(TEXT("steel"), X, -D / 2, 0, 1.1f, 3.2f, 0.92f);
				for (int32 Index = 0; Index < 5; ++Index) M.Put(TEXT("plate"), X, -D / 2 - 1.1f + 0.5f * Index, 0, 0.92f, 1, false);
				M.Lamp(X, -D / 2, 1.6f, 0.4f, 90000, 9);
			}
			for (float X = -W + 2.4f; X < -9; X += 3.2f) M.Lounge(X, D - 1.5f, -90);
		}
		void Make()
		{
			if (M.Site.Type == 2) Restaurant();
			else Rooms();
			for (const float A : { -1.f, 1.f })
				for (const float B : { -1.f, 1.f }) if (M.Inside(A * 7.1f, B * (D - 1.2f), 0.3f)) M.Plant(A * 7.1f, B * (D - 1.2f));
			for (const float Y : { -D + 4, D - 4, -7.f, 7.f })
				for (const float X : { -3.f, 4.f }) if (M.Inside(X, Y, 0.5f) && (FMath::Abs(Y) > 5.5f)) M.Lamp(X, Y, 3, 0.4f, 120000, 11);
			// The building brings the stairs and the walls beside them.
			M.Lamp(-3, M.Floor + 1 == M.Site.Floors.Num() ? 2.f : -6.2f, 1.4f, 0.3f, 60000, 8);
		}
	};
}

FTBSStorey FTBSStorey::Make(const FTBSSite& Site, int32 Floor)
{
	FTBSStorey Out;
	FMaker M(Site, Floor, Out);
	M.Shell();
	M.Shaft();
	if (Site.bClassic) FClassic{ M, float(Site.Half.X), float(Site.Half.Y) }.Make();
	else
	{
		Mapped(M);
		// Odd-shaped rooms: leave out what would stand in a wall or in the way in.
		Out.Things.RemoveAll([&](const FThing& Thing)
		{
			const FVector2D At = Site.ToWorld(FVector2D(Thing.At));
			if (!Site.Contains(At, Floor)) return true;
			if (Floor || !Thing.bSolid || Thing.At.Z > 2) return false;
			for (const FTBSWay& Way : Site.Ways)
			{
				const FVector2D In = Way.At - At;
				if ((In | Way.Out) > 0 && (In | Way.Out) < 1 && FMath::Abs(In | Way.Out.GetRotated(90)) < 0.7) return true;
			}
			return false;
		});
	}
	return Out;
}

float FTBSStorey::Natural(FName Kind)
{
	// Which way each model faces in its own file.
	static const TMap<FName, float> Ways = {
		{ TEXT("sofa"), 90 }, { TEXT("coffee"), 90 }, { TEXT("monitor"), 90 }, { TEXT("reception"), -90 }, { TEXT("dining_chair"), -90 },
		{ TEXT("round_chair"), 90 }, { TEXT("kitchen"), 90 }, { TEXT("kitchen_sink"), 90 }, { TEXT("fridge"), 90 }, { TEXT("oven"), 90 }, { TEXT("coffee_machine"), 90 },
		{ TEXT("vending"), -90 }, { TEXT("counter"), -90 }, { TEXT("till"), 90 }, { TEXT("shelving"), 90 }, { TEXT("storage"), 90 }, { TEXT("whiteboard"), 90 }, { TEXT("boardroom"), 90 } };
	const float* Way = Ways.Find(Kind);
	return Way ? *Way : 0;
}

bool FTBSSite::Contains(const FVector2D& Place, int32 Floor) const
{
	bool bIn = false;
	for (const FTBSWall& Wall : Outline(Floor))
	{
		if ((Wall.P.Y > Place.Y) == (Wall.Q.Y > Place.Y)) continue;
		if (Place.X < Wall.P.X + (Wall.Q.X - Wall.P.X) * (Place.Y - Wall.P.Y) / (Wall.Q.Y - Wall.P.Y)) bIn = !bIn;
	}
	return bIn;
}

int32 FTBSSite::FloorAt(const FVector2D& Place, float Feet) const
{
	if (Floors.IsEmpty() || !Box.IsInside(Place) || Feet > Roof - 1 || Feet < Floors[0] - 1.5f) return INDEX_NONE;
	int32 Floor = 0;
	while (Floors.IsValidIndex(Floor + 1) && Floors[Floor + 1] <= Feet + 0.7f) ++Floor;
	return Contains(Place, Floor) ? Floor : INDEX_NONE;
}

FName FTBSSite::Finish() const
{
	static const FName Known[11] = { TEXT("carpet"), TEXT("carpet"), TEXT("floorwood"), TEXT("marble"), TEXT("marble"), TEXT("marble"), TEXT("marble"), TEXT("floorwood"),
		TEXT("floorwood"), TEXT("floorwood"), TEXT("concrete") };
	return Known[FMath::Clamp(Type, 0, 10)];
}

float FTBSSite::Distance(const FVector2D& Place) const
{
	const FVector2D Way(FMath::Max3(Box.Min.X - Place.X, 0.0, Place.X - Box.Max.X), FMath::Max3(Box.Min.Y - Place.Y, 0.0, Place.Y - Box.Max.Y));
	return Way.Size();
}

void FTBSSite::Settle()
{
	Box = FBox2D(ForceInit);
	for (const TArray<FTBSWall>* List : { &Walls, &TowerWalls }) for (const FTBSWall& Wall : *List) Box += Wall.P;
}
