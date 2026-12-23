#include "TBSEnemy.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "TBSAnim.h"
#include "TBSCity.h"
#include "TBSCrowd.h"
#include "TBSGame.h"

const FTBSEnemyKind& ATBSEnemy::Describe(ETBSEnemy Kind)
{
	static const FTBSEnemyKind Kinds[] = {
		{ TEXT("thug"), 3, 1.55f, 1.84f, 0.92f, 0.36f, 2.1f, 14, 16, 10, 21, 3.3f, 0.75f, 6, 1.35f, FLinearColor(0.75f, 0.8f, 0.9f) },
		{ TEXT("alien"), 4, 2.5f, 2.18f, 1.08f, 0.38f, 2.45f, 14, 22, 11, 24, 3.2f, 0.8f, 0, 1.65f, FLinearColor(0.25f, 1, 0.6f) },
		{ TEXT("monster"), 8, 1.25f, 2.7f, 1.3f, 0.62f, 3, 26, 12, 16, 28, 4, 1, 0, 1.9f, FLinearColor(1, 0.32f, 0.06f) },
		{ TEXT("construct"), 6, 1, 2.27f, 1.12f, 0.45f, 2.55f, 14, 40, 9, 32, 3.1f, 0.65f, 0, 1.65f, FLinearColor(1, 0.85f, 0.45f) },
		// A drone's height is only its body. It hovers with its middle 1.85 m up.
		{ TEXT("drone"), 2, 2, 0.44f, 0.4f, 0.4f, 0.8f, 14, 34, 6, 27, 3.5f, 0.65f, 0, 0.36f, FLinearColor(1, 0.3f, 0.25f) },
	};
	return Kinds[int32(Kind)];
}

ATBSEnemy::ATBSEnemy()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::Disabled;
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bRunPhysicsWithNoController = true;
	GetCharacterMovement()->GravityScale = 1700.f / 980;
	GetCharacterMovement()->MaxAcceleration = 5000;
	GetCharacterMovement()->BrakingDecelerationWalking = 5000;
	GetCharacterMovement()->MaxStepHeight = 42;
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Charge = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Charge"));
	Charge->SetupAttachment(RootComponent);
	Charge->SetVisibility(false);
	Tool = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Tool"));
	Tool->SetupAttachment(GetMesh(), TEXT("hand_r"));
	Gun = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Gun"));
	Gun->SetupAttachment(GetMesh(), TEXT("hand_r"));
	Gun->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	for (UStaticMeshComponent* Part : { Charge.Get(), Tool.Get() }) Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

UTBSAnim* ATBSEnemy::Anim() const
{
	return Cast<UTBSAnim>(GetMesh()->GetAnimInstance());
}

