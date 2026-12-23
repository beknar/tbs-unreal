#include "TBSCrowd.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "TBSAnim.h"
#include "TBSPlayer.h"

namespace
{
	TAutoConsoleVariable<int32> Wanted(TEXT("tbs.People"), UTBSCrowd::Most, TEXT("How many people may walk near the player"));
	constexpr float Stroll = 135, Run = 460;
	constexpr double Leave = 7500, Close = 2200, Until = 6200;
}

FTBSTrack2D::FTBSTrack2D(const FTBSTrail& Trail) : Points(Trail.Points), bLoop(Trail.bLoop)
{
	if (bLoop && Points.Num() > 2 && !Points[0].Equals(Points.Last(), 1)) Points.Add(FVector2D(Points[0]));
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		if (Index) Long += FVector2D::Distance(Points[Index - 1], Points[Index]);
		Before.Add(Long);
	}
}

double FTBSTrack2D::Fit(double Along) const
{
	if (!bLoop || Long <= 0) return FMath::Clamp(Along, 0., Long);
	Along = FMath::Fmod(Along, Long);
	return Along < 0 ? Along + Long : Along;
}

FVector2D FTBSTrack2D::At(double Along) const
{
	if (Points.Num() < 2) return Points.Num() ? Points[0] : FVector2D::ZeroVector;
	Along = Fit(Along);
	const int32 Next = FMath::Clamp(Algo::UpperBound(Before, Along), 1, Points.Num() - 1);
	const double Piece = Before[Next] - Before[Next - 1];
	return FMath::Lerp(Points[Next - 1], Points[Next], Piece > 0 ? (Along - Before[Next - 1]) / Piece : 0);
}

double FTBSTrack2D::Nearest(const FVector2D& Place, double* Away) const
{
	double Best = 1e18, Found = 0;
	for (int32 Index = 1; Index < Points.Num(); ++Index)
	{
		const FVector2D Piece = Points[Index] - Points[Index - 1];
		const double Share = FMath::Clamp(((Place - Points[Index - 1]) | Piece) / FMath::Max(1., Piece.SizeSquared()), 0., 1.);
		const double Far = FVector2D::DistSquared(Place, Points[Index - 1] + Piece * Share);
		if (Far < Best) { Best = Far; Found = Before[Index - 1] + Share * (Before[Index] - Before[Index - 1]); }
	}
	if (Away) *Away = FMath::Sqrt(Best);
	return Found;
}

ATBSCitizen::ATBSCitizen()
{
	PrimaryActorTick.bCanEverTick = false;
	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	RootComponent = Capsule;
	Capsule->InitCapsuleSize(30, 88);
	Capsule->SetCollisionProfileName(TEXT("Pawn"));
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Capsule->SetCanEverAffectNavigation(false);
	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Capsule);
	Mesh->SetRelativeLocationAndRotation(FVector(0, 0, -88), FRotator(0, -90, 0));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Mesh->bEnableUpdateRateOptimizations = true;
}

UTBSCrowd* UTBSCrowd::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UTBSCrowd>() : nullptr;
}

bool UTBSCrowd::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UTBSCrowd::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTBSCrowd, STATGROUP_Tickables);
}

void UTBSCrowd::Prepare(const ATBSCity& City)
{
	bReady = true;
	for (const FTBSTrail& Trail : City.Streets.Walks)
	{
		const FTBSTrack2D& Track = Trails.Emplace_GetRef(Trail);
		for (double Along = 0; Along < Track.Long; Along += 800) Spots.Add({ Trails.Num() - 1, float(Along), Track.At(Along) });
	}
	TArray<TObjectPtr<USkeletalMesh>> Looks;
	for (int32 Index = 0; const TObjectPtr<USkeletalMesh>* Found = City.Bodies.Find(*FString::Printf(TEXT("civ%d"), Index)); ++Index) Looks.Add(*Found);
	if (Looks.IsEmpty() || Spots.IsEmpty()) return;
	for (int32 Index = 0; Index < Most; ++Index)
	{
		FActorSpawnParameters How;
		How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATBSCitizen* Who = GetWorld()->SpawnActor<ATBSCitizen>(FVector(0, 0, -5000), FRotator::ZeroRotator, How);
		if (!Who) continue;
		Who->Mesh->SetSkeletalMeshAsset(Looks[Index % Looks.Num()]);
		Who->Mesh->SetAnimInstanceClass(UTBSAnim::StaticClass());
		Who->SetActorHiddenInGame(true);
		Who->SetActorEnableCollision(false);
		People.Add(Who);
	}
}

bool UTBSCrowd::InView(const FVector& Place) const
{
	const APlayerController* Mind = GetWorld()->GetFirstPlayerController();
	if (!Mind) return false;
	FVector Eye;
	FRotator Turn;
	Mind->GetPlayerViewPoint(Eye, Turn);
	if (((Place - Eye).GetSafeNormal() | Turn.Vector()) < 0.6) return false;
	FHitResult Wall;
	return !GetWorld()->LineTraceSingleByChannel(Wall, Eye, Place + FVector(0, 0, 40), ECC_Visibility);
}

