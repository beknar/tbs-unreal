#include "TBSPlayer.h"

#include "Camera/CameraTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "TBSAnim.h"
#include "TBSCity.h"
#include "TBSEnemy.h"
#include "TBSGame.h"

namespace
{
	constexpr float HeroHalf = 89, HeroScale = 1.079f;       // the model is 1.65 m tall and she is 1.78 m
	constexpr float ReloadTime = 1.25f, EquipTime = 0.22f, AimSeconds = 0.26f;

	const TCHAR* Ways[] = { TEXT("Fwd"), TEXT("Right"), TEXT("Bwd"), TEXT("Left") };
}

void FTBSStamina::Update(float DeltaTime, bool bSpending)
{
	if (bSpending)
	{
		Value = FMath::Max(0.f, Value - 20 * DeltaTime);
		Wait = 0.8f;
		if (Value <= 0) bExhausted = true;
		return;
	}
	Wait -= DeltaTime;
	if (Wait <= 0) Value = FMath::Min(100.f, Value + 16 * DeltaTime);
	if (Value >= 25) bExhausted = false;
}

ATBSPlayer::ATBSPlayer()
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = false;
	GetCapsuleComponent()->InitCapsuleSize(34, HeroHalf);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);

	USkeletalMeshComponent* Body = GetMesh();
	Body->SetRelativeLocationAndRotation(FVector(0, 0, -HeroHalf), FRotator(0, -90, 0));
	Body->SetRelativeScale3D(FVector(HeroScale));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Body->bCastHiddenShadow = true;

	RifleMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Rifle"));
	PistolMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Pistol"));
	for (USkeletalMeshComponent* Gun : { RifleMesh.Get(), PistolMesh.Get() })
	{
		Gun->SetupAttachment(Body, TEXT("hand_r"));
		Gun->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	Tracer = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Tracer"));
	Tracer->SetupAttachment(RootComponent);
	Tracer->SetUsingAbsoluteLocation(true);
	Tracer->SetUsingAbsoluteRotation(true);
	Tracer->SetUsingAbsoluteScale(true);
	Tracer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Tracer->SetCastShadow(false);
	Tracer->SetVisibility(false);
	Flash = CreateDefaultSubobject<UPointLightComponent>(TEXT("Flash"));
	Flash->SetupAttachment(RootComponent);
	Flash->SetIntensityUnits(ELightUnits::Candelas);
	Flash->SetIntensity(0);
	Flash->SetAttenuationRadius(900);
	Flash->SetLightColor(FLinearColor(1, 0.72f, 0.42f));

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->GravityScale = 1700.f / 980;
	Move->JumpZVelocity = 660;
	Move->MaxAcceleration = 9000;
	Move->BrakingDecelerationWalking = 9000;
	Move->GroundFriction = 12;
	Move->AirControl = 1;
	Move->MaxStepHeight = 42;
	Move->SetWalkableFloorAngle(48);
	Move->bCanWalkOffLedges = true;
}

void ATBSPlayer::BeginPlay()
{
	Super::BeginPlay();
	const ATBSCity* City = ATBSCity::Get(this);
	if (!City) return;
	const auto Dress = [City](USkeletalMeshComponent* Part, FName Name)
	{
		if (const TObjectPtr<USkeletalMesh>* Found = City->Bodies.Find(Name)) Part->SetSkeletalMeshAsset(Found->Get());
		if (const FTransform* Grip = City->Grips.Find(Name)) Part->SetRelativeTransform(*Grip);
	};
	if (const TObjectPtr<USkeletalMesh>* Found = City->Bodies.Find(TEXT("hero"))) GetMesh()->SetSkeletalMeshAsset(Found->Get());
	if (const TObjectPtr<UPhysicsAsset>* Found = City->Physics.Find(TEXT("hero"))) GetMesh()->SetPhysicsAsset(Found->Get());
	GetMesh()->SetAnimInstanceClass(UTBSAnim::StaticClass());
	Dress(RifleMesh, TEXT("rifle"));
	Dress(PistolMesh, TEXT("pistol"));
	if (const TObjectPtr<UStaticMesh>* Found = City->Meshes.Find(TEXT("tracer"))) Tracer->SetStaticMesh(Found->Get());
	if (const TObjectPtr<UMaterialInterface>* Found = City->Materials.Find(TEXT("tracer"))) Tracer->SetMaterial(0, Found->Get());
	Equip(ETBSWeapon::Rifle);
	Cool = 0;
}

