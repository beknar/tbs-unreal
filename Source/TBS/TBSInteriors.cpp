#include "TBSInteriors.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/RectLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "MeshCardBuild.h"
#include "MeshCardRepresentation.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"
#include "TBSBuilding.h"
#include "TBSCity.h"
#include "TBSDoors.h"
#include "TBSPlayer.h"
#include "TBSSeedCity.h"

namespace
{
	constexpr float DoorsWithin = 80, DoorsBeyond = 95;      // metres
	constexpr float RoomsWithin = 16, RoomsBeyond = 30;
	constexpr int32 MostRooms = 4;

	template <class T> T* Raise(UWorld* World, const FVector& Place, float Yaw)
	{
		FActorSpawnParameters How;
		How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		How.ObjectFlags = RF_Transient;
		How.bDeferConstruction = true;
		const FTransform Where(FRotator(0, Yaw, 0), Place);
		return World->SpawnActor<T>(T::StaticClass(), Where, How);
	}
}

UTBSInteriors* UTBSInteriors::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UTBSInteriors>() : nullptr;
}

bool UTBSInteriors::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UTBSInteriors::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTBSInteriors, STATGROUP_Tickables);
}

void UTBSInteriors::Arrive(ATBSBuilding* Building)
{
	for (const int32 Each : Building->Sites) Buildings.Add(Each, Building);
	if (Building->Block.IsNone()) return;
	Loaded.Add(Building->Block, Building);
	Moves += FString::Printf(TEXT(" +%s"), *Building->Block.ToString());
	if (ATBSFar* Far = Fars.FindRef(Building->Block).Get()) Far->SetShown(false);
}

void UTBSInteriors::Leave(ATBSBuilding* Building)
{
	for (const int32 Each : Building->Sites) if (Buildings.FindRef(Each) == Building) Buildings.Remove(Each);
	if (Building->Block.IsNone() || Loaded.FindRef(Building->Block) != Building) return;
	Loaded.Remove(Building->Block);
	Moves += FString::Printf(TEXT(" -%s"), *Building->Block.ToString());
	if (ATBSFar* Far = Fars.FindRef(Building->Block).Get()) Far->SetShown(true);
}

void UTBSInteriors::Stand(ATBSFar* Far, bool bHere)
{
	if (bHere) Fars.Add(Far->Block, Far);
	else Fars.Remove(Far->Block);
	if (bHere) Far->SetShown(!IsHere(Far->Block));
}

ATBSBuilding* UTBSInteriors::Building(int32 InSite) const
{
	return Buildings.FindRef(InSite).Get();
}

bool UTBSInteriors::IsFurnished(int32 InSite, int32 InFloor) const
{
	const FTBSRoom* Room = Rooms.Find(InSite);
	return Room && Room->Actor && Room->Floor == InFloor;
}

ATBSLift* UTBSInteriors::LiftOf(int32 InSite) const
{
	const FTBSRoom* Room = Rooms.Find(InSite);
	return Room ? Room->Lift.Get() : nullptr;
}

UInstancedStaticMeshComponent* UTBSInteriors::PanelsOf(int32 InSite) const
{
	const FTBSRoom* Room = Rooms.Find(InSite);
	return Room ? Room->Panels.Get() : nullptr;
}

void UTBSInteriors::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	ATBSCity* City = ATBSCity::Get(this);
	if (!City || City->Edge <= 0) return;
	if (City->bSeeded) TBSSeedCity::Build(*City, TBSSeedCity::Wanted());
	// Nobody walks off the edge of the ground.
	const float Edge = City->Edge;
	TArray<FTransform> Sides;
	for (const float Side : { -1.f, 1.f })
	{
		Sides.Add(FTransform(FQuat::Identity, FVector(Side * Edge, 0, 30) * 100, FVector(1, Edge * 2, 60)));
		Sides.Add(FTransform(FQuat::Identity, FVector(0, Side * Edge, 30) * 100, FVector(Edge * 2, 1, 60)));
	}
	const FTransform Middle = FTransform::Identity;
	if (ATBSBuilding* Fence = Raise<ATBSBuilding>(&World, FVector::ZeroVector, 0))
	{
		Fence->FinishSpawning(Middle);
		Fence->AddBlocks(City->Meshes.FindRef(TEXT("cube")), Sides);
	}
}

