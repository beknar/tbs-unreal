#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "TBSPlaytest.generated.h"

class ATBSController;
class ATBSEnemy;
class ATBSGameMode;
class ATBSPlayer;
enum class ETBSClass : uint8;

/**
 * Plays the game by pressing keys, moving the mouse or working a gamepad, then writes what happened and quits.
 * It never touches the game's own state: every step goes through the same key events as a person's hands.
 *   -TBSPlaytest=<report.json> -TBSInput=keys|pad [-TBSMap=<map>]
 * With -TBSScript=powers it tries all 62 powers instead. Only there it refills mana and cannot die, or the waits would take an hour.
 */
UCLASS()
class UTBSPlaytest : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;

private:
	struct FStep
	{
		FString Name;
		float Limit;
		/** Runs every frame. Return true when the step is done. */
		TFunction<bool(float)> Run;
	};

	void Write();
	void WritePowers();
	/** A picture of every effect by itself, early and late. */
	void WriteEffects();
	/** From wherever the game is to a fresh briefing as this class. Call every frame until it returns true. */
	bool ToClass(ETBSClass Class);
	/** Shoot whoever is left, and take the contract again after a defeat, up to a few times. True once this contract is over. */
	bool Fight(float DeltaTime, const TCHAR* Picture);
	/** From the briefing: choose another city and go there. The checks go on in the new map. */
	void WriteTravel(int32 Leg);
	void Check(const FString& What, bool bPassed, const FString& Detail = FString());
	void Finish();
	void Shot(const TCHAR* Name);

	void Press(const FKey& Key);
	void Hold(const FKey& Key, bool bDown);
	void Stick(const FKey& Axis, float Value);
	void LetGo();
	/** Turn towards a place with the mouse or right stick. Returns how many degrees are left. */
	float LookAt(const FVector& Place, float DeltaTime);
	void Forward(bool bOn, bool bSprint = false);
	/** Walk to a place, following the navigation mesh where there is one. */
	bool WalkTo(const FVector& Place, float DeltaTime, float Near = 60);
	/** Walk through a furnished storey, round whatever stands there, since the paths outside know nothing of it. */
	bool WalkInside(const FVector& Place, float DeltaTime, float Near = 45);
	/** The nearest building with a lift, enough floors and a front door, which the game furnishes by itself. */
	int32 Ordinary() const;
	ATBSEnemy* Nearest() const;
	/** How high a character's head is above the ground it died on, in centimetres. */
	static float HeadHeight(const class ACharacter* Who);

	TArray<FStep> Steps;
	TArray<TSharedPtr<class FJsonValue>> Results;
	TSet<FKey> Held;
	TArray<FKey> Releases;
	TArray<FVector> Path;
	FVector Goal = FVector::ZeroVector, Mark = FVector::ZeroVector;
	/** How often a contract had to be taken again. */
	int32 Retries = 0;
	float Sum = 0;
	bool bCast = false;
	/** The steps do not depend on each other, so go on after a failure. */
	bool bLoose = false;
	FVector2D Middle = FVector2D::ZeroVector;
	FString Report, Travel, Failure;
	int32 House = INDEX_NONE;
	/** Where she stood before a step moved her, and the car it chose. */
	FVector Stood = FVector::ZeroVector;
	int32 Chosen = -1;
	/** Where she was before the traffic was watched from the nearest lights. */
	FVector Home = FVector::ZeroVector;
	/** Shots in the air and stamina when the class page opened. */
	int32 Flying = 0;
	float Breath = 0;
	int32 Index = 0, PathStep = 0, Stage = 0, Failed = 0;
	float Inside = 0, PathAge = 99, Pulse = 0, Best = 0;
	bool bPad = false, bDone = false;
	ATBSController* Mind = nullptr;
	ATBSPlayer* Hero = nullptr;
	ATBSGameMode* Game = nullptr;
};
