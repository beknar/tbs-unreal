#include "TBSTraffic.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "TBSEnemy.h"

namespace
{
	constexpr double Fast = 850, Show = 14000, Drop = 15500, Cycle = 28;
	constexpr int32 Fewest = 9;
	constexpr float HalfCar = 235;
	// These can be set while measuring: tbs.Cars, tbs.Signals and tbs.People.
	TAutoConsoleVariable<int32> MostBodies(TEXT("tbs.Cars"), 22, TEXT("How many cars may drive near the player"));
	TAutoConsoleVariable<int32> Report(TEXT("tbs.TrafficLog"), 0, TEXT("Log every so many seconds how the cars near the player are doing"));
	TAutoConsoleVariable<int32> ShowLamps(TEXT("tbs.Signals"), 1, TEXT("Whether traffic lights are lit"));

	FVector2D Right(const FVector2D& Heading) { return FVector2D(-Heading.Y, Heading.X); }
}

ATBSVehicle::ATBSVehicle()
{
	PrimaryActorTick.bCanEverTick = false;
	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetBoxExtent(FVector(97, HalfCar, 72));
	Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Body->SetCanEverAffectNavigation(false);
	Body->SetMobility(EComponentMobility::Movable);
}

void ATBSVehicle::Dress(const FTBSCar& Car)
{
	for (UStaticMeshComponent* Part : Parts) Part->DestroyComponent();
	Parts.Reset();
	Wheels.Reset();
	Rests.Reset();
	for (int32 Index = 0; Index < Car.Parts.Num(); ++Index)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetStaticMesh(Car.Parts[Index]);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetupAttachment(Body);
		FTransform Where = Car.Places[Index];
		Where.AddToTranslation(FVector(0, 0, -76));
		Part->SetRelativeTransform(Where);
		Part->RegisterComponent();
		if (Car.Parts[Index] && Car.Parts[Index]->GetName().Contains(TEXT("Wheel")) && !Car.Parts[Index]->GetName().Contains(TEXT("Steering")))
		{
			Wheels.Add(Index);
			Rests.Add(Part->GetRelativeRotation());
		}
		Parts.Add(Part);
	}
}

void ATBSVehicle::Roll(float Centimetres)
{
	Turned = FMath::Fmod(Turned + Centimetres / 33 * 57.3f, 360.f);
	// Cars point along Y, so their axles lie along X.
	for (int32 Index = 0; Index < Wheels.Num(); ++Index)
		Parts[Wheels[Index]]->SetRelativeRotation(FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-Turned)) * Rests[Index].Quaternion());
}

UTBSTraffic* UTBSTraffic::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UTBSTraffic>() : nullptr;
}

bool UTBSTraffic::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UTBSTraffic::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTBSTraffic, STATGROUP_Tickables);
}

UTBSTraffic::ELight UTBSTraffic::Phase(int32 Group, double Time)
{
	const double Now = FMath::Fmod(Time + (Group ? Cycle / 2 : 0), Cycle);
	return Now < 9 ? Green : Now < 11 ? Amber : Red;
}

float UTBSTraffic::Lane(const FRoute& Route, int32 Id) const
{
	const float Share = Route.bOneWay ? Route.Width : Route.Width / 2;
	const int32 Lanes = FMath::Max(1, FMath::FloorToInt32(Share / 310 + 0.15f));
	return (Id * 7 % Lanes + 0.5f) * Share / Lanes - (Route.bOneWay ? Share / 2 : 0);
}

