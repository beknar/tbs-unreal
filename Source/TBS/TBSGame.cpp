#include "TBSGame.h"

#include "Components/AudioComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Sound/SoundWave.h"
#include "Styling/CoreStyle.h"
#include "TBSCity.h"
#include "TBSDoors.h"
#include "TBSEnemy.h"
#include "TBSHud.h"
#include "TBSInteriors.h"
#include "TBSPlayer.h"
#include "TBSSeedCity.h"
#include "TBSSeedPlan.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"

ATBSGameMode::ATBSGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = ATBSPlayer::StaticClass();
	PlayerControllerClass = ATBSController::StaticClass();
}

ATBSPlayer* ATBSGameMode::Player() const
{
	return Cast<ATBSPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
}

void ATBSGameMode::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It) Start = It->GetActorTransform();
	ResetWorld();
}

void ATBSGameMode::ResetWorld()
{
	ClearedIn = 0;
	if (UTBSInteriors* Rooms = UTBSInteriors::Get(this)) Rooms->Reset();
	for (TArray<TObjectPtr<ATBSEnemy>>* List : { &Hostiles, &Bodies })
	{
		for (ATBSEnemy* Enemy : *List) if (IsValid(Enemy)) Enemy->Destroy();
		List->Reset();
	}
	for (TActorIterator<ATBSShot> It(GetWorld()); It; ++It) It->Destroy();
	for (TActorIterator<ATBSDoor> It(GetWorld()); It; ++It) if (It->bStreet) It->Reset();
	for (TActorIterator<ATBSLift> It(GetWorld()); It; ++It) It->Reset();
	if (ATBSPlayer* Hero = Player())
	{
		Hero->ResetTo(Start);
		Hero->bEndlessStamina = bRoam;
	}
	if (bRoam || !ATBSCity::Get(this)) return;

	// The browser game's places for the first contract, measured from the middle of the park.
	const struct { ETBSEnemy Kind; float X, Y; } Places[] = {
		{ ETBSEnemy::Thug, -200, -200 }, { ETBSEnemy::Alien, 300, -600 }, { ETBSEnemy::Monster, 100, -1300 } };
	int32 Index = 0;
	for (const auto& Place : Places)
	{
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector Spot(Place.X, Place.Y, 15 + ATBSEnemy::Describe(Place.Kind).Half * 100 + 3);
		const FRotator Facing(0, (Start.GetLocation() - Spot).Rotation().Yaw, 0);
		ATBSEnemy* Enemy = GetWorld()->SpawnActor<ATBSEnemy>(Spot, Facing, Spawn);
		if (!Enemy) continue;
		Enemy->Become(Place.Kind, Index++);
		Hostiles.Add(Enemy);
	}
}

void ATBSGameMode::Enter(ETBSState Next)
{
	Now = Next;
	UGameplayStatics::SetGamePaused(this, Next == ETBSState::Paused);
	const ATBSCity* City = ATBSCity::Get(this);
	if (!City) return;
	if (Next == ETBSState::Won) City->Play(TEXT("note_won"), 0.5f);
	else if (Next == ETBSState::Empty) City->Play(TEXT("note_empty"), 0.5f);
	else if (Next == ETBSState::Playing) City->Play(TEXT("note_go"), 0.5f);
	if (!Music)
	{
		if (const TObjectPtr<USoundWave>* Track = City->Sounds.Find(TEXT("music")))
			Music = UGameplayStatics::CreateSound2D(this, Track->Get(), 0.21f, 1, 0, nullptr, true, false);
	}
	if (!Music) return;
	Music->bIsUISound = true;
	if (Next != ETBSState::Playing) Music->SetPaused(true);
	else if (Music->IsPlaying() || Music->bIsPaused) Music->SetPaused(false);
	else Music->Play();
}

void ATBSGameMode::Confirm()
{
	if (Now == ETBSState::Playing) return;
	if (Now != ETBSState::Paused && Now != ETBSState::Ready) ResetWorld();
	Enter(ETBSState::Playing);
}

void ATBSGameMode::Pause()
{
	if (IsPlaying()) Enter(ETBSState::Paused);
}

void ATBSGameMode::ToggleRoam()
{
	if (IsPlaying()) return;
	bRoam = !bRoam;
	ResetWorld();
	Enter(bRoam ? ETBSState::Playing : ETBSState::Ready);
}

void ATBSGameMode::Lose()
{
	if (IsPlaying()) Enter(ETBSState::Lost);
}

