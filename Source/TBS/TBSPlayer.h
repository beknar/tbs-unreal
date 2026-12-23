#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "TBSPlayer.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;
class UPointLightComponent;
class UTBSAnim;
class UTBSPowers;
class ATBSEnemy;

UENUM()
enum class ETBSWeapon : uint8 { None, Rifle, Pistol, Smg };

UENUM()
enum class ETBSClass : uint8 { Soldier, Mage, Martial, Medic };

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

/** The woman being played, as whichever class was chosen. Rules and numbers follow the browser game. */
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
	/** Change into a class: its body, its clips and its guns. Health, rounds and powers wait for ResetTo. */
	void Become(ETBSClass Class);
	ETBSClass Class() const { return Played; }
	void Damage(float Amount, ATBSEnemy* From = nullptr);
	/** Give health back, or take some for a power that costs it. Never lethal. */
	void Heal(float Amount);
	/** Stand for the class page, which goes on while the game is held still. */
	void Pose(bool bStand);
	/** Use up every round. For the playtest. */
	void Empty();
	/** Play a power's clip and put the gun away until it ends. Whole moves the legs as well. */
	void Perform(const FString& Clip, bool bWhole);
	bool IsPerforming() const { return Performing > 0; }
	/** The rifle, or what the class has in its place. */
	ETBSWeapon Primary() const;
	void Equip(ETBSWeapon Weapon);
	void ToggleHolster();
	void SwitchWeapon();
	ETBSWeapon Weapon() const { return Held; }
	const FGun& Gun(ETBSWeapon Which) const { return Which == ETBSWeapon::Pistol ? Pistol : Which == ETBSWeapon::Smg ? Smg : Rifle; }
	bool IsReloading() const { return Reloading > 0; }
	bool IsAiming() const { return bAiming; }
	bool IsOrbiting() const { return Intent.bOrbit; }
	float ViewYaw() const;
	/** Where she aims, without the camera's own movement. */
	FRotator ViewTurn() const { return EyeTurn; }
	/** Where the soles of her feet are, in centimetres. */
	FVector GetFeet() const;

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UTBSPowers> Powers;

private:
	FGun& Gun() { return const_cast<FGun&>(Gun(Held)); }
	bool HasRounds(ETBSWeapon Which) const { return Which != ETBSWeapon::None && Gun(Which).Loaded + Gun(Which).Reserve > 0; }
	void ShowGun();
	/** A clip of this class, or the shared one where it has none of its own. */
	class UAnimSequence* Clip(const FString& Name) const;
	void UseWeapon(float DeltaTime);
	void Shoot();
	void Animate(float DeltaTime);
	void Walk(float DeltaTime);
	UTBSAnim* Anim() const;
	FVector Muzzle() const;

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<USkeletalMeshComponent> RifleMesh;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<USkeletalMeshComponent> PistolMesh;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> SmgMesh;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Tracer;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UPointLightComponent> Flash;

	FGun Rifle{ 28, 28, 140, 0.112f, 1 }, Pistol{ 12, 12, 60, 0.32f, 2 }, Smg{ 32, 32, 160, 0.078f, 1 };
	ETBSClass Played = ETBSClass::Soldier;
	ETBSWeapon Held = ETBSWeapon::Rifle, Last = ETBSWeapon::Rifle;
	FVector Eye = FVector::ZeroVector;
	FRotator EyeTurn = FRotator::ZeroRotator;
	float Cool = 0, Reloading = 0, AimTime = 0, Spin = 0, Tilt = 0, FlashTime = 0, Stride = 0, Lean = 0, UpperWeight = 1, Drop = -1, Down = 0;
	/** 1 under a ceiling, 0 under the sky. */
	float Indoors = 0;
	/** Seconds left of a power's clip, and 1 while the class page looks at her from the front. */
	float Performing = 0, Posing = 0;
	bool bWhole = false;
	int32 Foot = 0, LastCry = INDEX_NONE;
	double CryUntil = 0;
	bool bAiming = false, bSprinting = false, bTrigger = false;
};