UTBSAnim* ATBSPlayer::Anim() const
{
	return Cast<UTBSAnim>(GetMesh()->GetAnimInstance());
}

void ATBSPlayer::ResetTo(const FTransform& Start)
{
	Health = MaxHealth;
	Rifle = { 28, 28, 140, 0.112f, 1 };
	Pistol = { 12, 12, 60, 0.32f, 2 };
	Stamina = FTBSStamina();
	Intent = FTBSIntent();
	Hurt = Hit = Focus = Cool = Reloading = AimTime = Spin = Tilt = Lean = 0;
	bAiming = bSprinting = bTrigger = false;
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	SetActorLocationAndRotation(Start.GetLocation(), FRotator(0, Start.Rotator().Yaw, 0), false, nullptr, ETeleportType::ResetPhysics);
	if (GetController()) GetController()->SetControlRotation(FRotator(0, Start.Rotator().Yaw, 0));
	Drop = -1;
	Down = 0;
	if (GetMesh()->IsSimulatingPhysics())
	{
		// Stand up again: physics took the body off its capsule.
		GetMesh()->SetSimulatePhysics(false);
		GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GetMesh()->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::KeepWorldTransform);
		GetMesh()->SetRelativeTransform(FTransform(FRotator(0, -90, 0), FVector(0, 0, -HeroHalf), FVector(HeroScale)));
	}
	if (UTBSAnim* Playing = Anim()) Playing->Pose = FTBSPose();
	Equip(ETBSWeapon::Rifle);
	Cool = 0;
}

void ATBSPlayer::Equip(ETBSWeapon Weapon)
{
	if (Weapon != ETBSWeapon::None) Last = Weapon;
	Held = Weapon;
	Reloading = 0;
	Cool = EquipTime;
	RifleMesh->SetVisibility(Held == ETBSWeapon::Rifle);
	PistolMesh->SetVisibility(Held == ETBSWeapon::Pistol);
}

void ATBSPlayer::ToggleHolster()
{
	Equip(Held == ETBSWeapon::None ? Last : ETBSWeapon::None);
}

void ATBSPlayer::SwitchWeapon()
{
	Equip(Last == ETBSWeapon::Pistol ? ETBSWeapon::Rifle : ETBSWeapon::Pistol);
}

void ATBSPlayer::Damage(float Amount)
{
	ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (!Game || !Game->IsPlaying() || bCannotDie) return;
	Health = FMath::Max(0.f, Health - Amount);
	Hurt = 0.5f;
	const ATBSCity* City = ATBSCity::Get(this);
	const double Now = GetWorld()->GetTimeSeconds();
	if (City && Health <= 0) City->Play(TEXT("soldier-death"), 0.75f);
	else if (City && Now > CryUntil)
	{
		// Never the same cry twice in a row, and never two at once.
		LastCry = (LastCry + FMath::RandRange(1, 2)) % 3;
		City->Play(*FString::Printf(TEXT("soldier-hurt%d"), LastCry), 0.6f);
		CryUntil = Now + 0.6;
	}
	if (UTBSAnim* Playing = Anim(); Playing && City)
	{
		if (Health > 0) Playing->Pose.Add(City->Clip(TEXT("hit")), 0.8f, 1.4f);
		else
		{
			Playing->Pose.Base.Play(City->Clip(TEXT("death")), 0.12f, false, 1, true, false);
			Playing->Pose.UpperWeight = Playing->Pose.Reach = Playing->Pose.Pitch = Playing->Pose.Yaw = 0;
			Playing->Pose.Extra.Reset();
		}
	}
	if (Health <= 0)
	{
		Drop = GetMesh()->GetPhysicsAsset() ? 0.35f : -1;
		Game->Lose();
	}
}