void ATBSGameMode::RunOut()
{
	if (IsPlaying() && !bRoam && !IsClear()) Enter(ETBSState::Empty);
}

void ATBSGameMode::Killed(ATBSEnemy* Enemy)
{
	Hostiles.Remove(Enemy);
	Bodies.Add(Enemy);
	if (Hostiles.IsEmpty()) ClearedIn = Enemy->Kind == ETBSEnemy::Monster ? 2.7f : 1.4f;
}

void ATBSGameMode::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!IsPlaying() || ClearedIn <= 0) return;
	ClearedIn -= DeltaTime;
	if (ClearedIn <= 0) Enter(ETBSState::Won);
}

FString ATBSGameMode::Kicker() const
{
	return TEXT("MR JOHNSON  /  SECURE LINE");
}

FString ATBSGameMode::Title() const
{
	switch (Now)
	{
	case ETBSState::Lost: return TEXT("Agent down");
	case ETBSState::Won: return TEXT("District secured");
	case ETBSState::Paused: return bRoam ? TEXT("Free roam paused") : TEXT("Contract paused");
	case ETBSState::Empty: return TEXT("Out of ammunition");
	default: return TEXT("Contract 01  /  Clear the boulevard");
	}
}

FString ATBSGameMode::Brief() const
{
	switch (Now)
	{
	case ETBSState::Lost: return TEXT("They were faster this time. The client is still paying, so take the contract again.");
	case ETBSState::Won: 
		return FString::Printf(TEXT("Three hostiles down and the %s is quiet. Clean work, agent."),
			!ATBSCity::Get(this) || ATBSCity::Get(this)->bMapped ? TEXT("park") : TEXT("avenue"));
	case ETBSState::Paused: return TEXT("Take your time. Nothing moves until you do.");
	case ETBSState::Empty: return TEXT("Both weapons are dry. Pull out, rearm and try again.");
	default:
		return FString::Printf(TEXT("A thug, an alien and something worse have taken %s. Put all three down and stay on your feet."),
			!ATBSCity::Get(this) || ATBSCity::Get(this)->bMapped ? TEXT("Westlake Park") : TEXT("the main avenue"));
	}
}

FString ATBSGameMode::Button() const
{
	switch (Now)
	{
	case ETBSState::Lost:
	case ETBSState::Empty: return TEXT("RETRY");
	case ETBSState::Won: return TEXT("PLAY AGAIN");
	case ETBSState::Paused: return TEXT("RESUME");
	default: return TEXT("ACCEPT");
	}
}

FString ATBSGameMode::Objective() const
{
	if (bRoam) return TEXT("Free roam  \u00B7  doors in mint");
	if (IsClear()) return TEXT("Area clear");
	if (Now == ETBSState::Won) return TEXT("Contract complete");
	return FString::Printf(TEXT("%d hostile%s remaining"), Hostiles.Num(), Hostiles.Num() == 1 ? TEXT("") : TEXT("s"));
}

// ---------------------------------------------------------------- controls

namespace
{
	constexpr float Dead = 0.16f;

	float Live(float Value)
	{
		return FMath::Abs(Value) > Dead ? Value : 0;
	}
}

ATBSController::ATBSController()
{
	bShouldPerformFullTickWhenPaused = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
}

void ATBSController::BeginPlay()
{
	Super::BeginPlay();
	const TCHAR* Line = FCommandLine::Get();
	FString Ignored;
	bScripted = FParse::Value(Line, TEXT("TBSPlaytest="), Ignored) || FParse::Value(Line, TEXT("TBSPerf="), Ignored);
	if (UGameViewportClient* View = GetWorld()->GetGameViewport())
	{
		SAssignNew(Hud, STBSHud).Owner(this);
		View->AddViewportWidgetContent(Hud.ToSharedRef(), 10);
	}
	if (const ATBSCity* City = ATBSCity::Get(this); City && City->bSeeded)
	{
		SeedText = TBSSeedCity::Wanted();
		Wanted = SeedText.Equals(TEXT("classic"), ESearchCase::CaseSensitive) ? 1 : 2;
	}
	bCursor = true;
	ShowCursor(false);
	if (FSlateApplication::IsInitialized())
		Focus = FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this, &ATBSController::FocusChanged);
}

void ATBSController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UGameViewportClient* View = GetWorld()->GetGameViewport())
	{
		if (Hud) View->RemoveViewportWidgetContent(Hud.ToSharedRef());
		if (Typing) View->RemoveViewportWidgetContent(Typing.ToSharedRef());
	}
	Typing.Reset();
	Hud.Reset();
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().OnApplicationActivationStateChanged().Remove(Focus);
	Super::EndPlay(Reason);
}