void UTBSInteriors::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const ATBSCity* City = ATBSCity::Get(this);
	const ATBSPlayer* Hero = Cast<ATBSPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!City || !Hero || City->Sites.IsEmpty()) return;
	const FVector Feet = Hero->GetFeet() / 100;
	Survey(Feet);
	Unpack();
	Slide(DeltaTime, Feet);
}

void UTBSInteriors::Survey(const FVector& Player)
{
	const TArray<FTBSSite>& Sites = ATBSCity::Get(this)->Sites;
	const FVector2D Flat(Player);
	const TArray<int32>& Close = ATBSCity::Get(this)->Close(Flat);

	// Where she stands decides which floor must exist, so look every frame.
	const int32 Was = Here, WasFloor = HereFloor;
	if (Riding != INDEX_NONE)
	{
		Here = Riding;
		HereFloor = RidingTo;
	}
	else
	{
		int32 Floor = Sites.IsValidIndex(Here) ? Sites[Here].FloorAt(Flat, Player.Z) : INDEX_NONE;
		if (Floor == INDEX_NONE)
		{
			Here = INDEX_NONE;
			for (const int32 Index : Close)
			{
				if (Here != INDEX_NONE) break;
				if (!Sites[Index].Box.IsInside(Flat)) continue;
				Floor = Sites[Index].FloorAt(Flat, Player.Z);
				if (Floor != INDEX_NONE) Here = Index;
			}
		}
		HereFloor = Floor;
	}
	const bool bOwn = Here != INDEX_NONE && Sites[Here].bOwn;
	if (Here != Was || HereFloor != WasFloor)
	{
		if (Was != INDEX_NONE && Was != Here) if (ATBSBuilding* Old = Building(Was)) Old->ShowStorey();
		if (Here != INDEX_NONE && !bOwn && !IsFurnished(Here, HereFloor))
		{
			// At the head of the stairs the next storey is waiting already, so the two only change places.
			FTBSRoom* Next = Rooms.Find(Here + Upstairs);
			FTBSRoom* Now = Rooms.Find(Here);
			if (Next && Now && Next->Floor == HereFloor)
			{
				Swap(Next->Actor, Now->Actor);
				Swap(Next->Panels, Now->Panels);
				Swap(Next->Lamps, Now->Lamps);
				Swap(Next->Glows, Now->Glows);
				Swap(Next->Later, Now->Later);
				Swap(Next->Floor, Now->Floor);
				Swap(Next->Doors, Now->Doors);
				Swap(Next->Open, Now->Open);
			}
			else Furnish(Here, HereFloor);
		}
		// Someone who took the stairs finds the shaft shut.
		if (Here != INDEX_NONE && Here == Was && Riding == INDEX_NONE)
			if (ATBSLift* Lift = LiftOf(Here); Lift && !Lift->IsMoving()) Lift->Close(HereFloor);
	}
	Stairs(Player);
	if (Here != INDEX_NONE && !bOwn)
	{
		// Its own window wall stands inside, so the pack's wall outside steps aside on this floor.
		const FTBSSite& Site = Sites[Here];
		int32 Low = HereFloor, High = HereFloor;
		if (const FTBSRoom* Next = Rooms.Find(Here + Upstairs))
		{
			Low = FMath::Min(Low, Next->Floor);
			High = FMath::Max(High, Next->Floor);
		}
		if (ATBSBuilding* Now = Building(Here)) Now->HideStorey(Here, Site.Floors[Low] * 100, (Site.Floors[High] + Site.Height(High)) * 100);
	}

	Wait -= GetWorld()->GetDeltaSeconds();
	if (Wait > 0) return;
	Wait = 0.15f;
	Doors(Flat);

	TArray<int32> Gone;
	for (const TPair<int32, FTBSRoom>& Pair : Rooms)
		if (Pair.Key < Upstairs && Pair.Key != Here && (Sites[Pair.Key].Distance(Flat) > RoomsBeyond || Player.Z > 12)) Gone.Add(Pair.Key);
	for (const int32 Site : Gone) Clear(Site, true);

	// One more ground floor each time, the nearest door first.
	if (Player.Z > 8) return;
	int32 Best = INDEX_NONE;
	float Near = RoomsWithin;
	for (const int32 Index : Close)
	{
		if (Index == Here || Sites[Index].bOwn || Rooms.Contains(Index) || Sites[Index].Distance(Flat) > RoomsWithin) continue;
		for (const FTBSWay& Way : Sites[Index].Ways)
			if (const float Far = FVector2D::Distance(Way.At, Flat); Far < Near)
			{
				Near = Far;
				Best = Index;
			}
	}
	if (Best == INDEX_NONE) return;
	if (Rooms.Num() >= MostRooms)
	{
		int32 Worst = INDEX_NONE;
		float Far = Near + 2;
		for (const TPair<int32, FTBSRoom>& Pair : Rooms)
			if (Pair.Key < Upstairs && Pair.Key != Here)
				if (const float Away = Sites[Pair.Key].Distance(Flat); Away > Far) { Far = Away; Worst = Pair.Key; }
		if (Worst == INDEX_NONE) return;
		Clear(Worst, true);
	}
	Furnish(Best, 0);
}