void ATBSPlayer::Landed(const FHitResult& Ground)
{
	Super::Landed(Ground);
	if (const ATBSCity* City = ATBSCity::Get(this)) City->Play(TEXT("body"), 0.35f);
	Stride = 0;
}

float ATBSPlayer::ViewYaw() const
{
	return (GetController() ? GetControlRotation().Yaw : GetActorRotation().Yaw) + (Intent.bOrbit ? Spin : 0);
}

void ATBSPlayer::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	Hurt = FMath::Max(0.f, Hurt - DeltaTime);
	Hit = FMath::Max(0.f, Hit - DeltaTime);
	FlashTime -= DeltaTime;
	if (FlashTime <= 0)
	{
		Tracer->SetVisibility(false);
		Flash->SetIntensity(0);
	}
	const ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (Health > 0)
	{
		if (!Game || !Game->IsPlaying()) Intent = FTBSIntent();
		Walk(DeltaTime);
		if (Game && Game->IsPlaying()) UseWeapon(DeltaTime);
		Animate(DeltaTime);
	}
	else
	{
		Down = FMath::Min(1.f, Down + DeltaTime / 1.4f);
		if (Drop > 0 && (Drop -= DeltaTime) <= 0) TBSCollapse(GetMesh(), GetActorForwardVector() * -90);
		if (UTBSAnim* Playing = Anim()) Playing->Pose.Tick(DeltaTime);
	}
}

void ATBSPlayer::Walk(float DeltaTime)
{
	AController* Mind = GetController();
	if (!Mind) return;
	bAiming = Held != ETBSWeapon::None && !Intent.bOrbit && Reloading <= 0 && Intent.bAim;
	AimTime = Intent.bOrbit ? 0 : FMath::Clamp(AimTime + (bAiming ? DeltaTime : -DeltaTime) / AimSeconds, 0.f, 1.f);
	Focus = FMath::SmoothStep(0.f, 1.f, AimTime);
	if (Intent.bOrbit)
	{
		Spin += Intent.Look.X * 1.25f;
		Tilt = FMath::Clamp(Tilt + Intent.Look.Y * 1.2f, -74.f, 13.f);
	}
	else
	{
		Spin = Tilt = 0;
		FRotator Turn = Mind->GetControlRotation();
		Turn.Yaw += Intent.Look.X;
		Turn.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Turn.Pitch) + Intent.Look.Y, -40.1f, 37.2f);
		Mind->SetControlRotation(Turn);
	}
	const FRotator Facing(0, Mind->GetControlRotation().Yaw, 0);
	SetActorRotation(Facing);

	const FVector2D Wish = Intent.Move.GetClampedToMaxSize(1);
	bSprinting = !Stamina.bExhausted && Wish.SizeSquared() > 0.01 && !bAiming && Intent.bSprint;
	GetCharacterMovement()->MaxWalkSpeed = bAiming ? 200 : bSprinting ? 800 : 360;
	if (Wish.SizeSquared() > 0.0001) AddMovementInput(Facing.RotateVector(FVector(Wish.Y, Wish.X, 0)), 1);
	const float Speed = GetVelocity().Size2D();
	if (!bEndlessStamina) Stamina.Update(DeltaTime, bSprinting && Speed > 10);
	else Stamina = FTBSStamina();

	const ATBSCity* City = ATBSCity::Get(this);
	if (Intent.bJump && GetCharacterMovement()->IsMovingOnGround())
	{
		Jump();
		if (City) City->Play(TEXT("jump"), 0.33f);
	}
	else StopJumping();
	if (GetCharacterMovement()->IsMovingOnGround()) Stride += Speed * DeltaTime;
	if (Stride > (bSprinting ? 185 : 140))
	{
		Stride = 0;
		Foot = 1 - Foot;
		if (City) City->Play(*FString::Printf(TEXT("%s%d"), bSprinting ? TEXT("run") : TEXT("walk"), Foot), 0.55f, FMath::FRandRange(0.95f, 1.05f));
	}
}

