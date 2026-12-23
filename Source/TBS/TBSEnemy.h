#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "TBSPlayer.h"
#include "TBSEnemy.generated.h"

class ATBSPlayer;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UTBSAnim;

UENUM()
enum class ETBSEnemy : uint8 { Thug, Alien, Monster, Construct, Drone };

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
	bool IsMachine() const { return Kind == ETBSEnemy::Construct || Kind == ETBSEnemy::Drone; }
	/** Raised or summoned by a spell: it fights for the player and nothing harms it. */
	bool bFriend = false;

	/** What powers do to it, for so many seconds. */
	void Slow(float Seconds) { SlowFor = FMath::Max(SlowFor, Seconds); }
	void Sedate(float Seconds) { DrowsyFor = FMath::Max(DrowsyFor, Seconds); }
	void Weaken(float Seconds) { FrailFor = FMath::Max(FrailFor, Seconds); }
	void Stagger(float Seconds) { Stun = FMath::Max(Stun, Seconds); }
	void Shove(const FVector& Way, float Metres);
	bool IsFrail() const { return FrailFor > 0; }
	bool IsSedated() const { return DrowsyFor > 0; }
	bool IsSlowed() const { return SlowFor > 0; }
	/** A friend's orders: go there, or strike whatever is in front. */
	void Serve(const FVector& Goal);
	void Swing();
	FVector BarPlace() const;
	/** For the playtest: whether the last search found a way to the player. */
	bool bHasPath = false;

private:
	void Think(float DeltaTime, ATBSPlayer* Player);
	void WalkTo(const FVector& Goal, float Speed);
	void Hover(float DeltaTime, const FVector& Toward, float Range);
	void Launch(ATBSPlayer* Player);
	/** Its share of full speed, with whatever slows it. */
	float Share() const { return DrowsyFor > 0 ? 0.18f : SlowFor > 0 ? 0.55f : 1; }
	bool Sees(const FVector& Target) const;
	FVector ShotOrigin() const;
	void Move(const TCHAR* Clip, float Rate, float Fade = 0.2f);
	void Act(const TCHAR* Clip, float Rate);
	UTBSAnim* Anim() const;

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Charge;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Tool;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<USkeletalMeshComponent> Gun;

	TArray<FVector> Path;
	int32 Step = 0;
	float Cooldown = 0, Winding = 0, Stun = 0, Delay = 0, PathAge = 1, Acting = 0, SlowFor = 0, DrowsyFor = 0, FrailFor = 0, Bob = 0, Fall = 0, Ground = 0;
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
	TWeakObjectPtr<ATBSEnemy> From;
	FVector Velocity = FVector::ZeroVector;
	float Drop = 0, Power = 0, Life = 0, Tumble = 0;
};