void UTBSTraffic::Prepare(const ATBSCity& City)
{
	bReady = true;
	StopAt = City.Streets.Stop;
	for (const FTBSTrail& Trail : City.Streets.Routes)
	{
		FRoute& Route = Routes.AddDefaulted_GetRef();
		Route.Track = FTBSTrack2D(Trail);
		Route.Width = Trail.Width;
		Route.bOneWay = Trail.bOneWay;
		Route.Box = FBox2D(Trail.Points);
	}
	// Junctions close together are one crossing of divided streets, so they share the direction their groups go by.
	const TArray<FVector2D>& Nodes = City.Streets.Junctions;
	TArray<int32> Leader;
	for (int32 Index = 0; Index < Nodes.Num(); ++Index)
	{
		int32 Of = Index;
		for (int32 Other = 0; Other < Index && Of == Index; ++Other) if (FVector2D::Distance(Nodes[Other], Nodes[Index]) < 3000) Of = Leader[Other];
		Leader.Add(Of);
	}
	Axes.Init(FVector2D::ZeroVector, Nodes.Num());
	struct FPass { int32 Route, Node; double At; FVector2D Heading; };
	TArray<FPass> Passes;
	for (int32 Index = 0; Index < Routes.Num(); ++Index)
		for (int32 Node = 0; Node < Nodes.Num(); ++Node)
		{
			if (!Routes[Index].Box.ExpandBy(700).IsInside(Nodes[Node])) continue;
			const FTBSTrack2D& Track = Routes[Index].Track;
			double Away = 0;
			const double At = Track.Nearest(Nodes[Node], &Away);
			if (Away > 700) continue;
			const FVector2D Heading = (Track.At(At + 300) - Track.At(At - 300)).GetSafeNormal();
			Passes.Add({ Index, Node, At, Heading });
			FVector2D& Axis = Axes[Leader[Node]];
			if (Axis.IsZero()) Axis = Heading;
		}
	for (int32 Node = 0; Node < Nodes.Num(); ++Node) Axes[Node] = Axes[Leader[Node]].IsZero() ? FVector2D(1, 0) : Axes[Leader[Node]];
	for (const FPass& Pass : Passes)
	{
		FRoute& Route = Routes[Pass.Route];
		const int32 Of = Group(Pass.Heading, Axes[Pass.Node]);
		Route.Stops[0].Add({ Pass.At - StopAt - HalfCar, Of });
		Route.Stops[1].Add({ Route.Track.Long - Pass.At - StopAt - HalfCar, Of });
	}
	for (FRoute& Route : Routes)
		for (TArray<FStop>& Stops : Route.Stops)
		{
			Stops.Sort([](const FStop& A, const FStop& B) { return A.At < B.At; });
			// Nobody waits in the middle of a crossing for its other half.
			double Last = -1e9;
			Stops.RemoveAll([&Last](const FStop& Stop) { const bool bInside = Stop.At - Last < 3200; if (!bInside) Last = Stop.At; return bInside || Stop.At < 0; });
		}
	for (int32 Index = 0; Index < Routes.Num() && City.Cars.Num(); ++Index)
	{
		const int32 Count = FMath::Max(1, FMath::RoundToInt32(Routes[Index].Track.Long / (City.bSeeded ? 10000 : 14000)));
		if (Routes[Index].Track.Long < 3000) continue;
		for (int32 One = 0; One < Count; ++One)
		{
			FCar& Car = Cars.AddDefaulted_GetRef();
			Car.Id = Cars.Num() - 1;
			Car.Route = Index;
			Car.bBack = !Routes[Index].bOneWay && One % 2;
			Car.Along = (One + 0.37) * Routes[Index].Track.Long / Count;
			Car.Side = Lane(Routes[Index], Car.Id);
			Car.Speed = Fast;
			Place(Car);
		}
	}
	Lights(City);
	UE_LOG(LogTemp, Display, TEXT("traffic: %d cars on %d routes, %d junctions, %d poles"), Cars.Num(), Routes.Num(), Nodes.Num(), City.Streets.Poles.Num());
}