void ATBSPlayer::UseWeapon(float DeltaTime)
{
	Cool -= DeltaTime;
	const bool bPressed = Intent.bFirePressed || (Intent.bFire && !bTrigger);
	bTrigger = Intent.bFire;
	if (Held == ETBSWeapon::None) return;
	const ATBSCity* City = ATBSCity::Get(this);
	FGun& Now = Gun();
	if (Reloading > 0)
	{
		Reloading -= DeltaTime;
		if (Reloading > 0) return;
		const int32 Count = FMath::Min(Now.Capacity - Now.Loaded, Now.Reserve);
		Now.Loaded += Count;
		Now.Reserve -= Count;
	}
	else if (!Now.Loaded && !Now.Reserve)
	{
		const ETBSWeapon Other = Held == ETBSWeapon::Pistol ? ETBSWeapon::Rifle : ETBSWeapon::Pistol;
		if (Gun(Other).Loaded + Gun(Other).Reserve > 0) Equip(Other);
		else if (ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>()) Game->RunOut();
	}
	else if (Now.Reserve && (!Now.Loaded || (Intent.bReload && Now.Loaded < Now.Capacity)))
	{
		Reloading = ReloadTime;
		if (City) City->Play(TEXT("reload"), 0.7f);
		if (UTBSAnim* Playing = Anim(); Playing && City)
		{
			UAnimSequence* Clip = City->Clip(Held == ETBSWeapon::Pistol ? TEXT("pistol_reload") : TEXT("rifle_reload"));
			if (Clip) Playing->Pose.Upper.Play(Clip, 0.12f, false, Clip->GetPlayLength() / ReloadTime, true);
		}
	}
	else if (!Intent.bOrbit && Now.Loaded && Cool <= 0 && (Held == ETBSWeapon::Pistol ? bPressed : Intent.bFire || bPressed)) Shoot();
}

FVector ATBSPlayer::Muzzle() const
{
	const USkeletalMeshComponent* Now = Held == ETBSWeapon::Pistol ? PistolMesh : RifleMesh;
	const USkeletalMesh* Shape = Now->GetSkeletalMeshAsset();
	if (!Shape) return GetActorLocation() + FVector(0, 0, 50) + GetActorForwardVector() * 60;
	// Both guns point along their own +Y, with the grip near the origin.
	const FBoxSphereBounds Bounds = Shape->GetImportedBounds();
	const FVector Tip(Bounds.Origin.X, Bounds.Origin.Y + Bounds.BoxExtent.Y, Held == ETBSWeapon::Pistol ? 5.5f : 7.5f);
	return Now->GetComponentTransform().TransformPosition(Tip);
}

