#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "TBSGame.generated.h"

class ATBSDoor;
class ATBSEnemy;
class ATBSLift;
class ATBSPlayer;
class STBSHud;
class UAudioComponent;

UENUM()
enum class ETBSState : uint8 { Ready, Playing, Paused, Empty, Lost, Won };

/** Mr Johnson's first contract: three hostiles in the park. Free roam has no hostiles and endless stamina. */
UCLASS()
class ATBSGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ATBSGameMode();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	ETBSState State() const { return Now; }
	bool IsPlaying() const { return Now == ETBSState::Playing; }
	bool IsRoaming() const { return bRoam; }
	/** After the last hostile falls there is a moment to breathe before the contract closes. */
	bool IsClear() const { return ClearedIn > 0; }
	const TArray<TObjectPtr<ATBSEnemy>>& Enemies() const { return Hostiles; }

	/** The briefing's main button: accept, retry, resume or play again. */
	void Confirm();
	void Pause();
	void ToggleRoam();
	void Lose();
	void RunOut();
	void Killed(ATBSEnemy* Enemy);

	FString Kicker() const;
	FString Title() const;
	FString Brief() const;
	FString Button() const;
	FString Objective() const;

private:
	void ResetWorld();
	void Enter(ETBSState Next);
	ATBSPlayer* Player() const;

	UPROPERTY() TArray<TObjectPtr<ATBSEnemy>> Hostiles;
	UPROPERTY() TArray<TObjectPtr<ATBSEnemy>> Bodies;
	UPROPERTY() TObjectPtr<UAudioComponent> Music;
	FTransform Start;
	ETBSState Now = ETBSState::Ready;
	float ClearedIn = 0;
	bool bRoam = false;
};

/** Reads keyboard, mouse and gamepad every frame, so aim follows the hand with no extra delay. */
UCLASS()
class ATBSController : public APlayerController
{
	GENERATED_BODY()

public:
	ATBSController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void PlayerTick(float DeltaTime) override;

	bool UsesPad() const { return bPad; }
	/** The lift whose floor list is open, if any. */
	ATBSLift* Panel() const { return Open.Get(); }
	int32 Choice() const { return Chosen; }
	/** What E or RB would do here. */
	FString Prompt() const;
	/** Which city the briefing offers: 0 Seattle, 1 the classic district, 2 a seed. */
	int32 City() const { return Wanted; }
	const FString& Seed() const { return SeedText; }
	/** True when accepting means leaving for another city first. */
	bool IsLeaving() const;
	bool IsTyping() const { return Typing.IsValid(); }
	/** Where the HUD last drew the button, for the mouse. */
	FBox2D ButtonBox = FBox2D(ForceInit);

private:
	void Play(float DeltaTime);
	void Menu();
	void ChooseCity();
	void Travel();
	void TypeSeed();
	void TypedSeed(const FString& Text, bool bKeep);
	void UsePanel(float DeltaTime);
	void Use();
	void ShowCursor(bool bShow);
	void FocusChanged(bool bActive);
	bool Hit(const FKey& Key) const { return WasInputKeyJustPressed(Key); }
	ATBSDoor* NearDoor() const;
	ATBSLift* NearLift() const;

	TSharedPtr<STBSHud> Hud;
	TSharedPtr<class SWidget> Typing;
	FString SeedText;
	int32 Wanted = 0;
	TWeakObjectPtr<ATBSLift> Open;
	FDelegateHandle Focus;
	int32 Chosen = 0, Typed = 0;
	float TypedAge = 0, Repeat = 0;
	bool bPad = false, bCursor = false, bScripted = false;
};
