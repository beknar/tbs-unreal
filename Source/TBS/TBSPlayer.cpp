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
#include "TBSCrowd.h"
#include "TBSEnemy.h"
#include "TBSGame.h"
#include "TBSPowers.h"

namespace
{
	constexpr float HeroHalf = 89;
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
	SmgMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Smg"));
	SmgMesh->SetupAttachment(Body, TEXT("hand_r"));
	SmgMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Powers = CreateDefaultSubobject<UTBSPowers>(TEXT("Powers"));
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
	GetMesh()->SetAnimInstanceClass(UTBSAnim::StaticClass());
	Dress(RifleMesh, TEXT("rifle"));
	Dress(PistolMesh, TEXT("pistol"));
	if (const TObjectPtr<UStaticMesh>* Found = City->Meshes.Find(TEXT("smg"))) SmgMesh->SetStaticMesh(Found->Get());
	if (const TObjectPtr<UStaticMesh>* Found = City->Meshes.Find(TEXT("tracer"))) Tracer->SetStaticMesh(Found->Get());
	if (const TObjectPtr<UMaterialInterface>* Found = City->Materials.Find(TEXT("tracer"))) Tracer->SetMaterial(0, Found->Get());
	Become(ATBSGameMode::Wanted());
	Powers->Reset(Played);
	Cool = 0;
}

void ATBSPlayer::Become(ETBSClass Class)
{
	Played = Class;
	const FTBSClass& Is = UTBSPowers::Describe(Class);
	if (const ATBSCity* City = ATBSCity::Get(this))
	{
		const FName Id(Is.Id);
		if (const TObjectPtr<USkeletalMesh>* Found = City->Bodies.Find(Id); Found && GetMesh()->GetSkeletalMeshAsset() != Found->Get())
			GetMesh()->SetSkeletalMeshAsset(Found->Get());
		if (const TObjectPtr<UPhysicsAsset>* Found = City->Physics.Find(Id)) GetMesh()->SetPhysicsAsset(Found->Get());
		// Every body has hands of its own size, so each holds the guns a little differently.
		for (const TPair<FString, USceneComponent*>& Part : TArray<TPair<FString, USceneComponent*>>{ { TEXT("rifle"), RifleMesh }, { TEXT("pistol"), PistolMesh }, { TEXT("smg"), SmgMesh } })
		{
			const FTransform* Grip = City->Grips.Find(*(Id.ToString() + TEXT("_") + Part.Key));
			if (!Grip) Grip = City->Grips.Find(*Part.Key);
			if (Grip) Part.Value->SetRelativeTransform(*Grip);
		}
	}
	GetMesh()->SetRelativeScale3D(FVector(Is.Scale));
	Performing = 0;
	if (UTBSAnim* Playing = Anim()) Playing->Pose = FTBSPose();
	Equip(Primary());
}

ETBSWeapon ATBSPlayer::Primary() const
{
	return UTBSPowers::Describe(Played).Primary;
}

UAnimSequence* ATBSPlayer::Clip(const FString& Name) const
{
	const ATBSCity* City = ATBSCity::Get(this);
	if (!City) return nullptr;
	if (const TObjectPtr<UAnimSequence>* Own = City->Clips.Find(*(FString(UTBSPowers::Describe(Played).Id) + TEXT("_") + Name))) return Own->Get();
	return City->Clip(*Name);
}

void ATBSPlayer::Heal(float Amount)
{
	if (Health > 0) Health = FMath::Clamp(Health + Amount, 1.f, MaxHealth);
}

void ATBSPlayer::Pose(bool bStand)
{
	Posing = bStand ? 1 : 0;
	SetTickableWhenPaused(bStand);
	GetMesh()->SetTickableWhenPaused(bStand);
	ShowGun();
}

void ATBSPlayer::Empty()
{
	for (FGun* Each : { &Rifle, &Pistol, &Smg }) Each->Loaded = Each->Reserve = 0;
}

void ATBSPlayer::Perform(const FString& Name, bool bAll)
{
	UTBSAnim* Playing = Anim();
	UAnimSequence* Found = Clip(Name);
	if (!Playing || !Found) return;
	const float Long = Found->GetPlayLength(), Seconds = FMath::Min(Long, bAll ? 0.8f : 0.75f);
	bWhole = bAll;
	Performing = Seconds;
	Reloading = 0;
	(bWhole ? Playing->Pose.Base : Playing->Pose.Upper).Play(Found, 0.08f, false, Long / Seconds, true);
	ShowGun();
}