void ATBSController::FocusChanged(bool bActive)
{
	// A window in the background would otherwise be a losing fight. Scripted runs carry on.
	if (bActive || bScripted) return;
	Open.Reset();
	if (ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>()) Game->Pause();
}

void ATBSController::ShowCursor(bool bShow)
{
	if (bCursor == bShow) return;
	bCursor = bShow;
	SetShowMouseCursor(bShow);
	if (bShow)
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Mode);
	}
	else SetInputMode(FInputModeGameOnly());
}

void ATBSController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	ATBSPlayer* Hero = Cast<ATBSPlayer>(GetPawn());
	if (!Game || !Hero) return;

	// Prompts follow whichever device was touched last.
	static const FKey PadKeys[] = { EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left,
		EKeys::Gamepad_FaceButton_Top, EKeys::Gamepad_RightTrigger, EKeys::Gamepad_LeftTrigger, EKeys::Gamepad_RightShoulder,
		EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_Special_Left, EKeys::Gamepad_Special_Right };
	float MouseX = 0, MouseY = 0;
	GetInputMouseDelta(MouseX, MouseY);
	for (const FKey& Key : PadKeys) if (Hit(Key)) bPad = true;
	for (const FKey& Key : { EKeys::Gamepad_LeftX, EKeys::Gamepad_LeftY, EKeys::Gamepad_RightX, EKeys::Gamepad_RightY })
		if (Live(GetInputAnalogKeyState(Key)) != 0) bPad = true;
	for (const FKey& Key : { EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::E, EKeys::F, EKeys::Enter, EKeys::SpaceBar, EKeys::LeftMouseButton })
		if (Hit(Key)) bPad = false;
	if (FMath::Abs(MouseX) + FMath::Abs(MouseY) > 3) bPad = false;

	ShowCursor(!Game->IsPlaying() || Open.IsValid());
	Hero->Intent = FTBSIntent();
	if (!Game->IsPlaying())
	{
		Open.Reset();
		Menu();
	}
	else if (Open.IsValid()) UsePanel(DeltaTime);
	else Play(DeltaTime);
}

void ATBSController::Menu()
{
	ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (IsTyping()) return;
	if (Game->State() != ETBSState::Paused) ChooseCity();
	if (Hit(EKeys::F) || Hit(EKeys::Gamepad_Special_Left))
	{
		Game->ToggleRoam();
		return;
	}
	float X = 0, Y = 0;
	const bool bClicked = Hit(EKeys::LeftMouseButton) && GetMousePosition(X, Y) && ButtonBox.bIsValid && ButtonBox.IsInside(FVector2D(X, Y));
	const bool bResume = Game->State() == ETBSState::Paused && (Hit(EKeys::Escape) || Hit(EKeys::Gamepad_Special_Right));
	if (bClicked || bResume || Hit(EKeys::Enter) || Hit(EKeys::Gamepad_FaceButton_Bottom))
	{
		if (IsLeaving() && Game->State() != ETBSState::Paused) Travel();
		else Game->Confirm();
	}
}

bool ATBSController::IsLeaving() const
{
	const ATBSCity* City = ATBSCity::Get(this);
	if (!City || (City->bMapped && !Wanted)) return false;
	return City->bSeeded == !Wanted || !SeedText.Equals(TBSSeedCity::Wanted(), ESearchCase::CaseSensitive);
}

void ATBSController::ChooseCity()
{
	const auto Roll = []
	{
		// Something short to read out to a friend.
		static const TCHAR* const Words[] = { TEXT("delta"), TEXT("harbor"), TEXT("neon"), TEXT("cedar"), TEXT("onyx"), TEXT("ember"), TEXT("vesper"), TEXT("cobalt"), TEXT("juniper"), TEXT("quartz") };
		return FString::Printf(TEXT("%s-%d"), Words[FMath::RandHelper(UE_ARRAY_COUNT(Words))], FMath::RandRange(10, 999));
	};
	const int32 Step = int32(Hit(EKeys::Right) || Hit(EKeys::Gamepad_DPad_Right)) - int32(Hit(EKeys::Left) || Hit(EKeys::Gamepad_DPad_Left));
	if (Step)
	{
		Wanted = (Wanted + Step + 3) % 3;
		SeedText = Wanted == 1 ? FString(TEXT("classic")) : Wanted == 2 ? Roll() : FString();
	}
	if (Wanted != 2) return;
	if (Hit(EKeys::R) || Hit(EKeys::Gamepad_FaceButton_Left)) SeedText = Roll();
	if (Hit(EKeys::T)) TypeSeed();
}

