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
#include "TBSGame.h"

const FTBSEnemyKind& ATBSEnemy::Describe(ETBSEnemy Kind)
{
	static const FTBSEnemyKind Kinds[] = {
		{ TEXT("thug"), 3, 1.55f, 1.84f, 0.92f, 0.36f, 2.1f, 14, 16, 10, 21, 3.3f, 0.75f, 6, 1.35f, FLinearColor(0.75f, 0.8f, 0.9f) },
		{ TEXT("alien"), 4, 2.5f, 2.18f, 1.08f, 0.38f, 2.45f, 14, 22, 11, 24, 3.2f, 0.8f, 0, 1.65f, FLinearColor(0.25f, 1, 0.6f) },
		{ TEXT("monster"), 8, 1.25f, 2.7f, 1.3f, 0.62f, 3, 26, 12, 16, 28, 4, 1, 0, 1.9f, FLinearColor(1, 0.32f, 0.06f) },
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
		GetMesh()->SetRelativeScale3D(FVector(Is.Height * 100 / Tall));
		GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -Is.Half * 100), FRotator(0, -90, 0));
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
	Move(TEXT("idle"), 1);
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
	if (!IsAlive()) return;
	Health = FMath::Max(0.f, Health - Amount);
	Stun = 0.32f;
	const ATBSCity* City = ATBSCity::Get(this);
	const FVector Here = GetActorLocation();
	const bool bBeast = Kind != ETBSEnemy::Thug;
	const float Pitch = Kind == ETBSEnemy::Alien ? 1.35f : 1;
	if (City)
	{
		City->Effect(Kind == ETBSEnemy::Alien ? TEXT("energy") : TEXT("impact"), Point, (-Along).Rotation(), 0.5f);
		City->PlayAt(TEXT("impact"), Here, 0.7f);
		if (bBeast) City->PlayAt(IsAlive() ? TEXT("growl") : TEXT("fall"), Here, 0.65f, Pitch);
	}
	if (IsAlive())
	{
		// The people flinch on top of whatever they are doing. The monster has a clip of its own.
		if (Kind == ETBSEnemy::Monster) Act(TEXT("hit"), 1.8f);
		else if (UTBSAnim* Playing = Anim(); Playing && City) Playing->Pose.Add(City->Clip(TEXT("flinch")), 1, 1.3f);
		return;
	}
	if (City) City->PlayAt(TEXT("body"), Here, 0.7f);
	if (UTBSAnim* Playing = Anim(); Playing && City)
	{
		Playing->Pose.Extra.Reset();
		Playing->Pose.Base.Play(City->Clip(*(FString(Describe(Kind).Name) + TEXT("_death"))), 0.1f, false, 1, true, false);
	}
	// The monster's own clip ends on the ground.
	if (Kind != ETBSEnemy::Monster && GetMesh()->GetPhysicsAsset()) Drop = 0.35f;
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
		if (Game && Game->IsPlaying() && Player) Think(DeltaTime, Player);
		else
		{
			Charge->SetVisibility(false);
			if (Acting <= 0) Move(TEXT("idle"), 1);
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
	Cooldown -= DeltaTime;
	PathAge += DeltaTime;
	bool bRunning = false;
	if (Stun > 0)
	{
		Stun -= DeltaTime;
		Winding = 0;
		Cooldown = FMath::Max(0.6f, Cooldown);
		WalkTo(GetActorLocation() - Toward * 100, 1);
	}
	else if (Winding > 0)
	{
		Winding -= DeltaTime;
		if (Winding <= 0)
		{
			Launch(Player);
			Cooldown = Is.Pause;
		}
	}
	else if (Range > 1.75f)
	{
		if (Range < Is.Reach && Range > 4 && Cooldown <= 0 && Sees(Feet + FVector(0, 0, 96)))
		{
			Winding = Is.WindUp;
			Act(TEXT("throw"), 1);
		}
		else
		{
			bRunning = !Stamina.bExhausted && Range > 7 && (Cooldown > 0 || Range > Is.Reach);
			const float Speed = Is.Speed * (bRunning ? 2.15f : 1);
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
				Player->Damage(Is.Melee);
			}
		}
	}
	Stamina.Update(DeltaTime, bRunning && GetVelocity().Size2D() > 10);
	Charge->SetVisibility(Winding > 0 && Kind != ETBSEnemy::Thug);
	if (Winding > 0)
	{
		Charge->SetWorldLocation(ShotOrigin() + Toward * (Kind == ETBSEnemy::Monster ? 95 : 62));
		Charge->SetWorldScale3D(FVector(2 * (0.07f + 0.16f * (1 - Winding / Is.WindUp))));
	}
}

void ATBSEnemy::WalkTo(const FVector& Goal, float Speed)
{
	GetCharacterMovement()->MaxWalkSpeed = Speed * 100;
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

void ATBSEnemy::Launch(ATBSPlayer* Player)
{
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
		const float Size = Type == ETBSEnemy::Monster ? 0.46f : 0.2f;
		SetActorScale3D(Type == ETBSEnemy::Monster ? FVector(Size) : FVector(Size * 4, Size, Size));
	}
	Tumble = bBlade ? 1100 : 0;
	SetActorRotation(Velocity.Rotation());
	City->PlayAt(bBlade ? TEXT("jump") : Type == ETBSEnemy::Monster ? TEXT("shot_fire") : TEXT("shot_bolt"), GetActorLocation(), 0.7f, bBlade ? 1.35f : 1);
}

void ATBSShot::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (!Game || !Game->IsPlaying())
	{
		Destroy();
		return;
	}
	const FVector From = GetActorLocation();
	const FVector To = From + Velocity * DeltaTime;
	Velocity.Z -= Drop * DeltaTime;
	Life -= DeltaTime;
	SetActorLocation(To);
	AddActorLocalRotation(FRotator(-Tumble * DeltaTime, 0, 0));

	ATBSPlayer* Player = Cast<ATBSPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	FCollisionQueryParams Query(TEXT("Thrown"), false, this);
	for (TActorIterator<ATBSEnemy> It(GetWorld()); It; ++It) Query.AddIgnoredActor(*It);
	FHitResult Wall;
	const bool bWall = GetWorld()->LineTraceSingleByChannel(Wall, From, To, ECC_Visibility, Query);
	const FVector End = bWall ? Wall.ImpactPoint : To;
	bool bStruck = false;
	if (Player)
	{
		const FVector Middle = Player->GetActorLocation() - FVector(0, 0, Player->GetSimpleCollisionHalfHeight() - 92);
		const FBox Box = FBox::BuildAABB(Middle, FVector(42, 42, 87));
		bStruck = Box.IsInsideOrOn(From) || FMath::LineBoxIntersection(Box, From, End, End - From);
	}
	if (bStruck) Player->Damage(Power);
	else if (bWall)
	{
		if (const ATBSCity* City = ATBSCity::Get(this)) City->Effect(TEXT("impact"), End, Wall.ImpactNormal.Rotation(), 0.7f);
	}
	if (bStruck || bWall || Life <= 0) Destroy();
}
