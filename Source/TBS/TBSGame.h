#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "TBSGame.generated.h"

class ATBSDoor;
enum class ETBSWeapon : uint8;
class ATBSEnemy;
class ATBSLift;
class ATBSPlayer;
class STBSHud;
class UAudioComponent;
enum class ETBSClass : uint8;

UENUM()
enum class ETBSState : uint8 { Ready, Playing, Paused, Empty, Lost, Won, Next, Choosing };

/** Mr Johnson's two contracts, three hostiles and then four machines. Free roam has no hostiles and endless stamina. */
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
	/** A contract is under way behind the pause screen or the class page, and must be found as it was left. */
	bool IsHeld() const { return Now == ETBSState::Paused || (Now == ETBSState::Choosing && (Before == ETBSState::Playing || Before == ETBSState::Paused)); }
	/** After the last hostile falls there is a moment to breathe before the contract closes. */
	bool IsClear() const { return ClearedIn > 0; }
	const TArray<TObjectPtr<ATBSEnemy>>& Enemies() const { return Hostiles; }
	const TArray<TObjectPtr<ATBSEnemy>>& Fallen() const { return Bodies; }
	/** A spell has used up a body. */
	void Take(ATBSEnemy* Body);
	/** 0 for the first contract and 1 for the second. */
	int32 Contract() const { return Job; }

	/** The class to play, which outlives a change of map. */
	static ETBSClass Wanted();
	/** The class page: look through the classes, take one and start over, or leave it as it was. */
	void OpenClasses();
	void Preview(ETBSClass Class);
	void Choose();
	void CloseClasses();
	/** False while nobody has chosen yet, when there is nothing to go back to. */
	bool CanLeaveClasses() const;
	/** Another page covers the game: hold everything still. */
	void Hold(bool bStill);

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
	void ResetWorld(bool bKeepBodies = false);
	void Enter(ETBSState To);
	void Spawn(int32 Job);
	void Play(FName Track);
	ATBSPlayer* Player() const;

	UPROPERTY() TArray<TObjectPtr<ATBSEnemy>> Hostiles;
	UPROPERTY() TArray<TObjectPtr<ATBSEnemy>> Bodies;
	UPROPERTY() TObjectPtr<UAudioComponent> Music;
	FTransform Start;
	ETBSState Now = ETBSState::Ready, Before = ETBSState::Ready;
	/** What she held when the class page opened. */
	ETBSWeapon Carried{};
	FName Tune;
	int32 Job = 0;
	float ClearedIn = 0;
	bool bRoam = false;
};

/** A page that can cover the game at any time. */
UENUM()
enum class ETBSPage : uint8 { None, Options, Map };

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
	/** Which city the briefing offers: one of ATBSCity::Places, or after those the classic district, or a seed. */
	int32 City() const { return Wanted; }
	static int32 Classic();
	static int32 Seeded() { return Classic() + 1; }
	const FString& Seed() const { return SeedText; }
	/** True when accepting means leaving for another city first. */
	bool IsLeaving() const;
	bool IsTyping() const { return Typing.IsValid(); }
	ETBSPage Page() const { return Shown; }
	/** Which line of the options is chosen. */
	int32 Option() const { return Row; }
	/** The district map's middle in centimetres, and how many metres fit in its height. */
	FVector2D MapMiddle() const { return Middle; }
	float MapSpan() const { return Span; }
	/** Where the HUD last drew the button and the class cards, for the mouse. */
	FBox2D ButtonBox = FBox2D(ForceInit);
	TArray<FBox2D> CardBoxes;

private:
	void Play(float DeltaTime);
	void Menu();
	void Classes();
	void Options(float DeltaTime);
	void Map(float DeltaTime);
	void Turn(ETBSPage To);
	/** Held keys repeat after a moment. Returns -1, 0 or 1. */
	int32 Steps(float DeltaTime, const FKey& Less, const FKey& More, const FKey& PadLess, const FKey& PadMore);
	bool Clicked(const FBox2D& Box) const;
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
	ETBSPage Shown = ETBSPage::None;
	int32 Row = 0;
	FVector2D Middle = FVector2D::ZeroVector;
	float Span = 500;
	TWeakObjectPtr<ATBSLift> Open;
	FDelegateHandle Focus;
	int32 Chosen = 0, Typed = 0;
	float TypedAge = 0, Repeat = 0;
	bool bPad = false, bCursor = false, bScripted = false;
};