void ATBSEnemy::Become(ETBSEnemy InKind, int32 Index)
{
	Kind = InKind;
	const FTBSEnemyKind& Is = Describe(Kind);
	Health = Is.Health;
	Cooldown = 1.2f + Index * 0.62f;
	GetCapsuleComponent()->SetCapsuleSize(Is.Radius * 100, Is.Half * 100);
	const ATBSCity* City = ATBSCity::Get(this);
	if (!City) return;
	if (const TObjectPtr<USkeletalMesh>* Found = City->Bodies.Find(Is.Name))
	{
		USkeletalMesh* Shape = Found->Get();
		GetMesh()->SetSkeletalMeshAsset(Shape);
		const float Tall = Shape->GetImportedBounds().Origin.Z + Shape->GetImportedBounds().BoxExtent.Z;
		if (Kind == ETBSEnemy::Drone)
		{
			// Modelled small and round its own middle.
			const float Size = Is.Height * 100 / FMath::Max(1., 2 * Shape->GetImportedBounds().BoxExtent.Z);
			GetMesh()->SetRelativeScale3D(FVector(FMath::Min(Size, 2.4f)));
			GetMesh()->SetRelativeLocationAndRotation(-Shape->GetImportedBounds().Origin * GetMesh()->GetRelativeScale3D().X, FRotator(0, -90, 0));
			GetCharacterMovement()->SetMovementMode(MOVE_Flying);
			GetCharacterMovement()->DefaultLandMovementMode = MOVE_Flying;
			GetCharacterMovement()->BrakingDecelerationFlying = 1200;
			GetCharacterMovement()->MaxAcceleration = 1500;
			Bob = Index * 1.7f;
		}
		else
		{
			GetMesh()->SetRelativeScale3D(FVector(Is.Height * 100 / Tall));
			GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -Is.Half * 100), FRotator(0, -90, 0));
		}
	}
	GetMesh()->SetAnimInstanceClass(UTBSAnim::StaticClass());
	if (const TObjectPtr<UStaticMesh>* Ball = City->Meshes.Find(TEXT("ball"))) Charge->SetStaticMesh(Ball->Get());
	const FName Glow(*(FString(TEXT("glow_")) + Is.Name));
	if (const TObjectPtr<UMaterialInterface>* Found = City->Materials.Find(Glow)) Charge->SetMaterial(0, Found->Get());
	if (Kind == ETBSEnemy::Thug)
	{
		if (const TObjectPtr<UStaticMesh>* Found = City->Meshes.Find(TEXT("cleaver"))) Tool->SetStaticMesh(Found->Get());
		if (const FTransform* Grip = City->Grips.Find(TEXT("cleaver"))) Tool->SetRelativeTransform(*Grip);
	}
	if (Kind == ETBSEnemy::Construct)
	{
		if (const TObjectPtr<USkeletalMesh>* Found = City->Bodies.Find(TEXT("construct_gun"))) Gun->SetSkeletalMeshAsset(Found->Get());
		if (const FTransform* Grip = City->Grips.Find(TEXT("construct_gun"))) Gun->SetRelativeTransform(*Grip);
	}
	if (bFriend)
	{
		// Out of everyone's way: it only walks on the ground and is never in the line of fire.
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	}
	Move(TEXT("idle"), 1);
}

void ATBSEnemy::Shove(const FVector& Way, float Metres)
{
	if (!IsAlive()) return;
	SetActorLocation(GetActorLocation() + Way.GetSafeNormal2D() * Metres * 100, true);
	PathAge = 1;
}

void ATBSEnemy::Serve(const FVector& Goal)
{
	const FVector Toward = (Goal - GetActorLocation()).GetSafeNormal2D();
	const float Range = FVector::Dist2D(Goal, GetActorLocation()) / 100, Passed = GetWorld()->GetDeltaSeconds();
	SetActorRotation(FMath::RInterpTo(GetActorRotation(), Toward.Rotation(), Passed, 10));
	PathAge += Passed;
	if (Range > 1.8f)
	{
		WalkTo(Goal, 5);
		if (Acting <= 0) Move(TEXT("run"), 1);
	}
	else if (Acting <= 0) Move(TEXT("idle"), 1);
}

void ATBSEnemy::Swing()
{
	Act(TEXT("attack"), 1.4f);
}

FVector ATBSEnemy::BarPlace() const
{
	const FTBSEnemyKind& Is = Describe(Kind);
	return GetActorLocation() + FVector(0, 0, (Is.BarHeight - Is.Half) * 100);
}

FVector ATBSEnemy::ShotOrigin() const
{
	const FTBSEnemyKind& Is = Describe(Kind);
	return GetActorLocation() + FVector(0, 0, (Is.Origin - Is.Half) * 100);
}

void ATBSEnemy::Move(const TCHAR* Clip, float Rate, float Fade)
{
	UTBSAnim* Playing = Anim();
	const ATBSCity* City = ATBSCity::Get(this);
	if (Playing && City) Playing->Pose.Base.Play(City->Clip(*(FString(Describe(Kind).Name) + TEXT("_") + Clip)), Fade, true, Rate, false, Kind != ETBSEnemy::Monster);
}

void ATBSEnemy::Act(const TCHAR* Clip, float Rate)
{
	UTBSAnim* Playing = Anim();
	const ATBSCity* City = ATBSCity::Get(this);
	if (!Playing || !City) return;
	UAnimSequence* Found = City->Clip(*(FString(Describe(Kind).Name) + TEXT("_") + Clip));
	if (!Found) return;
	Playing->Pose.Base.Play(Found, 0.12f, false, Rate, true, Kind != ETBSEnemy::Monster);
	Acting = Found->GetPlayLength() / Rate - 0.15f;
}

