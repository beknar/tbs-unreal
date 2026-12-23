#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "TBSPlayer.h"
#include "TBSPowers.generated.h"

class ATBSCity;
class ATBSEnemy;
class UNiagaraComponent;

/** What a power does. The numbers beside it in the table say how much. */
enum class ETBSPower : uint8
{
	Bolt, Ward, Lash, Skin, Drain, Dispel, Nova, Cloud, Veil, Curse, Raise, Rune, Mirror, Corpse, Pillar, Rift, Pact, Knight, Meteors,
	Sanctum, Apocalypse, Swarm, Recharge, Reflect, Teleport, Heal, Regen, Sedate, Chi, Leap, Flash, Parry, Dash, Roll, Water
};

struct FTBSPower
{
	const TCHAR* Name;
	ETBSPower Kind;
	/** Mana, seconds before it can be used again, damage, seconds it lasts, and reach in metres. */
	float Cost, Wait, Power, Seconds, Radius;
	/** Which effects show it. */
	const TCHAR* Look;
	/** The clip it is performed with. */
	const TCHAR* Clip;
};

struct FTBSClass
{
	const TCHAR* Id;
	const TCHAR* Title;
	const TCHAR* Features;
	ETBSWeapon Primary;
	/** Most mana, and the share of it that comes back each second. */
	float Mana, Regain;
	/** Makes every model 1.78 m tall. */
	float Scale;
	TConstArrayView<FTBSPower> Powers;
};

/** The powers of whichever class is being played. Rules and numbers follow powers.js and spells.json of the browser game. */
UCLASS()
class UTBSPowers : public UActorComponent
{
	GENERATED_BODY()

public:
	static const FTBSClass& Describe(ETBSClass Class);
	static constexpr int32 Classes = 4;

	void Reset(ETBSClass Class);
	void Advance(float DeltaTime);
	void Cycle(int32 Step);
	/** Use the chosen power, or this one. Returns false if it could not be used. */
	bool Cast(int32 Which = INDEX_NONE);
	bool CastKind(ETBSPower Kind);
	/** What is left of a blow after wards, dodges and the rest. Some of them strike back. */
	float Incoming(float Amount, ATBSEnemy* From, float Health);

	TConstArrayView<FTBSPower> List() const { return Powers; }
	int32 Chosen() const { return Pick; }
	void Choose(int32 Which) { if (Powers.IsValidIndex(Which)) Pick = Which; }
	float Mana() const { return Magic; }
	float MaxMana() const { return MaxMagic; }
	/** Seconds until a power can be used again. */
	float Wait(int32 Which) const;
	bool IsCasting() const { return Clock < Lock; }
	bool IsActive(ETBSPower Kind) const;
	float Left(ETBSPower Kind) const;
	/** Why the last try did nothing, for a moment. */
	FString Notice() const { return Clock < NoticeEnd ? Note : FString(); }

private:
	struct FTask
	{
		float Age = 0, Seconds = 0;
		/** Progress from 0 to 1, age and the step just taken, in seconds. */
		TFunction<void(float, float, float)> Update;
		TFunction<void()> End;
	};
	struct FBuff { float End = 0; FVector Origin = FVector::ZeroVector; int32 Layers = 0; };
	using FPlace = TFunction<FVector()>;

	ATBSPlayer* Hero() const;
	const ATBSCity* City() const;
	void Add(float Seconds, TFunction<void(float, float, float)> Update, TFunction<void()> End = nullptr);
	void Repeat(int32 Count, float Every, TFunction<void(int32)> Do);
	bool Sees(const FVector& From, const FVector& To) const;
	void Strike(ATBSEnemy* Enemy, float Power);
	void Area(const FVector& Where, float Metres, float Power, const FString& Look, TFunction<void(ATBSEnemy*)> Also = nullptr);
	void Bolt(const FVector& From, FPlace To, const FString& Look, TFunction<void(const FVector&)> Land, float Scale = 1);
	/** An effect that stays for a while, on the hero or at a place. */
	void Stay(const FString& Look, float Seconds, const FVector* Where = nullptr, float Scale = 1);
	void Dart(const FVector& Way, float Metres, float Seconds);
	void Summon(const FVector& Where, float Seconds, bool bKnight);
	void Begin(ETBSPower Kind, float Seconds, int32 Layers = 0);
	void Tell(const TCHAR* Why);
	FPlace Follow(ATBSEnemy* Enemy, const FVector& Otherwise) const;
	FVector Ground(const FVector& Place) const;
	/** Neither side's bodies stop a spell, standing or fallen. */
	void Ignore(struct FCollisionQueryParams& Query) const;

	/** Spent keeps what Reset took away until the next frame, since one of them may still be running. */
	TArray<TUniquePtr<FTask>> Tasks, Spent;
	TMap<ETBSPower, FBuff> Buffs;
	TMap<int32, float> Waits;
	TConstArrayView<FTBSPower> Powers;
	UPROPERTY() TArray<TObjectPtr<ATBSEnemy>> Friends;
	ETBSClass Played = ETBSClass::Soldier;
	int32 Pick = 0;
	float Magic = 0, MaxMagic = 0, Regain = 0, Clock = 0, Lock = 0, NoticeEnd = 0;
	FString Note;
	/** The last dry place she stood, to come back to when walking on water ends. */
	FVector Dry = FVector::ZeroVector;
	bool bWater = false;
	void Shore();
};