void UTBSTraffic::Lights(const ATBSCity& City)
{
	const TObjectPtr<UStaticMesh>* Found = City.Meshes.Find(TEXT("ball"));
	if (!Found) return;
	TArray<FTransform> Places[2][3];
	for (const FTBSPole& Pole : City.Streets.Poles)
	{
		const FTransform Where(FRotator(0, Pole.Yaw, 0), Pole.At);
		const FVector2D Heading(FRotator(0, Pole.Yaw + 90, 0).Vector());
		int32 Node = INDEX_NONE;
		double Near = 4500;
		for (int32 Index = 0; Index < City.Streets.Junctions.Num(); ++Index)
			if (const double Far = FVector2D::Distance(City.Streets.Junctions[Index], FVector2D(Pole.At)); Far < Near) { Near = Far; Node = Index; }
		const int32 Of = Group(Heading, Node == INDEX_NONE ? FVector2D(1, 0) : Axes[Node]);
		for (int32 Light = 0; Light < 3; ++Light)
			for (const FVector& Lamp : City.Lamps)
				Places[Of][Light].Add(FTransform(FRotator::ZeroRotator, Lamp + FVector(0, 0, Light == Red ? City.LampStep : Light == Green ? -City.LampStep : 0), FVector(City.LampSize / 50, City.LampSize / 150, City.LampSize / 50)) * Where);
	}
	AActor* Holder = GetWorld()->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Holder);
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
	if (const TObjectPtr<UStaticMesh>* Head = City.Meshes.Find(TEXT("signal_head")))
	{
		// The lamps' housings hang from the arm and look back at the cars.
		TArray<FTransform> Heads;
		for (const FTBSPole& Pole : City.Streets.Poles)
			for (const FVector& Lamp : City.Lamps) Heads.Add(FTransform(FRotator(0, -90, 0), FVector(Lamp.X, 0, Lamp.Z + 59)) * FTransform(FRotator(0, Pole.Yaw, 0), Pole.At));
		UInstancedStaticMeshComponent* Set = NewObject<UInstancedStaticMeshComponent>(Holder);
		Set->SetStaticMesh(Head->Get());
		Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Set->SetCanEverAffectNavigation(false);
		Set->SetupAttachment(Root);
		Set->RegisterComponent();
		Set->AddInstances(Heads, false);
	}
	static const TCHAR* const Names[] = { TEXT("lamp_green"), TEXT("lamp_amber"), TEXT("lamp_red") };
	for (int32 Of = 0; Of < 2; ++Of)
		for (int32 Light = 0; Light < 3; ++Light)
		{
			UInstancedStaticMeshComponent* Set = NewObject<UInstancedStaticMeshComponent>(Holder);
			Set->SetStaticMesh(Found->Get());
			if (const TObjectPtr<UMaterialInterface>* Look = City.Materials.Find(Names[Light])) Set->SetMaterial(0, Look->Get());
			Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Set->SetCanEverAffectNavigation(false);
			Set->SetCastShadow(false);
			Set->SetupAttachment(Root);
			Set->SetVisibility(false);
			Set->RegisterComponent();
			Set->AddInstances(Places[Of][Light], false);
			Lamps.Add(Set);
		}
}

void UTBSTraffic::Place(FCar& Car) const
{
	const FRoute& Route = Routes[Car.Route];
	const double Sign = Car.bBack ? -1 : 1, At = Car.bBack ? Route.Track.Long - Car.Along : Car.Along;
	// The mean direction over a car's length and a half takes the corners off the map's straight pieces.
	const FVector2D Front = Route.Track.At(At + Sign * 380), Back = Route.Track.At(At - Sign * 380);
	const FVector2D Heading = (Front - Back).GetSafeNormal();
	if (!Heading.IsZero()) Car.Heading = Heading;
	Car.At = Route.Track.At(At) + Right(Car.Heading) * Car.Side;
}