void UTBSInteriors::Stairs(const FVector& Player)
{
	// Only seeded cities have stairs: always the same flight, west of the lift.
	const TArray<FTBSSite>& Sites = ATBSCity::Get(this)->Sites;
	int32 Other = INDEX_NONE;
	if (Here != INDEX_NONE && Riding == INDEX_NONE && Sites[Here].bClassic)
	{
		const FTBSSite& Site = Sites[Here];
		const FVector2D Spot = Site.ToLocal(FVector2D(Player));
		if (FMath::Abs(Spot.X + 3) < 2.6f && FMath::Abs(Spot.Y) < 7.5f)
		{
			const float Up = Player.Z - Site.Floors[HereFloor];
			// Going down starts at the south end, and going up at the north end.
			Other = Up > 0.6f || (Up > -0.3f && Spot.Y < 0) ? HereFloor + 1 : HereFloor - 1;
			if (!Site.Floors.IsValidIndex(Other)) Other = INDEX_NONE;
		}
	}
	TArray<int32> Gone;
	for (const TPair<int32, FTBSRoom>& Pair : Rooms) if (Pair.Key >= Upstairs && (Other == INDEX_NONE || Pair.Key != Here + Upstairs)) Gone.Add(Pair.Key);
	for (const int32 Key : Gone) Clear(Key, true);
	if (Other != INDEX_NONE && !IsFurnished(Here + Upstairs, Other)) Furnish(Here + Upstairs, Other);
}

void UTBSInteriors::Doors(const FVector2D& Player)
{
	const ATBSCity* City = ATBSCity::Get(this);
	for (auto It = Street.CreateIterator(); It; ++It)
	{
		const FTBSWay& Way = City->Sites[It.Key() / 8].Ways[It.Key() % 8];
		if (FVector2D::Distance(Way.At, Player) < DoorsBeyond) continue;
		if (It.Value()) It.Value()->Destroy();
		It.RemoveCurrent();
	}
	const TObjectPtr<UStaticMesh>* Leaf = City->Meshes.Find(TEXT("leaf"));
	if (!Leaf) return;
	int32 Made = 0;
	for (const int32 Index : City->Close(Player))
	{
		const FTBSSite& Site = City->Sites[Index];
		if (Site.bOwn) continue;
		for (int32 Number = 0; Number < Site.Ways.Num(); ++Number)
		{
			const FTBSWay& Way = Site.Ways[Number];
			const int32 Key = Index * 8 + Number;
			if (FVector2D::Distance(Way.At, Player) > DoorsWithin || Street.Contains(Key)) continue;
			ATBSDoor* Door = Raise<ATBSDoor>(GetWorld(), FVector(Way.At * 100, Site.Floors[0] * 100 + 1), FMath::RadiansToDegrees(FMath::Atan2(Way.Out.Y, Way.Out.X)));
			if (!Door) return;
			Door->Leaf = *Leaf;
			Door->LeafWidth = Way.Wide * 50;
			Door->LeafHeight = Way.High * 100;
			Door->Title = Site.Title;
			Door->FinishSpawning(FTransform::Identity, true);
			Street.Add(Key, Door);
			if (++Made >= 12) return;
		}
	}
}