void ATBSPlayer::ShowGun()
{
	const bool bOut = Performing <= 0 && Posing <= 0;
	RifleMesh->SetVisibility(bOut && Held == ETBSWeapon::Rifle);
	PistolMesh->SetVisibility(bOut && Held == ETBSWeapon::Pistol);
	SmgMesh->SetVisibility(bOut && Held == ETBSWeapon::Smg);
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
	Smg = { 32, 32, 160, 0.078f, 1 };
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
		GetMesh()->SetRelativeTransform(FTransform(FRotator(0, -90, 0), FVector(0, 0, -HeroHalf), FVector(UTBSPowers::Describe(Played).Scale)));
	}
	Become(Played);
	Powers->Reset(Played);
	Cool = 0;
}

void ATBSPlayer::Equip(ETBSWeapon Weapon)
{
	if (Weapon != ETBSWeapon::None) Last = Weapon;
	Held = Weapon;
	Reloading = 0;
	Cool = EquipTime;
	ShowGun();
}

void ATBSPlayer::ToggleHolster()
{
	Equip(Held == ETBSWeapon::None ? Last : ETBSWeapon::None);
}

void ATBSPlayer::SwitchWeapon()
{
	if (Held == ETBSWeapon::None) Equip(Last);
	else Equip(Held == ETBSWeapon::Pistol ? Primary() : ETBSWeapon::Pistol);
}