bool UTBSTraffic::Turn(FCar& Car)
{
	const FVector2D End = Car.At - Right(Car.Heading) * Car.Side;
	struct FWay { int32 Route; bool bBack; double Along; };
	TArray<FWay> Ways;
	for (int32 Index = 0; Index < Routes.Num(); ++Index)
	{
		if (Index == Car.Route || !Routes[Index].Box.ExpandBy(1400).IsInside(End)) continue;
		double Away = 0;
		const double At = Routes[Index].Track.Nearest(End, &Away);
		if (Away > 1400) continue;
		const double Long = Routes[Index].Track.Long;
		if (Long - At > 3000) Ways.Add({ Index, false, At });
		if (!Routes[Index].bOneWay && At > 3000) Ways.Add({ Index, true, Long - At });
	}
	// Not back the way it came.
	Ways.RemoveAll([&](const FWay& Way)
	{
		const FTBSTrack2D& Track = Routes[Way.Route].Track;
		const double At = Way.bBack ? Track.Long - Way.Along : Way.Along, Sign = Way.bBack ? -1 : 1;
		return ((Track.At(At + Sign * 900) - Track.At(At)).GetSafeNormal() | Car.Heading) < -0.4;
	});
	if (Ways.IsEmpty())
	{
		Car.Along = 0;
		return false;
	}
	else
	{
		const FWay& Way = Ways[FMath::RandHelper(Ways.Num())];
		Car.Route = Way.Route;
		Car.bBack = Way.bBack;
		Car.Along = Way.Along;
		Car.Side = Lane(Routes[Car.Route], Car.Id);
	}
	return true;
}

void UTBSTraffic::Refill(const FVector2D& Here)
{
	TArray<int32> Near;
	for (int32 Index = 0; Index < Routes.Num(); ++Index) if (Routes[Index].Track.Long > 3000 && Routes[Index].Box.ExpandBy(Show).IsInside(Here)) Near.Add(Index);
	int32 Farthest = INDEX_NONE;
	for (const FCar& Car : Cars) if (!Car.Body.IsValid() && Car.Away > 30000 && (Farthest == INDEX_NONE || Car.Away > Cars[Farthest].Away)) Farthest = Car.Id;
	if (Near.IsEmpty() || Farthest == INDEX_NONE) return;
	for (int32 Try = 0; Try < 24; ++Try)
	{
		FCar Trial = Cars[Farthest];
		Trial.Route = Near[FMath::RandHelper(Near.Num())];
		const FRoute& Route = Routes[Trial.Route];
		Trial.bBack = !Route.bOneWay && FMath::RandBool();
		Trial.Along = FMath::FRand() * (Route.Track.Long - 1000);
		Trial.Side = Lane(Route, Trial.Id);
		Trial.Owed = 0;
		Place(Trial);
		// At the edge of sight, and not on its way out of it.
		const FVector2D Way = Here - Trial.At;
		Trial.Away = Way.Size();
		if (Trial.Away < 11500 || Trial.Away > Show - 200 || (Way.GetSafeNormal() | Trial.Heading) < -0.2) continue;
		if (Cars.ContainsByPredicate([&Trial](const FCar& Other) { return Other.Id != Trial.Id && FVector2D::DistSquared(Other.At, Trial.At) < FMath::Square(2500.); })) continue;
		Cars[Farthest] = Trial;
		return;
	}
}