bool ATBSEnemy::Sees(const FVector& Target) const
{
	FCollisionQueryParams Query(TEXT("Sight"), false, this);
	for (TActorIterator<ATBSEnemy> It(GetWorld()); It; ++It) Query.AddIgnoredActor(*It);
	FHitResult Wall;
	return !GetWorld()->LineTraceSingleByChannel(Wall, ShotOrigin(), Target, ECC_Visibility, Query);
}

void ATBSEnemy::TakeHit(float Amount, const FVector& Point, const FVector& Along)
{
	if (!IsAlive() || bFriend) return;
	Health = FMath::Max(0.f, Health - Amount);
	Stun = FMath::Max(Stun, 0.32f);
	const ATBSCity* City = ATBSCity::Get(this);
	const FVector Here = GetActorLocation();
	const bool bBeast = Kind == ETBSEnemy::Alien || Kind == ETBSEnemy::Monster;
	const float Pitch = Kind == ETBSEnemy::Alien ? 1.35f : 1;
	if (City)
	{
		City->Effect(Kind == ETBSEnemy::Alien ? TEXT("energy") : TEXT("impact"), Point, (-Along).Rotation(), 0.5f);
		City->PlayAt(TEXT("impact"), Here, 0.7f);
		if (IsMachine()) City->PlayAt(IsAlive() ? TEXT("clank") : TEXT("wreck"), Here, 0.8f, Kind == ETBSEnemy::Drone ? 1.5f : 1);
		if (bBeast) City->PlayAt(IsAlive() ? TEXT("growl") : TEXT("fall"), Here, 0.65f, Pitch);
	}
	if (IsAlive())
	{
		// The people flinch on top of whatever they are doing. The monster has a clip of its own.
		if (Kind == ETBSEnemy::Monster) Act(TEXT("hit"), 1.8f);
		else if (UTBSAnim* Playing = Anim(); Playing && City && Kind != ETBSEnemy::Drone) Playing->Pose.Add(City->Clip(TEXT("flinch")), 1, 1.3f);
		return;
	}
	if (Kind == ETBSEnemy::Drone)
	{
		// It drops out of the air, spinning, and bursts where it lands.
		Fall = 0.72f;
		FHitResult Floor;
		FCollisionQueryParams Query(TEXT("Wreck"), false, this);
		Ground = GetWorld()->LineTraceSingleByChannel(Floor, Here, Here - FVector(0, 0, 3000), ECC_Visibility, Query) ? Floor.ImpactPoint.Z + 12 : Here.Z;
		if (City) City->Effect(TEXT("boom_big"), Here, FRotator::ZeroRotator, 0.35f);
	}
	else if (City) City->PlayAt(TEXT("body"), Here, 0.7f);
	if (UTBSAnim* Playing = Anim(); Playing && City && Kind != ETBSEnemy::Drone)
	{
		Playing->Pose.Extra.Reset();
		Playing->Pose.Base.Play(City->Clip(*(FString(Describe(Kind).Name) + TEXT("_death"))), 0.1f, false, 1, true, false);
	}
	// The monster's own clip ends on the ground.
	if (Kind != ETBSEnemy::Monster && Kind != ETBSEnemy::Drone && GetMesh()->GetPhysicsAsset()) Drop = Kind == ETBSEnemy::Construct ? 0.2f : 0.35f;
	Push = Along.GetSafeNormal2D() * 150;
	Charge->SetVisibility(false);
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetCharacterMovement()->DisableMovement();
	GetCharacterMovement()->StopMovementImmediately();
	if (ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>()) Game->Killed(this);
}