void UTBSInteriors::Clear(int32 Site, bool bLiftToo)
{
	FTBSRoom* Room = Rooms.Find(Site);
	if (!Room) return;
	if (Room->Actor) Room->Actor->Destroy();
	Room->Actor = nullptr;
	Room->Panels = nullptr;
	Room->Lamps.Reset();
	Room->Glows.Reset();
	Room->Later.Reset();
	Room->Floor = INDEX_NONE;
	if (!bLiftToo) return;
	for (ATBSDoor* Door : Room->LiftDoors) if (Door) Door->Destroy();
	if (Room->Lift) Room->Lift->Destroy();
	if (Room->Cabin) Room->Cabin->Destroy();
	Rooms.Remove(Site);
}

void UTBSInteriors::Furnish(int32 Key, int32 Floor)
{
	const double Began = FPlatformTime::Seconds();
	const ATBSCity* City = ATBSCity::Get(this);
	const int32 Index = Key % Upstairs;
	const FTBSSite& Site = City->Sites[Index];
	Clear(Key, false);
	FTBSRoom& Room = Rooms.FindOrAdd(Key);
	Room.Floor = Floor;

	const FTBSStorey Storey = FTBSStorey::Make(Site, Floor);
	const double Drawn = FPlatformTime::Seconds();
	const FTransform Where(FRotator(0, Site.Angle, 0), FVector(Site.At * 100, Site.Floors[Floor] * 100));
	Room.Actor = Raise<ATBSBuilding>(GetWorld(), Where.GetLocation(), Site.Angle);
	if (!Room.Actor) return;
	Room.Actor->FinishSpawning(Where);

	// Seeded cities build their floors themselves. The upper one lies just under the next storey or the roof.
	if (!Site.bClassic)
		if (UStaticMesh* Laid = Plate(Index, Floor >= Site.TowerFloor && Site.TowerSlab.Num()))
			Room.Actor->AddPieces(Laid, { FTransform(FVector(0, 0, 1)), FTransform(FVector(0, 0, Site.Height(Floor) * 100 - 1)) }, nullptr, false);

	const double Paved = FPlatformTime::Seconds();
	// A shopping centre has far too much for one frame, so what is far from the player follows, ring by ring.
	const bool bVast = Storey.Blocks.Num() + Storey.Things.Num() > 2500;
	const APawn* Hero = UGameplayStatics::GetPlayerPawn(this, 0);
	const FVector2D Eye(Hero ? Where.InverseTransformPosition(Hero->GetActorLocation()) : FVector::ZeroVector);
	TArray<FTBSBatch> Rings[4];
	const auto Lay = [&](UStaticMesh* Mesh, const TArray<FTransform>& Places, UMaterialInterface* Look, bool bSolid)
	{
		if (!bVast)
		{
			Room.Actor->AddPieces(Mesh, Places, Look, bSolid);
			return;
		}
		TArray<FTransform> Near;
		int32 Open[4] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };
		for (const FTransform& Place : Places)
		{
			// Long walls count from their nearer end.
			const double Away = FVector2D::Distance(FVector2D(Place.GetLocation()), Eye) - (Mesh->GetName() == TEXT("Cube") ? Place.GetScale3D().GetAbsMax() * 50 : 0);
			if (Away < 4000)
			{
				Near.Add(Place);
				continue;
			}
			const int32 Ring = Away < 7000 ? 0 : Away < 12000 ? 1 : Away < 20000 ? 2 : 3;
			if (Open[Ring] == INDEX_NONE || Rings[Ring][Open[Ring]].Places.Num() >= 1000) Open[Ring] = Rings[Ring].Add({ Mesh, Look, bSolid });
			Rings[Ring][Open[Ring]].Places.Add(Place);
		}
		if (Near.Num()) Room.Actor->AddPieces(Mesh, Near, Look, bSolid);
	};
	UStaticMesh* Cube = City->Meshes.FindRef(TEXT("cube"));
	TMap<TPair<FName, bool>, TArray<FTransform>> Blocks;
	for (const FTBSStorey::FBlock& Block : Storey.Blocks)
		Blocks.FindOrAdd({ Block.Look, Block.bSolid }).Add(FTransform(FRotator(0, Block.Yaw, 0), Block.At * 100, Block.Size));
	for (const TPair<TPair<FName, bool>, TArray<FTransform>>& Group : Blocks)
		if (UMaterialInterface* Look = City->Materials.FindRef(Group.Key.Key)) Lay(Cube, Group.Value, Look, Group.Key.Value);
		else ensureMsgf(false, TEXT("no material called %s"), *Group.Key.Key.ToString());

	TMap<TPair<FName, bool>, TArray<FTransform>> Things;
	for (const FTBSStorey::FThing& Thing : Storey.Things)
	{
		const UStaticMesh* Mesh = City->Furniture.FindRef(Thing.Kind);
		if (!ensureMsgf(Mesh, TEXT("no furniture called %s"), *Thing.Kind.ToString())) continue;
		// Stand the middle of its footprint on the spot, whatever pivot the model came with.
		const FBox Box = Mesh->GetBoundingBox();
		const FRotator Turn(0, Thing.Yaw - FTBSStorey::Natural(Thing.Kind), 0);
		const FVector Pivot = Turn.RotateVector(FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z) * Thing.Scale);
		Things.FindOrAdd({ Thing.Kind, Thing.bSolid }).Add(FTransform(Turn, Thing.At * 100 - Pivot, Thing.Scale));
	}
	for (const TPair<TPair<FName, bool>, TArray<FTransform>>& Group : Things)
		Lay(City->Furniture.FindRef(Group.Key.Key), Group.Value, nullptr, Group.Key.Value);
	for (int32 Ring = 3; Ring >= 0; --Ring) Room.Later.Append(MoveTemp(Rings[Ring]));

	const double Placed = FPlatformTime::Seconds();
	Room.Glows = Storey.Lamps;
	Room.Lamps.Init(nullptr, Room.Glows.Num());
	Room.Doors = Storey.Panels;
	Room.Open.Init(0, Room.Doors.Num());
	TArray<FTransform> Shut;
	for (const FTBSStorey::FPanel& Panel : Room.Doors) Shut.Add(FTransform(FQuat::Identity, Panel.At * 100, Panel.Size));
	Room.Panels = Shut.Num() ? Room.Actor->AddPieces(Cube, Shut, City->Materials.FindRef(TEXT("timber")), true, true) : nullptr;
	if (Site.bLift && !Room.Lift && Key < Upstairs) AddLift(Index, Room);
	const double Took = (FPlatformTime::Seconds() - Began) * 1000;
	Slowest = FMath::Max(Slowest, Took);
	if (Took > 15)
		UE_LOG(LogTemp, Display, TEXT("furnishing %s, floor %d took %.0f ms: plan %.0f, floor %.0f, %d blocks and %d things %.0f, %d lamps"), *Site.Title, Floor, Took,
			(Drawn - Began) * 1000, (Paved - Drawn) * 1000, Storey.Blocks.Num(), Storey.Things.Num(), (Placed - Paved) * 1000, Storey.Lamps.Num());
}

