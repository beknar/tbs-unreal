#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "TBSPlayer.h"
#include "TBSEnemy.generated.h"

class ATBSPlayer;
class UStaticMeshComponent;
class UTBSAnim;

UENUM()
enum class ETBSEnemy : uint8 { Thug, Alien, Monster };

/** The numbers that make each enemy different, in metres and seconds as in the browser game. */
struct FTBSEnemyKind
{
	const TCHAR* Name;
	float Health, Speed, Height, Half, Radius, BarHeight, Melee;
	/** The ranged attack. */
	float ShotSpeed, ShotDamage, Reach, Pause, WindUp, Drop, Origin;
	FLinearColor Glow;
};

UCLASS()
class ATBSEnemy : public ACharacter
{
	GENERATED_BODY()

public:
	ATBSEnemy();

	static const FTBSEnemyKind& Describe(ETBSEnemy Kind);

	void Become(ETBSEnemy InKind, int32 Index);
	void TakeHit(float Amount, const FVector& Point, const FVector& Along);
	virtual void Tick(float DeltaTime) override;

	ETBSEnemy Kind = ETBSEnemy::Thug;
	FTBSStamina Stamina;
	float Health = 1;
	bool IsAlive() const { return Health > 0; }
	FVector BarPlace() const;
	/** For the playtest: whether the last search found a way to the player. */
	bool bHasPath = false;

private:
	void Think(float DeltaTime, ATBSPlayer* Player);
	void WalkTo(const FVector& Goal, float Speed);
	void Launch(ATBSPlayer* Player);
	bool Sees(const FVector& Target) const;
	FVector ShotOrigin() const;
	void Move(const TCHAR* Clip, float Rate, float Fade = 0.2f);
	void Act(const TCHAR* Clip, float Rate);
	UTBSAnim* Anim() const;

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Charge;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Tool;

	TArray<FVector> Path;
	int32 Step = 0;
	float Cooldown = 0, Winding = 0, Stun = 0, Delay = 0, PathAge = 1, Acting = 0;
	bool bRoared = false;
	/** Seconds until the falling body is left to physics. */
	float Drop = -1;
	FVector Push = FVector::ZeroVector;
};

/** Something thrown at the player: a cleaver, a fireball or a bolt. */
UCLASS()
class ATBSShot : public AActor
{
	GENERATED_BODY()

public:
	ATBSShot();

	void Launch(const FTBSEnemyKind& Kind, ETBSEnemy Type, const FVector& Target);
	virtual void Tick(float DeltaTime) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Body;
	FVector Velocity = FVector::ZeroVector;
	float Drop = 0, Power = 0, Life = 0, Tumble = 0;
};