void ATBSPlayer::Damage(float Amount, ATBSEnemy* From)
{
	ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (!Game || !Game->IsPlaying() || bCannotDie) return;
	Amount = Powers->Incoming(Amount, From, Health);
	// Undying Pact turns a last blow into health.
	if (Amount < 0) Heal(-Amount);
	if (Amount <= 0) return;
	Health = FMath::Max(0.f, Health - Amount);
	Hurt = 0.5f;
	const FString Voice = UTBSPowers::Describe(Played).Id;
	const ATBSCity* City = ATBSCity::Get(this);
	const double Now = GetWorld()->GetTimeSeconds();
	if (City && Health <= 0) City->Play(*(Voice + TEXT("-death")), 0.75f);
	else if (City && Now > CryUntil)
	{
		// Never the same cry twice in a row, and never two at once.
		LastCry = (LastCry + FMath::RandRange(1, 2)) % 3;
		City->Play(*FString::Printf(TEXT("%s-hurt%d"), *Voice, LastCry), 0.6f);
		CryUntil = Now + 0.6;
	}
	if (UTBSAnim* Playing = Anim(); Playing && City)
	{
		if (Health > 0) Playing->Pose.Add(Clip(TEXT("hit")), 0.8f, 1.4f);
		else
		{
			Playing->Pose.Base.Play(Clip(TEXT("death")), 0.12f, false, 1, true, false);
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
	if (Posing > 0)
	{
		Intent = FTBSIntent();
		Animate(DeltaTime);
	}
	else if (Health > 0)
	{
		if (!Game || !Game->IsPlaying()) Intent = FTBSIntent();
		Walk(DeltaTime);
		if (Game && Game->IsPlaying())
		{
			Powers->Advance(DeltaTime);
			UseWeapon(DeltaTime);
		}
		if (Performing > 0 && (Performing -= DeltaTime) <= 0) ShowGun();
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
	if (Held == ETBSWeapon::None || Performing > 0) return;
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
		const ETBSWeapon Other = Held == ETBSWeapon::Pistol ? Primary() : ETBSWeapon::Pistol;
		if (HasRounds(Other)) Equip(Other);
		// The Mage and the Martial Artist fight on with their powers. The Medic's harm nobody.
		else if (Primary() == ETBSWeapon::Pistol) Equip(ETBSWeapon::None);
		else if (ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>()) Game->RunOut();
	}
	else if (Now.Reserve && (!Now.Loaded || (Intent.bReload && Now.Loaded < Now.Capacity)))
	{
		Reloading = ReloadTime;
		if (City) City->Play(TEXT("reload"), 0.7f);
		if (UTBSAnim* Playing = Anim(); Playing && City)
		{
			UAnimSequence* Found = Clip(Held == ETBSWeapon::Pistol ? TEXT("pistol_reload") : TEXT("rifle_reload"));
			if (Found) Playing->Pose.Upper.Play(Found, 0.12f, false, Found->GetPlayLength() / ReloadTime, true);
		}
	}
	else if (!Intent.bOrbit && Now.Loaded && Cool <= 0 && (Held == ETBSWeapon::Pistol ? bPressed : Intent.bFire || bPressed)) Shoot();
}

FVector ATBSPlayer::Muzzle() const
{
	if (const UStaticMesh* Shape = Held == ETBSWeapon::Smg ? SmgMesh->GetStaticMesh() : nullptr)
	{
		// This one is modelled round its middle and lies along its own Y.
		const FTransform& Place = SmgMesh->GetComponentTransform();
		const FVector Ends[2] = { Place.TransformPosition(FVector(0, Shape->GetBounds().BoxExtent.Y, 3)), Place.TransformPosition(FVector(0, -Shape->GetBounds().BoxExtent.Y, 3)) };
		return ((Ends[0] - Ends[1]) | EyeTurn.Vector()) > 0 ? Ends[0] : Ends[1];
	}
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
	const float Pitch = Held == ETBSWeapon::Smg ? 1.22f : 1;
	if (City) City->Play(bPistol ? TEXT("shot_pistol") : TEXT("shot_rifle"), Held == ETBSWeapon::Smg ? 0.6f : 0.75f, Pitch * FMath::FRandRange(0.96f, 1.04f));
	if (UTBSCrowd* Crowd = UTBSCrowd::Get(this)) Crowd->Alarm(GetActorLocation());
	if (UTBSAnim* Playing = Anim(); Playing && City)
		Playing->Pose.Add(Clip(bPistol ? TEXT("pistol_fire") : TEXT("rifle_fire")), bPistol ? 1.f : 0.55f, bPistol ? 1.6f : 2.6f);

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
	// Held still in the middle of a stride or a jump, she stands for the class page all the same.
	const bool bGround = Posing > 0 || GetCharacterMovement()->IsMovingOnGround();
	const FVector Local = Posing > 0 ? FVector::ZeroVector : GetActorRotation().UnrotateVector(GetVelocity());
	const float Speed = Local.Size2D();
	// The class page shows faces, so there she stands with the gun put away.
	const bool bAway = Held == ETBSWeapon::None || Posing > 0;
	const FString Set = bAway ? TEXT("unarmed") : Held == ETBSWeapon::Pistol ? TEXT("pistol") : TEXT("rifle");
	const bool bActing = Performing > 0 && Posing <= 0, bBusy = bActing && bWhole;

	float LeanGoal = 0;
	if (bBusy) LeanGoal = 0;
	else if (!bGround) Pose.Base.Play(Clip(Set + TEXT("_fall")), 0.15f);
	else if (Speed < 12) Pose.Base.Play(Clip(Set + TEXT("_idle")), 0.2f);
	else
	{
		// One clip per quarter turn, with the hips turned the rest of the way.
		const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
		const int32 Way = FMath::Abs(Angle) <= 62 ? 0 : FMath::Abs(Angle) >= 118 ? 2 : Angle > 0 ? 1 : 3;
		LeanGoal = FRotator::NormalizeAxis(Angle - 90 * Way);
		const bool bJog = Speed > 420;
		const FString Name = Set + (bJog ? TEXT("_jog_") : TEXT("_walk_")) + Ways[Way];
		Pose.Base.Play(Clip(Name), 0.18f, true, FMath::Clamp(Speed / (bJog ? 590.f : 291.f), 0.6f, 1.5f));
	}
	Lean = FMath::FInterpTo(Lean, LeanGoal, DeltaTime, 12);
	GetMesh()->SetRelativeRotation(FRotator(0, -90 + Lean, 0));

	const bool bArmed = !bAway;
	if (bArmed && Reloading <= 0 && !bActing) Pose.Upper.Play(Clip(Set + TEXT("_aim")), 0.15f);
	// Sprinting swings the arms; anything else keeps the gun up.
	const float UpperGoal = bBusy ? 0 : bActing || (bArmed && (Reloading > 0 || !bSprinting || Cool > 0)) ? 1 : 0;
	UpperWeight = FMath::FInterpConstantTo(UpperWeight, UpperGoal, DeltaTime, bActing ? 12 : 6);
	Pose.UpperWeight = UpperWeight;
	Pose.Reach = !bActing && bArmed && (Held == ETBSWeapon::Rifle || Held == ETBSWeapon::Smg) ? 1 - UpperWeight : 0;
	const float Pitch = GetController() ? FRotator::NormalizeAxis(GetControlRotation().Pitch) : 0;
	Pose.Pitch = bBusy ? 0 : Pitch * (bArmed ? UpperWeight : 0.4f);
	Pose.Yaw = bBusy ? 0 : -Lean * (bArmed ? UpperWeight : 0.5f);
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

	if (Posing > 0 && Down <= 0)
	{
		// The class page looks at her from the front, a little from the side, with room below for the cards.
		const FVector Front = Feet + FRotator(0, Aim.Yaw, 0).RotateVector(FVector(300, 90, 135));
		const FVector Middle = Feet + FVector(0, 0, 62);
		Goal = Front;
		Look = (Middle - Front).Rotation();
	}

	FCollisionQueryParams Query(TEXT("Camera"), false, this);
	FHitResult Wall;
	const bool bClipped = GetWorld()->SweepSingleByChannel(Wall, Pivot, Goal, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(14), Query);
	if (bClipped) Goal = Wall.Location;
	const bool bTooClose = bClipped && FVector::DistSquared(Goal, Pivot) < 85 * 85;
	if (GetMesh()->bOwnerNoSee != bTooClose)
	{
		for (UPrimitiveComponent* Part : TArray<UPrimitiveComponent*>{ GetMesh(), RifleMesh, PistolMesh, SmgMesh }) Part->SetOwnerNoSee(bTooClose);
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