UStaticMesh* UTBSInteriors::Plate(int32 Index, bool bTower)
{
	const int32 Key = Index * 2 + bTower;
	if (const TObjectPtr<UStaticMesh>* Known = Plates.Find(Key)) return *Known;
	const ATBSCity* City = ATBSCity::Get(this);
	const FTBSSite& Site = City->Sites[Index];
	const TArray<float>& Corners = bTower ? Site.TowerSlab : Site.Slab;
	if (Corners.Num() < 6) return nullptr;
	if (Plates.Num() > 24)
		for (auto It = Plates.CreateIterator(); It; ++It) if (!Rooms.Contains(It.Key() / 2)) It.RemoveCurrent();

	FMeshDescription Shape;
	FStaticMeshAttributes Attributes(Shape);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Spots = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals(), Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	static const FName Names[2] = { TEXT("Floor"), TEXT("Ceiling") };
	const FName Looks[2] = { Site.Finish(), TEXT("ceiling") };
	FBox3f Bounds(ForceInit);
	TArray<FStaticMaterial> Slots;
	for (int32 Under = 0; Under < 2; ++Under)
	{
		const FPolygonGroupID Group = Shape.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Names[Under];
		Slots.Add(FStaticMaterial(City->Materials.FindRef(Looks[Under]), Names[Under]));
		for (int32 At = 0; At + 5 < Corners.Num(); At += 6)
		{
			// Unreal's front faces wind the other way round.
			const int32 Order[3] = { 0, Under ? 1 : 2, Under ? 2 : 1 };
			FVertexInstanceID Points[3];
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const FVector2f Flat(Corners[At + 2 * Order[Corner]], Corners[At + 2 * Order[Corner] + 1]);
				const FVertexID Vertex = Shape.CreateVertex();
				Spots[Vertex] = FVector3f(Flat.X * 100, Flat.Y * 100, Under ? -16 : 0);
				Bounds += Spots[Vertex];
				Points[Corner] = Shape.CreateVertexInstance(Vertex);
				Normals[Points[Corner]] = FVector3f(0, 0, Under ? -1 : 1);
				Tangents[Points[Corner]] = FVector3f(1, 0, 0);
				Signs[Points[Corner]] = Under ? -1 : 1;
				UVs.Set(Points[Corner], 0, Flat * (Looks[Under] == TEXT("floorwood") ? 0.35f : 1.f));
			}
			Shape.CreateTriangle(Group, Points);
		}
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	Mesh->SetStaticMaterials(Slots);
	UStaticMesh::FBuildMeshDescriptionsParams Build;
	Build.bFastBuild = true;
	Build.bCommitMeshDescription = false;
	Build.bMarkPackageDirty = false;
	if (!Mesh->BuildFromMeshDescriptions({ &Shape }, Build) || !Mesh->GetRenderData()) return nullptr;
	// The quick way of building leaves out what Lumen needs to bounce light off it.
	FStaticMeshLODResources& Drawn = Mesh->GetRenderData()->LODResources[0];
	if (!Drawn.CardRepresentationData)
	{
		Drawn.CardRepresentationData = new FCardRepresentationData;
		Drawn.CardRepresentationData->MeshCardsBuildData.Bounds = FBox(Bounds);
		MeshCardRepresentation::SetCardsFromBounds(Drawn.CardRepresentationData->MeshCardsBuildData);
	}
	return Plates.Add(Key, Mesh);
}