float UTBSTraffic::Room(const FCar& Car, const TArray<FVector>& People, const TArray<int32>& Active, double Time)
{
	double Gap = 1e6;
	for (const FStop& Stop : Routes[Car.Route].Stops[Car.bBack])
	{
		const double Far = Stop.At - Car.Along;
		if (Far < -40) continue;
		const ELight Light = Phase(Stop.Group, Time);
		// Too close to stop for amber.
		if (Light == Red || (Light == Amber && Far > 700)) Gap = FMath::Max(0., Far);
		break;
	}
	const_cast<FCar&>(Car).bAtLight = Gap < 150;
	for (const FVector& Who : People)
	{
		const FVector2D Way = FVector2D(Who) - Car.At;
		const double Ahead = Way | Car.Heading;
		if (Ahead > 0 && Who.Z < 260 && FMath::Abs(Way | Right(Car.Heading)) < 165) Gap = FMath::Min(Gap, FMath::Max(0., Ahead - 355));
	}
	if (Car.Pushy > 0) return float(Gap);
	for (const int32 Index : Active)
	{
		const FCar& Other = Cars[Index];
		if (Other.Id == Car.Id) continue;
		const FVector2D Way = Other.At - Car.At;
		const double Ahead = Way | Car.Heading, Across = FMath::Abs(Way | Right(Car.Heading)), Same = Other.Heading | Car.Heading;
		// Oncoming cars keep to their own side.
		if (Ahead <= 0 || Ahead > 2600 || Same < -0.6) continue;
		if (Across < (Same > 0.8 ? 190 : 330)) Gap = FMath::Min(Gap, FMath::Max(0., Ahead - (Same > 0.8 ? 620 : 560)));
	}
	return float(Gap);
}