void ATBSPlayer::Shoot()
{
	const ATBSCity* City = ATBSCity::Get(this);
	FGun& Now = Gun();
	Cool = Now.Pause;
	if (!bCannotDie) --Now.Loaded;
	const bool bPistol = Held == ETBSWeapon::Pistol;
	if (City) City->Play(bPistol ? TEXT("shot_pistol") : TEXT("shot_rifle"), 0.75f, FMath::FRandRange(0.96f, 1.04f));
	if (UTBSAnim* Playing = Anim(); Playing && City)
		Playing->Pose.Add(City->Clip(bPistol ? TEXT("pistol_fire") : TEXT("rifle_fire")), bPistol ? 1.f : 0.55f, bPistol ? 1.6f : 2.6f);

	// Aim from the eye, past anything level with or behind her.
	const FVector Forward = EyeTurn.Vector();
	const FVector Chest = GetActorLocation() + FVector(0, 0, 45);
	const FVector From = Eye + Forward * FMath::Max(0., (Chest - Eye) | Forward);
	const FVector Far = From + Forward * 40000;
	FCollisionQueryParams Query(TEXT("Shot"), false, this);
	Query.bReturnPhysicalMaterial = false;
	FHitResult Seen;
	const bool bSeen = GetWorld()->LineTraceSingleByChannel(Seen, From, Far, ECC_Visibility, Query);
	const FVector Goal = bSeen ? Seen.ImpactPoint : Far;
	// Then check that the gun itself has a clear line, so shots cannot leave round a corner.
	FHitResult Struck;
	const FVector Reach = Goal + (Goal - Chest).GetSafeNormal() * 4;
	const bool bStruck = GetWorld()->LineTraceSingleByChannel(Struck, Chest, Reach, ECC_Visibility, Query);
	const FHitResult& End = bStruck ? Struck : Seen;
	const FVector Stop = bStruck ? Struck.ImpactPoint : Goal;

	const FVector Tip = Muzzle();
	const FRotator Along = (Stop - Tip).Rotation();
	if (City) City->Effect(TEXT("muzzle"), Tip, Along, 0.35f);
	Flash->SetWorldLocation(Tip + Along.Vector() * 12);
	Flash->SetIntensity(140);
	FlashTime = 0.045f;
	const float Length = FMath::Min(2600., (Stop - Tip).Size());
	if (Length > 150)
	{
		// The tracer mesh is a cylinder one metre tall.
		Tracer->SetWorldLocationAndRotation(Tip + Along.Vector() * Length * 0.5f, FRotationMatrix::MakeFromZ(Along.Vector()).ToQuat());
		Tracer->SetWorldScale3D(FVector(0.012f, 0.012f, Length / 100));
		Tracer->SetVisibility(true);
	}
	if (!bStruck && !bSeen) return;
	if (ATBSEnemy* Enemy = Cast<ATBSEnemy>(End.GetActor()))
	{
		Hit = 0.12f;
		Enemy->TakeHit(Now.Damage, Stop, Along.Vector());
	}
	else if (City) City->Effect(TEXT("impact"), Stop, End.ImpactNormal.Rotation(), 0.6f);
}

void ATBSPlayer::Animate(float DeltaTime)
{
	UTBSAnim* Playing = Anim();
	const ATBSCity* City = ATBSCity::Get(this);
	if (!Playing || !City) return;
	FTBSPose& Pose = Playing->Pose;
	const bool bGround = GetCharacterMovement()->IsMovingOnGround();
	const FVector Local = GetActorRotation().UnrotateVector(GetVelocity());
	const float Speed = Local.Size2D();
	const FString Set = Held == ETBSWeapon::Pistol ? TEXT("pistol") : Held == ETBSWeapon::Rifle ? TEXT("rifle") : TEXT("unarmed");

	float LeanGoal = 0;
	if (!bGround) Pose.Base.Play(City->Clip(*(Set + TEXT("_fall"))), 0.15f);
	else if (Speed < 12) Pose.Base.Play(City->Clip(*(Set + TEXT("_idle"))), 0.2f);
	else
	{
		// One clip per quarter turn, with the hips turned the rest of the way.
		const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
		const int32 Way = FMath::Abs(Angle) <= 62 ? 0 : FMath::Abs(Angle) >= 118 ? 2 : Angle > 0 ? 1 : 3;
		LeanGoal = FRotator::NormalizeAxis(Angle - 90 * Way);
		const bool bJog = Speed > 420;
		const FString Name = Set + (bJog ? TEXT("_jog_") : TEXT("_walk_")) + Ways[Way];
		Pose.Base.Play(City->Clip(*Name), 0.18f, true, FMath::Clamp(Speed / (bJog ? 590.f : 291.f), 0.6f, 1.5f));
	}
	Lean = FMath::FInterpTo(Lean, LeanGoal, DeltaTime, 12);
	GetMesh()->SetRelativeRotation(FRotator(0, -90 + Lean, 0));

	const bool bArmed = Held != ETBSWeapon::None;
	if (bArmed && Reloading <= 0) Pose.Upper.Play(City->Clip(*(Set + TEXT("_aim"))), 0.15f);
	// Sprinting swings the arms; anything else keeps the gun up.
	const float UpperGoal = bArmed && (Reloading > 0 || !bSprinting || Cool > 0) ? 1 : 0;
	UpperWeight = FMath::FInterpConstantTo(UpperWeight, UpperGoal, DeltaTime, 6);
	Pose.UpperWeight = UpperWeight;
	Pose.Reach = Held == ETBSWeapon::Rifle ? 1 - UpperWeight : 0;
	const float Pitch = GetController() ? FRotator::NormalizeAxis(GetControlRotation().Pitch) : 0;
	Pose.Pitch = Pitch * (bArmed ? UpperWeight : 0.4f);
	Pose.Yaw = -Lean * (bArmed ? UpperWeight : 0.5f);
	Pose.Tick(DeltaTime);
}