bool UTBSCrowd::Place(ATBSCitizen& Who, const FVector& Player, bool bSettled)
{
	if (Near.IsEmpty()) return false;
	const FSpot& Spot = Spots[Near[FMath::RandHelper(Near.Num())]];
	const double Far = FVector2D::Distance(Spot.At, FVector2D(Player));
	if (Far < (bSettled ? Close : 800) || Far > Until) return false;
	FHitResult Floor;
	const FVector Top(Spot.At, 260);
	FCollisionQueryParams Query(TEXT("Citizen"), false, &Who);
	if (!GetWorld()->LineTraceSingleByChannel(Floor, Top, Top - FVector(0, 0, 500), ECC_Visibility, Query) || FMath::Abs(Floor.ImpactPoint.Z) > 70) return false;
	const FVector Stand = Floor.ImpactPoint + FVector(0, 0, 91);
	if (bSettled && InView(Stand)) return false;
	if (GetWorld()->OverlapBlockingTestByChannel(Stand, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(34, 84), Query)) return false;
	Who.Trail = Spot.Trail;
	Who.Along = Spot.Along;
	Who.Way = FMath::RandBool() ? 1 : -1;
	Who.Mood = ATBSCitizen::EMood::Walk;
	Who.Clock = FMath::FRandRange(3.f, 12.f);
	Who.Blocked = Who.Speed = 0;
	const FVector2D Next = Trails[Spot.Trail].At(Spot.Along + Who.Way * 100) - Spot.At;
	Who.SetActorLocationAndRotation(Stand, FVector(Next, 0).Rotation());
	Who.SetActorHiddenInGame(false);
	Who.SetActorEnableCollision(true);
	return true;
}

void UTBSCrowd::Reset()
{
	for (ATBSCitizen* Who : People)
	{
		Who->Mood = ATBSCitizen::EMood::Away;
		Who->SetActorHiddenInGame(true);
		Who->SetActorEnableCollision(false);
	}
	bFresh = true;
	Quiet = 0;
}

void UTBSCrowd::Alarm(const FVector& Danger)
{
	// A machine gun need not frighten them again with every round.
	if (Quiet > 0) return;
	Quiet = 0.7f;
	for (ATBSCitizen* Who : People)
	{
		const FVector Here = Who->GetActorLocation();
		if (Who->Mood == ATBSCitizen::EMood::Away || FVector::Dist2D(Here, Danger) > 2800 || FMath::Abs(Here.Z - Danger.Z) > 350) continue;
		if (Who->Mood == ATBSCitizen::EMood::Flee) continue;
		// Along their own pavement, to wherever is farthest and best hidden.
		const FTBSTrack2D& Track = Trails[Who->Trail];
		double Top = -1e9;
		for (const float Way : { -1.f, 1.f })
			for (double Reach = 600; Reach <= 5400; Reach += 800)
			{
				const double Along = Who->Along + Way * Reach;
				if (!Track.bLoop && (Along < 0 || Along > Track.Long)) break;
				const FVector Spot(Track.At(Along), Here.Z);
				FHitResult Wall;
				const bool bHidden = GetWorld()->LineTraceSingleByChannel(Wall, Danger + FVector(0, 0, 40), Spot, ECC_Visibility);
				const double Score = FVector::Dist2D(Spot, Danger) + (bHidden ? 4000 : 0) - Reach * 0.35;
				if (Score > Top) { Top = Score; Who->Goal = Along; Who->Way = Way; }
			}
		if (Top < -1e8) continue;
		Who->Mood = ATBSCitizen::EMood::Flee;
		Who->Clock = 14;
		Who->Blocked = 0;
	}
}