void UTBSInteriors::AddLift(int32 Index, FTBSRoom& Room)
{
	const ATBSCity* City = ATBSCity::Get(this);
	const FTBSSite& Site = City->Sites[Index];
	const float Yaw = Site.Angle - 90;
	const int32 Start = FMath::Max(0, Room.Floor);
	const FVector Middle(Site.ToWorld(Site.Lift) * 100, Site.Floors[Start] * 100 + 1);
	const FVector Out = FRotator(0, Yaw, 0).Vector();
	float Low = 10;
	for (int32 Floor = 0; Floor < Site.Floors.Num(); ++Floor) Low = FMath::Min(Low, Site.Height(Floor));
	const float Tall = FMath::Min(1.f, (Low - 0.2f) / 2.58f);

	const FTransform Where(FRotator(0, Yaw, 0), Middle, FVector(1, 1, Tall));
	Room.Cabin = Raise<ATBSBuilding>(GetWorld(), Middle, Yaw);
	Room.Cabin->SetMovable();
	Room.Cabin->FinishSpawning(Where);
	for (const TPair<FName, TObjectPtr<UStaticMesh>>& Pair : City->Meshes)
		if (Pair.Key.ToString().StartsWith(TEXT("cabin_"))) Room.Cabin->AddPieces(Pair.Value, { FTransform::Identity });
	Room.Cabin->AddLight(FVector(0, 0, 238), FVector2D(110, 60), 18000, 400);

	const auto Pair = [&](float Forward)
	{
		ATBSDoor* Door = Raise<ATBSDoor>(GetWorld(), Middle + Out * Forward, Yaw);
		Door->Leaf = City->Meshes.FindRef(TEXT("lift_leaf"));
		Door->LeafWidth = 80;
		Door->LeafHeight = 240 * Tall;
		Door->ModelHeight = 240;
		Door->bStreet = false;
		Door->Speed = 2.5f;
		Door->FinishSpawning(FTransform::Identity, true);
		Room.LiftDoors.Add(Door);
		return Door;
	};
	Room.Lift = Raise<ATBSLift>(GetWorld(), Middle, Yaw);
	Room.Lift->Site = Index;
	Room.Lift->Title = Site.Title;
	Room.Lift->Start = Start;
	Room.Lift->Cabin = Room.Cabin;
	Room.Lift->CabinDoor = Pair(134);
	Room.Lift->LandingDoor = Pair(146);
	for (const float Floor : Site.Floors) Room.Lift->Floors.Add(Floor * 100 + 1);
	Room.Lift->FinishSpawning(FTransform::Identity, true);
}