void ATBSPlayer::CalcCamera(float DeltaTime, FMinimalViewInfo& View)
{
	const FRotator Aim = GetControlRotation();
	const bool bOrbit = Intent.bOrbit;
	const FRotator Turn = bOrbit ? FRotator(Tilt, Aim.Yaw + Spin, 0) : FRotator(FRotator::NormalizeAxis(Aim.Pitch), Aim.Yaw, 0);
	const FVector Feet = GetActorLocation() - FVector(0, 0, HeroHalf);
	const FVector Pivot = Feet + FVector(0, 0, bOrbit ? 94 : 149);
	const float Side = bOrbit ? 0 : FMath::Lerp(73.f, 50.f, Focus);
	const float Back = bOrbit ? 320 : FMath::Lerp(178.f, 105.f, Focus);
	FVector Goal = Pivot + Turn.RotateVector(FVector(-Back, Side, 0));
	Goal.Z = FMath::Max(Goal.Z, Feet.Z + 22);
	FRotator Look = Turn;
	if (Down > 0)
	{
		// When she falls the view rises and looks down at her.
		const float Eased = FMath::SmoothStep(0.f, 1.f, Down);
		const FVector Fallen = GetMesh()->GetBoneLocation(TEXT("pelvis"));
		const FVector Above = Fallen + FRotator(0, Aim.Yaw, 0).RotateVector(FVector(-290, 60, 230));
		Goal = FMath::Lerp(Goal, Above, Eased);
		// Keep her left of the panel.
		const FVector Beside = Fallen + FRotator(0, Aim.Yaw, 0).RotateVector(FVector(0, 210, 20));
		Look = FMath::Lerp(Turn, (Beside - Above).Rotation(), Eased);
	}

	FCollisionQueryParams Query(TEXT("Camera"), false, this);
	FHitResult Wall;
	const bool bClipped = GetWorld()->SweepSingleByChannel(Wall, Pivot, Goal, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(14), Query);
	if (bClipped) Goal = Wall.Location;
	const bool bTooClose = bClipped && FVector::DistSquared(Goal, Pivot) < 85 * 85;
	if (GetMesh()->bOwnerNoSee != bTooClose)
	{
		for (USkeletalMeshComponent* Part : { GetMesh(), RifleMesh.Get(), PistolMesh.Get() }) Part->SetOwnerNoSee(bTooClose);
	}
	Eye = Goal;
	EyeTurn = Turn;
	View.Location = Goal;
	View.Rotation = Look;
	View.FOV = FMath::Lerp(80.6f, Held == ETBSWeapon::Pistol ? 64.4f : 54.f, Focus);
	View.bConstrainAspectRatio = false;

	// The eye may open up far less indoors, so that the street outside a window stays readable from a lit room.
	FHitResult Ceiling;
	const bool bUnder = GetWorld()->LineTraceSingleByChannel(Ceiling, Pivot, Pivot + FVector(0, 0, 900), ECC_Visibility, Query);
	Indoors = FMath::FInterpConstantTo(Indoors, bUnder ? 1 : 0, DeltaTime, 1.6f);
	View.PostProcessSettings.bOverride_AutoExposureMinBrightness = true;
	View.PostProcessSettings.AutoExposureMinBrightness = FMath::Lerp(1.f, 10.2f, Indoors);
	View.PostProcessBlendWeight = 1;
}

FVector ATBSPlayer::GetFeet() const
{
	return GetActorLocation() - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}