void UTBSTraffic::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const ATBSCity* City = ATBSCity::Get(this);
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!City || !Player || City->Streets.Routes.IsEmpty()) return;
	if (!bReady) Prepare(*City);
	const double Time = GetWorld()->GetTimeSeconds();
	for (int32 Of = 0; Of < 2; ++Of)
	{
		const int32 Light = ShowLamps.GetValueOnGameThread() ? int32(Phase(Of, Time)) : 3;
		if (Light == Shown[Of] || Lamps.IsEmpty()) continue;
		Shown[Of] = Light;
		for (int32 Each = 0; Each < 3; ++Each) Lamps[Of * 3 + Each]->SetVisibility(Each == Light);
	}

	const FVector2D Here(Player->GetActorLocation());
	TArray<FVector> People = { Player->GetActorLocation() - FVector(0, 0, 89) };
	for (TActorIterator<ATBSEnemy> It(GetWorld()); It; ++It) if (It->IsAlive() && It->Kind != ETBSEnemy::Drone) People.Add(It->GetActorLocation() - FVector(0, 0, 100));
	if (const UTBSCrowd* Crowd = UTBSCrowd::Get(this))
		for (const ATBSCitizen* Who : Crowd->Everyone()) if (Who->Mood != ATBSCitizen::EMood::Away) People.Add(Who->GetActorLocation() - FVector(0, 0, 88));
	TArray<int32> Active;
	for (const FCar& Car : Cars) if (Car.Body.IsValid()) Active.Add(Car.Id);

	const float Frame = FMath::Min(DeltaTime, 0.1f);
	++Turns;
	if ((Empty += Frame) > 0.5f)
	{
		Empty = 0;
		if (Active.Num() < FMath::Min(Fewest, MostBodies.GetValueOnGameThread())) Refill(Here);
	}
	if (const int32 Every = Report.GetValueOnGameThread(); Every > 0 && int32(Time) / Every != int32(Time - DeltaTime) / Every)
	{
		int32 Near = 0, Waiting = 0, Stuck = 0;
		for (const FCar& Car : Cars)
		{
			Near += FVector2D::Distance(Car.At, Here) < 30000;
			Waiting += Car.Body.IsValid() && Car.bAtLight;
			Stuck += Car.Body.IsValid() && !Car.bAtLight && Car.Speed < 20;
		}
		UE_LOG(LogTemp, Display, TEXT("traffic at %.0f s: %d cars, %d within 300 m, %d to be seen, %d at a light, %d standing, %d offences"), Time, Cars.Num(), Near, Active.Num(), Waiting, Stuck, Ran);
	}
	for (FCar& Car : Cars)
	{
		const FRoute& Route = Routes[Car.Route];
		ATBSVehicle* Body = Car.Body.Get();
		if (!Body && Car.Away > 22000 && (Car.Id + Turns) % 8) { Car.Owed += Frame; continue; }
		const float Step = Frame + Car.Owed;
		Car.Owed = 0;
		double Moved = Fast * Step;
		if (Body)
		{
			const float Gap = Room(Car, People, Active, Time);
			Car.Speed = FMath::Min3(float(Fast), Car.Speed + 400 * Step, FMath::Sqrt(1100 * Gap));
			Moved = FMath::Min(Gap, Car.Speed * Step);
			Car.Pushy -= Step;
			Car.Stuck = Car.Speed < 20 && !Car.bAtLight ? Car.Stuck + Step : 0;
			// Two that wait for each other: after a while the one with the lower number goes first.
			if (Car.Stuck > 4 + (Car.Id % 5) * 0.7f) { Car.Stuck = 0; Car.Pushy = 3; }
			for (const FStop& Stop : Route.Stops[Car.bBack])
				if (Car.Along < Stop.At + 40 && Car.Along + Moved >= Stop.At + 40 && Phase(Stop.Group, Time) == Red) ++Ran;
		}
		else Car.Speed = Fast;
		Car.Along += Moved;
		// Where the streets give out the car leaves, and comes in again where there is room.
		const bool bGone = Car.Along >= Route.Track.Long && !Turn(Car);
		const FVector2D Was = Car.At;
		Place(Car);
		const double Far = Car.Away = FVector2D::Distance(Car.At, Here);
		if (Body && (bGone || Far > Drop || Active.Num() > MostBodies.GetValueOnGameThread()))
		{
			Body->SetActorHiddenInGame(true);
			Body->SetActorEnableCollision(false);
			Spare.Add(Body);
			Active.RemoveSingleSwap(Car.Id);
			Car.Body.Reset();
			continue;
		}
		if (Body && FVector2D::Distance(Was, Car.At) > 2000) ++Leapt;
		if (!Body)
		{
			if (Far > Show || Active.Num() >= MostBodies.GetValueOnGameThread()) continue;
			// Not on top of somebody.
			bool bFree = Far > 1500;
			for (const int32 Index : Active) bFree &= FVector2D::Distance(Cars[Index].At, Car.At) > 1100;
			for (const FVector& Who : People) bFree &= FVector2D::Distance(FVector2D(Who), Car.At) > 700;
			if (!bFree) continue;
			ATBSVehicle* Own = nullptr;
			if (Spare.Num()) Own = Spare.Pop();
			else if (FActorSpawnParameters How; true)
			{
				How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Own = GetWorld()->SpawnActor<ATBSVehicle>(FVector(Car.At, 76), FRotator::ZeroRotator, How);
			}
			if (!Own) continue;
			Own->Dress(City->Cars[Car.Id % City->Cars.Num()]);
			Own->SetActorHiddenInGame(false);
			Own->SetActorEnableCollision(true);
			Car.Body = Own;
			Active.Add(Car.Id);
			Own->SetActorLocationAndRotation(FVector(Car.At, 76), FRotator(0, FVector(Car.Heading, 0).Rotation().Yaw - 90, 0));
			continue;
		}
		// Changing streets is a jump on the map, so let the body steer there.
		if (FVector2D::Distance(Was, Car.At) < 2500)
		{
			const FVector2D Shape(Body->GetActorLocation());
			const double Lag = FVector2D::Distance(Shape, Car.At);
			if (Lag > 60) Car.At = Shape + (Car.At - Shape).GetSafeNormal() * FMath::Min(Lag, FMath::Max(Moved * 1.5, Lag * Step * 3));
		}
		const FRotator Now = Body->GetActorRotation(), Wish(0, FVector(Car.Heading, 0).Rotation().Yaw - 90, 0);
		Body->SetActorLocationAndRotation(FVector(Car.At, 76), FMath::RInterpTo(Now, Wish, Step, Moved > 1 ? 6 : 0.01f));
		Body->Roll(float(Moved));
	}
}
