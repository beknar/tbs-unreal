#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "TBSPlayer.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;
class UPointLightComponent;
class UTBSAnim;

UENUM()
enum class ETBSWeapon : uint8 { None, Rifle, Pistol };

/** Sprinting costs stamina; running out means waiting for a quarter of it to come back. */
struct FTBSStamina
{
	float Value = 100, Wait = 0;
	bool bExhausted = false;

	void Update(float DeltaTime, bool bSpending);
};

/** What the person at the controls asks for this frame, whichever device they use. */
struct FTBSIntent
{
	/** Right and forward, up to a length of 1. */
	FVector2D Move = FVector2D::ZeroVector;
	/** Degrees to turn right and up this frame. */
	FVector2D Look = FVector2D::ZeroVector;
	bool bSprint = false, bAim = false, bFire = false, bFirePressed = false, bReload = false, bJump = false, bOrbit = false;
};

/** The Soldier. Rules and numbers follow the browser game. */
UCLASS()
class ATBSPlayer : public ACharacter
{
	GENERATED_BODY()

public:
	ATBSPlayer();

	static constexpr float MaxHealth = 120;
	struct FGun
	{
		int32 Loaded, Capacity, Reserve;
		float Pause, Damage;
	};

	FTBSIntent Intent;
	FTBSStamina Stamina;
	float Health = MaxHealth;
	/** Seconds left of the red edges and of the white ring. */
	float Hurt = 0, Hit = 0;
	/** 0 at the hip and 1 with the sights up. */
	float Focus = 0;
	bool bEndlessStamina = false;
	/** For measuring only. */
	bool bCannotDie = false;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& View) override;
	virtual void Landed(const FHitResult& Ground) override;

	void ResetTo(const FTransform& Start);
	void Damage(float Amount);
	void Equip(ETBSWeapon Weapon);
	void ToggleHolster();
	void SwitchWeapon();
	ETBSWeapon Weapon() const { return Held; }
	const FGun& Gun(ETBSWeapon Which) const { return Which == ETBSWeapon::Pistol ? Pistol : Rifle; }
	bool IsReloading() const { return Reloading > 0; }
	bool IsAiming() const { return bAiming; }
	bool IsOrbiting() const { return Intent.bOrbit; }
	float ViewYaw() const;
	/** Where the soles of her feet are, in centimetres. */
	FVector GetFeet() const;

private:
	FGun& Gun() { return Held == ETBSWeapon::Pistol ? Pistol : Rifle; }
	void UseWeapon(float DeltaTime);
	void Shoot();
	void Animate(float DeltaTime);
	void Walk(float DeltaTime);
	UTBSAnim* Anim() const;
	FVector Muzzle() const;

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<USkeletalMeshComponent> RifleMesh;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<USkeletalMeshComponent> PistolMesh;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Tracer;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UPointLightComponent> Flash;

	FGun Rifle{ 28, 28, 140, 0.112f, 1 }, Pistol{ 12, 12, 60, 0.32f, 2 };
	ETBSWeapon Held = ETBSWeapon::Rifle, Last = ETBSWeapon::Rifle;
	FVector Eye = FVector::ZeroVector;
	FRotator EyeTurn = FRotator::ZeroRotator;
	float Cool = 0, Reloading = 0, AimTime = 0, Spin = 0, Tilt = 0, FlashTime = 0, Stride = 0, Lean = 0, UpperWeight = 1, Drop = -1, Down = 0;
	/** 1 under a ceiling, 0 under the sky. */
	float Indoors = 0;
	int32 Foot = 0, LastCry = INDEX_NONE;
	double CryUntil = 0;
	bool bAiming = false, bSprinting = false, bTrigger = false;
};
