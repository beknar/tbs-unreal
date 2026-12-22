#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "TBSPlaytest.generated.h"

class ATBSController;
class ATBSEnemy;
class ATBSGameMode;
class ATBSPlayer;

/**
 * Plays the first contract by pressing keys, moving the mouse or working a gamepad, then writes what happened and quits.
 * It never touches the game's own state: every step goes through the same key events as a person's hands.
 *   -TBSPlaytest=<report.json> -TBSInput=keys|pad [-TBSMap=<map>]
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
	FString Report, Travel, Failure;
	int32 House = INDEX_NONE;
	int32 Index = 0, PathStep = 0, Stage = 0, Failed = 0;
	float Inside = 0, PathAge = 99, Pulse = 0, Best = 0;
	bool bPad = false, bDone = false;
	ATBSController* Mind = nullptr;
	ATBSPlayer* Hero = nullptr;
	ATBSGameMode* Game = nullptr;
};