void ATBSController::Travel()
{
	if (Wanted) TBSSeedCity::Want(SeedText);
	UGameplayStatics::OpenLevel(this, Wanted ? TEXT("/Game/TBS/Maps/L_Seeds") : TEXT("/Game/TBS/Maps/L_Seattle"));
}

void ATBSController::TypeSeed()
{
	UGameViewportClient* View = GetWorld()->GetGameViewport();
	if (!View) return;
	const TSharedRef<SEditableTextBox> Box = SNew(SEditableTextBox)
		.Text(FText::FromString(SeedText))
		.SelectAllTextWhenFocused(true)
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
		.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type How) { TypedSeed(Text.ToString(), How == ETextCommit::OnEnter); });
	Typing = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center) [ SNew(SBox).WidthOverride(520) [ Box ] ];
	View->AddViewportWidgetContent(Typing.ToSharedRef(), 20);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Box);
	SetInputMode(Mode);
}

void ATBSController::TypedSeed(const FString& Text, bool bKeep)
{
	if (!Typing) return;
	if (bKeep) SeedText = TBSSeed::Normalize(Text);
	// Closing the box takes the focus away, which commits once more, so forget it first.
	const TSharedRef<SWidget> Old = Typing.ToSharedRef();
	Typing.Reset();
	if (UGameViewportClient* View = GetWorld()->GetGameViewport()) View->RemoveViewportWidgetContent(Old);
	bCursor = false;
	ShowCursor(true);
}

void ATBSController::Play(float DeltaTime)
{
	ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	ATBSPlayer* Hero = CastChecked<ATBSPlayer>(GetPawn());
	if (Hit(EKeys::Escape) || Hit(EKeys::Gamepad_Special_Right))
	{
		Game->Pause();
		return;
	}
	const auto Down = [this](const FKey& Key) { return IsInputKeyDown(Key); };
	FTBSIntent& Wish = Hero->Intent;
	Wish.Move.X = Down(EKeys::D) - Down(EKeys::A) + Live(GetInputAnalogKeyState(EKeys::Gamepad_LeftX));
	Wish.Move.Y = Down(EKeys::W) - Down(EKeys::S) + Live(GetInputAnalogKeyState(EKeys::Gamepad_LeftY));
	Wish.bSprint = Down(EKeys::LeftShift) || Down(EKeys::RightShift) || Down(EKeys::Gamepad_LeftThumbstick);
	Wish.bAim = Down(EKeys::RightMouseButton) || GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis) > 0.4f || Down(EKeys::Gamepad_LeftTrigger);
	Wish.bFire = Down(EKeys::LeftMouseButton) || GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis) > 0.4f || Down(EKeys::Gamepad_RightTrigger);
	Wish.bFirePressed = Hit(EKeys::LeftMouseButton);
	Wish.bReload = Down(EKeys::R) || Down(EKeys::Gamepad_FaceButton_Left);
	Wish.bJump = Hit(EKeys::SpaceBar) || Hit(EKeys::Gamepad_FaceButton_Bottom);
	Wish.bOrbit = Down(EKeys::C) || Down(EKeys::Gamepad_LeftShoulder);

	// 0.002 radians for each pixel of mouse travel, and half that while aiming.
	float MouseX = 0, MouseY = 0;
	GetInputMouseDelta(MouseX, MouseY);
	const float Slow = Hero->IsAiming() ? 0.5f : 1;
	Wish.Look = FVector2D(MouseX, MouseY) * FMath::RadiansToDegrees(0.002f) * Slow;
	Wish.Look.X += FMath::RadiansToDegrees(2.4f) * Slow * DeltaTime * Live(GetInputAnalogKeyState(EKeys::Gamepad_RightX));
	Wish.Look.Y += FMath::RadiansToDegrees(1.7f) * Slow * DeltaTime * Live(GetInputAnalogKeyState(EKeys::Gamepad_RightY));

	if (Hit(EKeys::One)) Hero->Equip(ETBSWeapon::Rifle);
	if (Hit(EKeys::Two)) Hero->Equip(ETBSWeapon::Pistol);
	if (Hit(EKeys::Gamepad_FaceButton_Top)) Hero->SwitchWeapon();
	if (Hit(EKeys::H) || Hit(EKeys::Gamepad_FaceButton_Right)) Hero->ToggleHolster();
	if (Hit(EKeys::E) || Hit(EKeys::Gamepad_RightShoulder)) Use();
}