void ATBSEnemy::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	ATBSPlayer* Player = Cast<ATBSPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (IsAlive())
	{
		Acting -= DeltaTime;
		SlowFor -= DeltaTime;
		DrowsyFor -= DeltaTime;
		FrailFor -= DeltaTime;
		const bool bActive = Game && Game->IsPlaying() && Player;
		if (bFriend) { if (!bActive && Acting <= 0) Move(TEXT("idle"), 1); }
		else if (bActive) Think(DeltaTime, Player);
		else
		{
			Charge->SetVisibility(false);
			if (Kind == ETBSEnemy::Drone) Hover(DeltaTime, FVector::ZeroVector, 0);
			if (Acting <= 0) Move(TEXT("idle"), 1);
		}
	}
	else if (Fall > 0)
	{
		const float Passed = FMath::Min(Fall, DeltaTime);
		const FVector Here = GetActorLocation();
		SetActorLocation(FVector(Here.X + Push.X * Passed, Here.Y + Push.Y * Passed, FMath::Lerp(Here.Z, double(Ground), FMath::Square(1 - (Fall - Passed) / 0.72f))));
		AddActorWorldRotation(FRotator(190 * Passed, 620 * Passed, 0));
		Fall -= DeltaTime;
		if (const ATBSCity* City = ATBSCity::Get(this); City && Fall <= 0)
		{
			SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, Ground));
			SetActorRotation(FRotator(14, GetActorRotation().Yaw, 160));
			City->Effect(TEXT("boom_big"), GetActorLocation(), FRotator::ZeroRotator, 0.5f);
			City->PlayAt(TEXT("wreck"), GetActorLocation(), 0.9f);
		}
	}
	else if (Drop > 0 && (Drop -= DeltaTime) <= 0) TBSCollapse(GetMesh(), Push);
	if (UTBSAnim* Playing = Anim()) Playing->Pose.Tick(DeltaTime);
}

void ATBSEnemy::Think(float DeltaTime, ATBSPlayer* Player)
{
	const FTBSEnemyKind& Is = Describe(Kind);
	const ATBSCity* City = ATBSCity::Get(this);
	const FVector Feet = Player->GetActorLocation() - FVector(0, 0, Player->GetSimpleCollisionHalfHeight());
	FVector Toward = Player->GetActorLocation() - GetActorLocation();
	const float Rise = Toward.Z + Is.Half * 100 - 89;
	Toward.Z = 0;
	const float Range = Toward.Size() / 100;
	Toward.Normalize();
	if (Kind == ETBSEnemy::Monster && !bRoared && Range < 19)
	{
		bRoared = true;
		if (City) City->PlayAt(TEXT("roar"), GetActorLocation(), 0.6f);
	}
	SetActorRotation(FMath::RInterpTo(GetActorRotation(), Toward.Rotation(), DeltaTime, 10));
	const float Whole = DeltaTime;
	if (DrowsyFor > 0) DeltaTime *= 0.35f;          // too drowsy to do anything quickly
	Cooldown -= DeltaTime;
	PathAge += Whole;
	bool bRunning = false;
	const bool bDrone = Kind == ETBSEnemy::Drone;
	if (bDrone) Hover(Whole, Toward, Range);
	if (Stun > 0)
	{
		Stun -= Whole;
		Winding = 0;
		Cooldown = FMath::Max(0.6f, Cooldown);
		if (!bDrone) WalkTo(GetActorLocation() - Toward * 100, 1);
	}
	else if (Winding > 0)
	{
		Winding -= DeltaTime;
		if (Winding <= 0)
		{
			Launch(Player);
			Cooldown = Is.Pause;
			if (Kind == ETBSEnemy::Construct) Act(TEXT("throw"), 1);
		}
	}
	else if (Range > 1.75f)
	{
		if (Range < Is.Reach && Range > 4 && Cooldown <= 0 && Sees(Feet + FVector(0, 0, 96)))
		{
			Winding = Is.WindUp;
			if (!IsMachine()) Act(TEXT("throw"), 1);
		}
		else if (!bDrone)
		{
			bRunning = !Stamina.bExhausted && Range > 7 && (Cooldown > 0 || Range > Is.Reach);
			const float Speed = Is.Speed * (bRunning ? 2.15f : 1) * Share();
			WalkTo(Player->GetActorLocation(), Speed);
			// Playback follows the feet: how far each clip steps in a second.
			const float Pace = Kind == ETBSEnemy::Monster ? (bRunning ? 3.4f : 1.5f) : bRunning ? 5.9f : 2.9f;
			const bool bLongStride = Kind != ETBSEnemy::Monster && Speed > 3.6f;
			if (Acting <= 0) Move(bRunning && (Kind == ETBSEnemy::Monster || bLongStride) ? TEXT("run") : TEXT("walk"),
				FMath::Clamp(Speed / (bRunning && !bLongStride && Kind != ETBSEnemy::Monster ? 2.9f : Pace), 0.55f, 1.6f));
		}
	}
	else
	{
		if (Acting <= 0) Move(TEXT("idle"), 1);
		if (FMath::Abs(Rise) < 230 && Sees(Feet + FVector(0, 0, 100)))
		{
			Delay -= DeltaTime;
			if (Delay <= 0)
			{
				Delay = 1;
				Act(TEXT("attack"), Kind == ETBSEnemy::Monster ? 2.4f : 1.4f);
				if (City && Kind != ETBSEnemy::Thug) City->PlayAt(TEXT("attack"), GetActorLocation(), 0.65f, Kind == ETBSEnemy::Alien ? 1.35f : 1);
				if (IsMachine() && City) City->PlayAt(TEXT("clank"), GetActorLocation(), 0.8f);
				Player->Damage(Is.Melee, this);
			}
		}
	}
	Stamina.Update(DeltaTime, bRunning && GetVelocity().Size2D() > 10);
	Charge->SetVisibility(Winding > 0 && Kind != ETBSEnemy::Thug);
	Gun->SetVisibility(Kind == ETBSEnemy::Construct);
	if (Winding > 0)
	{
		Charge->SetWorldLocation(ShotOrigin() + Toward * (Kind == ETBSEnemy::Monster ? 95 : 62));
		Charge->SetWorldScale3D(FVector(2 * (0.07f + 0.16f * (1 - Winding / Is.WindUp))));
	}
}