void UTBSCrowd::Walk(ATBSCitizen& Who, float DeltaTime)
{
	using enum ATBSCitizen::EMood;
	const ATBSCity* City = ATBSCity::Get(this);
	const FTBSTrack2D& Track = Trails[Who.Trail];
	Who.Clock -= DeltaTime;
	const TCHAR* Name = TEXT("civ_idle");
	float Wish = 0;
	switch (Who.Mood)
	{
	case Walk:
		Wish = Stroll;
		if (Who.Clock <= 0)
		{
			// A moment to look about, and one time in five they have forgotten something.
			Who.Mood = Wait;
			Who.Clock = FMath::FRandRange(0.4f, 1.8f);
			if (FMath::FRand() < 0.22f) Who.Way = -Who.Way;
		}
		break;
	case Wait:
		if (Who.Clock <= 0) { Who.Mood = Walk; Who.Clock = FMath::FRandRange(6.f, 22.f); }
		break;
	case Flee:
		Wish = Run;
		if ((Who.Goal - Who.Along) * Who.Way <= 0 || Who.Clock <= 0) { Who.Mood = Hide; Who.Clock = 4.5f; }
		break;
	case Hide:
		Name = TEXT("civ_crouch");
		if (Who.Clock <= 0) { Who.Mood = Walk; Who.Clock = FMath::FRandRange(6.f, 22.f); }
		break;
	default:
		return;
	}
	Who.Speed = FMath::FInterpConstantTo(Who.Speed, Wish, DeltaTime, 900);
	if (Who.Speed > 5)
	{
		Who.Along += Who.Way * Who.Speed * DeltaTime;
		if (!Track.bLoop && (Who.Along < 0 || Who.Along > Track.Long)) { Who.Along = Track.Fit(Who.Along); Who.Way = -Who.Way; if (Who.Mood == Flee) Who.Clock = 0; }
		// Head for a point a little way on, so corners come out round.
		const FVector Here = Who.GetActorLocation();
		const FVector2D Aim = Track.At(Who.Along + Who.Way * 70) - FVector2D(Here);
		const FVector Step = FVector(Aim.GetSafeNormal(), 0) * Who.Speed * DeltaTime;
		FHitResult Wall;
		FCollisionQueryParams Query(TEXT("Citizen"), false, &Who);
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(26, 60);
		const FVector Chest = Here + FVector(0, 0, 22);
		FVector To = Here + Step;
		if (GetWorld()->SweepSingleByChannel(Wall, Chest, Chest + Step.GetSafeNormal() * 45, FQuat::Identity, ECC_Pawn, Shape, Query))
		{
			// Round whatever stands there, keeping to the right.
			const FVector Side = FVector(-Step.Y, Step.X, 0).GetSafeNormal();
			To = Here + (Side * 0.9f + Step.GetSafeNormal() * 0.2f) * Who.Speed * DeltaTime;
			if (Wall.bStartPenetrating || GetWorld()->SweepTestByChannel(Chest, Chest + Side * 40, FQuat::Identity, ECC_Pawn, Shape, Query)) To = Here;
			Who.Along -= Who.Way * Who.Speed * DeltaTime * 0.7;
			Who.Blocked += DeltaTime;
			if (Who.Blocked > 1.6f)
			{
				Who.Blocked = 0;
				Who.Way = -Who.Way;
				if (Who.Mood == Flee) Who.Clock = 0;
			}
		}
		else Who.Blocked = FMath::Max(0.f, Who.Blocked - DeltaTime * 0.5f);
		// The line she follows may have got ahead while something was in the way.
		if (FVector2D::Distance(Track.At(Who.Along), FVector2D(To)) > 260) Who.Along = Track.Nearest(FVector2D(To));
		FHitResult Floor;
		if (GetWorld()->LineTraceSingleByChannel(Floor, To + FVector(0, 0, 20), To - FVector(0, 0, 160), ECC_Visibility, Query))
			To.Z = FMath::FInterpTo(Here.Z, Floor.ImpactPoint.Z + 88, DeltaTime, 14);
		Who.SetActorLocationAndRotation(To, FMath::RInterpTo(Who.GetActorRotation(), FVector(Aim, 0).Rotation(), DeltaTime, 7));
		Name = Who.Speed > 250 ? TEXT("civ_run") : TEXT("civ_walk");
	}
	if (UTBSAnim* Playing = Cast<UTBSAnim>(Who.Mesh->GetAnimInstance()); Playing && City)
	{
		const float Rate = Who.Speed > 250 ? Who.Speed / 590 : Who.Speed > 5 ? FMath::Max(0.4f, Who.Speed / 220) : 1;
		Playing->Pose.Base.Play(City->Clip(Name), 0.25f, true, Rate);
		Playing->Pose.Tick(DeltaTime);
	}
}

void UTBSCrowd::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const ATBSCity* City = ATBSCity::Get(this);
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!City || !Player || City->Streets.Walks.IsEmpty()) return;
	if (!bReady) Prepare(*City);
	if (People.IsEmpty()) return;
	Quiet -= DeltaTime;
	const FVector Here = Player->GetActorLocation();
	if (FVector2D::Distance(Looked, FVector2D(Here)) > 1000)
	{
		Looked = FVector2D(Here);
		Near.Reset();
		for (int32 Index = 0; Index < Spots.Num(); ++Index) if (FVector2D::Distance(Spots[Index].At, Looked) < Until) Near.Add(Index);
	}
	bool bAll = true;
	int32 Left = Wanted.GetValueOnGameThread();
	for (ATBSCitizen* Who : People)
	{
		const bool bExtra = --Left < 0;
		if (bExtra && Who->Mood == ATBSCitizen::EMood::Away) continue;
		if (Who->Mood != ATBSCitizen::EMood::Away)
		{
			if (bExtra || FVector::Dist2D(Who->GetActorLocation(), Here) > Leave)
			{
				Who->Mood = ATBSCitizen::EMood::Away;
				Who->SetActorHiddenInGame(true);
				Who->SetActorEnableCollision(false);
			}
			else Walk(*Who, DeltaTime);
			continue;
		}
		// At the start they may appear in plain sight; later only where nobody looks.
		for (int32 Try = 0; Try < (bFresh ? 12 : 2) && Who->Mood == ATBSCitizen::EMood::Away; ++Try) Place(*Who, Here, !bFresh);
		bAll &= Who->Mood != ATBSCitizen::EMood::Away;
	}
	Fresh = bFresh ? Fresh + DeltaTime : 0;
	if (bAll || Fresh > 3) bFresh = false;
}