void UTBSInteriors::Ride(int32 InSite, int32 InFloor, bool bMoving)
{
	Riding = bMoving ? InSite : INDEX_NONE;
	RidingTo = InFloor;
}

void UTBSInteriors::Unpack()
{
	for (TPair<int32, FTBSRoom>& Pair : Rooms)
		for (int32 Left = 1000; Left > 0 && Pair.Value.Later.Num();)
		{
			const FTBSBatch Next = Pair.Value.Later.Pop(EAllowShrinking::No);
			if (Pair.Value.Actor) Pair.Value.Actor->AddPieces(Next.Mesh, Next.Places, Next.Look, Next.bSolid);
			// A new set of pieces costs about as much as a hundred more of them.
			Left -= Next.Places.Num() + 100;
		}
}

void UTBSInteriors::Slide(float DeltaTime, const FVector& Player)
{
	const TArray<FTBSSite>& Sites = ATBSCity::Get(this)->Sites;
	for (TPair<int32, FTBSRoom>& Pair : Rooms)
	{
		FTBSRoom& Room = Pair.Value;
		if (!Room.Actor) continue;
		const FTBSSite& Site = Sites[Pair.Key % Upstairs];
		const FVector2D Spot = Site.ToLocal(FVector2D(Player));
		const bool bLevel = FMath::Abs(Player.Z - Site.Floors[Room.Floor]) < 2;
		for (int32 Index = 0; Index < Room.Doors.Num(); ++Index)
		{
			const FTBSStorey::FPanel& Panel = Room.Doors[Index];
			const FVector2D Way = Spot - FVector2D(Panel.At);
			const bool bNear = bLevel && FMath::Abs(Way.X) < 2.4f && FMath::Abs(Way.Y) < Panel.Size.Y / 2 + 0.8f;
			const float Goal = FMath::Clamp(Room.Open[Index] + (bNear ? DeltaTime : -DeltaTime) * 2.8f, 0.f, 1.f);
			if (Goal == Room.Open[Index]) continue;
			Room.Open[Index] = Goal;
			const FVector At = Panel.At + FVector(0, Panel.Slide * FMath::SmoothStep(0.f, 1.f, Goal), 0);
			Room.Panels->UpdateInstanceTransform(Index, FTransform(FQuat::Identity, At * 100, Panel.Size), false, true, true);
		}
		// Lamps far down a hall add cost and little light.
		const FVector Eye = Player * 100;
		const FTransform Where = Room.Actor->GetActorTransform();
		for (int32 Index = 0; Index < Room.Glows.Num(); ++Index)
		{
			const FTBSStorey::FLamp& Glow = Room.Glows[Index];
			TObjectPtr<ULightComponent>& Lamp = Room.Lamps[Index];
			const bool bShine = FVector::DistSquared(Where.TransformPosition(Glow.At * 100), Eye) < FMath::Square(3200.f);
			if (!Lamp && bShine) Lamp = Room.Actor->AddLight(Glow.At * 100, Glow.Size * 100, Glow.Lumens, Glow.Reach * 100);
			else if (Lamp && Lamp->IsVisible() != bShine) Lamp->SetVisibility(bShine);
		}
	}
}

void UTBSInteriors::Reset()
{
	TArray<int32> All;
	Rooms.GetKeys(All);
	for (const int32 Site : All) Clear(Site, true);
	for (const TPair<int32, TWeakObjectPtr<ATBSBuilding>>& Pair : Buildings)
		if (ATBSBuilding* Now = Pair.Value.Get()) Now->ShowStorey();
	for (const TPair<int32, TObjectPtr<ATBSDoor>>& Pair : Street) if (Pair.Value) Pair.Value->Reset();
	Here = HereFloor = Riding = INDEX_NONE;
}