void ATBSEnemy::WalkTo(const FVector& Goal, float Speed)
{
	GetCharacterMovement()->MaxWalkSpeed = GetCharacterMovement()->MaxFlySpeed = Speed * 100;
	const FVector Here = GetActorLocation();
	if (PathAge > 0.35f)
	{
		PathAge = 0;
		Path.Reset();
		Step = 1;
		if (const UNavigationPath* Found = UNavigationSystemV1::FindPathToLocationSynchronously(this, Here, Goal, this))
			if (Found->IsValid()) Path = Found->PathPoints;
		bHasPath = Path.Num() > 1;
	}
	while (Path.IsValidIndex(Step) && FVector::DistSquared2D(Path[Step], Here) < 45 * 45) ++Step;
	// Where no path is known, head straight there and slide along whatever is in the way.
	const FVector Next = Path.IsValidIndex(Step) && Stun <= 0 ? Path[Step] : Goal;
	AddMovementInput((Next - Here).GetSafeNormal2D(), 1);
}

void ATBSEnemy::Hover(float DeltaTime, const FVector& Toward, float Range)
{
	Bob += DeltaTime;
	const FVector Here = GetActorLocation();
	FHitResult Floor;
	FCollisionQueryParams Query(TEXT("Hover"), false, this);
	const bool bFloor = GetWorld()->LineTraceSingleByChannel(Floor, Here, Here - FVector(0, 0, 3000), ECC_Visibility, Query);
	const float Height = (bFloor ? Floor.ImpactPoint.Z : 0) + 185 + 35 * FMath::Sin(Bob * 3);
	FVector Wish(0, 0, FMath::Clamp((Height - Here.Z) / 40, -1.f, 1.f));
	if (Range > 0 && Stun <= 0)
	{
		// It closes in, then circles seven to ten metres out.
		const float Side = GetUniqueID() % 2 ? 1 : -1;
		const FVector Round(-Toward.Y * Side, Toward.X * Side, 0);
		Wish += Range > 10 ? Toward : Range < 7 ? Round * 0.6f - Toward * 0.7f : Round * 0.7f;
	}
	GetCharacterMovement()->MaxFlySpeed = Describe(Kind).Speed * (Range > 12 && !Stamina.bExhausted ? 215 : 130) * Share();
	AddMovementInput(Wish.GetClampedToMaxSize(1), 1);
	const FVector Local = GetActorRotation().UnrotateVector(GetVelocity());
	if (Acting <= 0) Move(FMath::Abs(Local.X) < 40 && FMath::Abs(Local.Y) < 40 ? TEXT("idle") : FMath::Abs(Local.X) > FMath::Abs(Local.Y) ? (Local.X > 0 ? TEXT("front") : TEXT("back")) : Local.Y > 0 ? TEXT("right") : TEXT("left"), 1, 0.3f);
}