ATBSDoor* ATBSController::NearDoor() const
{
	if (!GetPawn()) return nullptr;
	for (TActorIterator<ATBSDoor> It(GetWorld()); It; ++It)
	{
		const FVector Way = GetPawn()->GetActorLocation() - It->GetActorLocation();
		if (It->bStreet && Way.Size2D() < 330 && FMath::Abs(Way.Z) < 250) return *It;
	}
	return nullptr;
}

ATBSLift* ATBSController::NearLift() const
{
	if (!GetPawn()) return nullptr;
	for (TActorIterator<ATBSLift> It(GetWorld()); It; ++It)
	{
		const FVector Here = GetPawn()->GetActorLocation();
		if (!It->IsMoving() && (It->Holds(Here) || It->Waits(Here))) return *It;
	}
	return nullptr;
}

void ATBSController::Use()
{
	const FVector Here = GetPawn()->GetActorLocation();
	if (ATBSLift* Lift = NearLift())
	{
		if (Lift->Holds(Here))
		{
			Open = Lift;
			Chosen = Lift->Floor();
			Typed = 0;
			Repeat = 0;
		}
		else if (Lift->LandingDoor) Lift->Call(Lift->FloorAt(Here));
		else Lift->OpenDoors();
		return;
	}
	if (ATBSDoor* Door = NearDoor())
	{
		Door->SetOpen(!Door->IsOpen());
		if (const ATBSCity* City = ATBSCity::Get(this)) City->PlayAt(TEXT("slide"), Door->GetActorLocation(), 0.5f);
	}
}

void ATBSController::UsePanel(float DeltaTime)
{
	const int32 Top = Open->Floors.Num();
	static const FKey Digits[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	static const FKey Pads[] = { EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour,
		EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine };
	TypedAge += DeltaTime;
	for (int32 Digit = 0; Digit < 10; ++Digit)
	{
		if (!Hit(Digits[Digit]) && !Hit(Pads[Digit])) continue;
		// Two digits typed close together make one number.
		Typed = TypedAge < 1.2f && Typed * 10 + Digit <= Top ? Typed * 10 + Digit : Digit;
		TypedAge = 0;
		if (Typed >= 1 && Typed <= Top) Chosen = Typed - 1;
	}
	const bool bUp = IsInputKeyDown(EKeys::Up) || IsInputKeyDown(EKeys::Gamepad_DPad_Up);
	const bool bDown = IsInputKeyDown(EKeys::Down) || IsInputKeyDown(EKeys::Gamepad_DPad_Down);
	const bool bFresh = Hit(EKeys::Up) || Hit(EKeys::Down) || Hit(EKeys::Gamepad_DPad_Up) || Hit(EKeys::Gamepad_DPad_Down);
	Repeat = bFresh ? 0.35f : Repeat - DeltaTime;
	if ((bUp || bDown) && (bFresh || Repeat <= 0))
	{
		if (!bFresh) Repeat = 0.07f;
		Chosen = FMath::Clamp(Chosen + (bUp ? 1 : -1), 0, Top - 1);
	}
	if (Hit(EKeys::Escape) || Hit(EKeys::Gamepad_FaceButton_Right)) Open.Reset();
	else if (Hit(EKeys::Enter) || Hit(EKeys::E) || Hit(EKeys::Gamepad_FaceButton_Bottom) || Hit(EKeys::Gamepad_RightShoulder))
	{
		Open->Go(Chosen);
		Open.Reset();
	}
}

FString ATBSController::Prompt() const
{
	const TCHAR* Key = bPad ? TEXT("RB") : TEXT("E");
	if (!GetPawn() || Open.IsValid()) return FString();
	if (const ATBSLift* Lift = NearLift())
	{
		if (Lift->Holds(GetPawn()->GetActorLocation())) return FString::Printf(TEXT("%s   Choose a floor"), Key);
		return Lift->DoorProgress() > 0.5f ? FString() : FString::Printf(TEXT("%s   Call the lift"), Key);
	}
	if (const ATBSDoor* Door = NearDoor())
		return Door->IsOpen() ? FString::Printf(TEXT("%s   Close the door"), Key) : FString::Printf(TEXT("%s   Enter %s"), Key, *Door->Title);
	return FString();
}