void ATBSEnemy::Launch(ATBSPlayer* Player)
{
	if (UTBSCrowd* Crowd = UTBSCrowd::Get(this)) Crowd->Alarm(GetActorLocation());
	const FTBSEnemyKind& Is = Describe(Kind);
	FActorSpawnParameters Spawn;
	Spawn.Owner = this;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Feet = Player->GetActorLocation() - FVector(0, 0, Player->GetSimpleCollisionHalfHeight());
	const FVector Target = Feet + FVector(0, 0, 96);
	const FVector From = ShotOrigin() + (Target - ShotOrigin()).GetSafeNormal2D() * 45;
	if (ATBSShot* Shot = GetWorld()->SpawnActor<ATBSShot>(From, FRotator::ZeroRotator, Spawn)) Shot->Launch(Is, Kind, Target);
}

ATBSShot::ATBSShot()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ATBSShot::Launch(const FTBSEnemyKind& Kind, ETBSEnemy Type, const FVector& Target)
{
	From = Cast<ATBSEnemy>(GetOwner());
	const FVector Way = Target - GetActorLocation();
	const float Flight = Way.Size() / (Kind.ShotSpeed * 100);
	Velocity = Way.GetSafeNormal() * Kind.ShotSpeed * 100;
	Drop = Kind.Drop * 100;
	Velocity.Z += Drop * Flight / 2;
	Life = Flight + 0.55f;
	Power = Kind.ShotDamage;
	const ATBSCity* City = ATBSCity::Get(this);
	if (!City) return;
	const bool bBlade = Type == ETBSEnemy::Thug;
	if (const TObjectPtr<UStaticMesh>* Found = City->Meshes.Find(bBlade ? TEXT("cleaver") : TEXT("ball"))) Body->SetStaticMesh(Found->Get());
	if (!bBlade)
	{
		if (const TObjectPtr<UMaterialInterface>* Found = City->Materials.Find(*(FString(TEXT("glow_")) + Kind.Name))) Body->SetMaterial(0, Found->Get());
		const bool bRound = Type == ETBSEnemy::Construct || Type == ETBSEnemy::Drone;
		const float Size = Type == ETBSEnemy::Monster ? 0.46f : bRound ? 0.06f : 0.2f;
		SetActorScale3D(Type == ETBSEnemy::Monster ? FVector(Size) : FVector(Size * (bRound ? 14 : 4), Size, Size));
		if (bRound) City->Effect(TEXT("muzzle"), GetActorLocation(), Velocity.Rotation(), 0.35f);
	}
	Tumble = bBlade ? 1100 : 0;
	SetActorRotation(Velocity.Rotation());
	City->PlayAt(bBlade ? TEXT("jump") : Type == ETBSEnemy::Monster ? TEXT("shot_fire") : Type == ETBSEnemy::Alien ? TEXT("shot_bolt") : TEXT("shot_round"), GetActorLocation(), 0.7f, bBlade ? 1.35f : 1);
}

void ATBSShot::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (!Game || !Game->IsPlaying())
	{
		// The rest of the frame in which the game is paused still runs.
		if (!Game || !Game->IsHeld()) Destroy();
		return;
	}
	const FVector Was = GetActorLocation();
	const FVector To = Was + Velocity * DeltaTime;
	Velocity.Z -= Drop * DeltaTime;
	Life -= DeltaTime;
	SetActorLocation(To);
	AddActorLocalRotation(FRotator(-Tumble * DeltaTime, 0, 0));

	ATBSPlayer* Player = Cast<ATBSPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	FCollisionQueryParams Query(TEXT("Thrown"), false, this);
	for (TActorIterator<ATBSEnemy> It(GetWorld()); It; ++It) Query.AddIgnoredActor(*It);
	FHitResult Wall;
	const bool bWall = GetWorld()->LineTraceSingleByChannel(Wall, Was, To, ECC_Visibility, Query);
	const FVector End = bWall ? Wall.ImpactPoint : To;
	bool bStruck = false;
	if (Player)
	{
		const FVector Middle = Player->GetActorLocation() - FVector(0, 0, Player->GetSimpleCollisionHalfHeight() - 92);
		const FBox Box = FBox::BuildAABB(Middle, FVector(42, 42, 87));
		bStruck = Box.IsInsideOrOn(Was) || FMath::LineBoxIntersection(Box, Was, End, End - Was);
	}
	if (bStruck) Player->Damage(Power, From.Get());
	else if (bWall)
	{
		if (const ATBSCity* City = ATBSCity::Get(this)) City->Effect(TEXT("impact"), End, Wall.ImpactNormal.Rotation(), 0.7f);
	}
	if (bStruck || bWall || Life <= 0) Destroy();
}
