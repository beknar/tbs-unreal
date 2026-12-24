#include "TBSPlaytest.h"

#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformMisc.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TBSBuilding.h"
#include "TBSCity.h"
#include "TBSCrowd.h"
#include "TBSDoors.h"
#include "TBSEnemy.h"
#include "TBSGame.h"
#include "TBSInteriors.h"
#include "TBSPlayer.h"
#include "TBSPowers.h"
#include "TBSSeedPlan.h"
#include "TBSSettings.h"
#include "TBSTraffic.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealClient.h"

namespace
{
	// What outlives a change of map.
	// The cities still to visit, by their number in the briefing's list.
	TArray<int32> Tour;
	int32 Travelled = 0, StepsBefore = 0;
	TArray<TSharedPtr<FJsonValue>> Carried;
	const TCHAR* const Typed = TEXT("Delta-23");
}

bool UTBSPlaytest::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Wanted;
	return Super::ShouldCreateSubsystem(Outer) && FParse::Value(FCommandLine::Get(), TEXT("TBSPlaytest="), Wanted);
}

bool UTBSPlaytest::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UTBSPlaytest::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTBSPlaytest, STATGROUP_Tickables);
}

void UTBSPlaytest::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	FParse::Value(FCommandLine::Get(), TEXT("TBSPlaytest="), Report);
	FParse::Value(FCommandLine::Get(), TEXT("TBSMap="), Travel);
	if (Travel == World.GetMapName()) Travel.Empty();
	FString Device;
	FParse::Value(FCommandLine::Get(), TEXT("TBSInput="), Device);
	bPad = Device == TEXT("pad");
	if (Travelled)
	{
		Travel.Empty();
		Results = Carried;
		WriteTravel(Travelled);
		return;
	}
	FString Script;
	FParse::Value(FCommandLine::Get(), TEXT("TBSScript="), Script);
	if (Script == TEXT("powers")) WritePowers();
	else if (Script == TEXT("effects")) WriteEffects();
	else Write();
	// -TBSFrom=roam starts at the first step with that in its name, to try one thing again quickly.
	FString From;
	if (FParse::Value(FCommandLine::Get(), TEXT("TBSFrom="), From))
	{
		const int32 First = Steps.IndexOfByPredicate([&From](const FStep& Step) { return Step.Name.Contains(From); });
		if (First > 0) Steps.RemoveAt(0, First);
	}
}

// ---------------------------------------------------------------- hands

void UTBSPlaytest::Hold(const FKey& Key, bool bDown)
{
	if (Held.Contains(Key) == bDown) return;
	if (bDown) Held.Add(Key);
	else Held.Remove(Key);
	Mind->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
}

void UTBSPlaytest::Press(const FKey& Key)
{
	Hold(Key, true);
	Releases.AddUnique(Key);
}

void UTBSPlaytest::Stick(const FKey& Axis, float Value)
{
	Mind->InputKey(FInputKeyEventArgs::CreateSimulated(Axis, IE_Axis, Value, 1));
}

void UTBSPlaytest::LetGo()
{
	for (const FKey& Key : Held.Array()) Hold(Key, false);
	for (const FKey& Axis : { EKeys::Gamepad_LeftX, EKeys::Gamepad_LeftY, EKeys::Gamepad_RightX, EKeys::Gamepad_RightY }) if (bPad) Stick(Axis, 0);
}

float UTBSPlaytest::LookAt(const FVector& Place, float DeltaTime)
{
	FVector Eye;
	FRotator Turn;
	Mind->GetPlayerViewPoint(Eye, Turn);
	const FRotator Wanted = (Place - Eye).Rotation();
	const float Yaw = FRotator::NormalizeAxis(Wanted.Yaw - Turn.Yaw), Pitch = FRotator::NormalizeAxis(Wanted.Pitch - Turn.Pitch);
	if (bPad)
	{
		// The stick turns 137 degrees a second at full tilt, and small tilts are ignored.
		const float Slow = Hero->IsAiming() ? 0.5f : 1;
		const auto Tilt = [&](float Angle, float Rate)
		{
			const float Value = FMath::Clamp(Angle / (Rate * Slow * FMath::Max(DeltaTime, 0.03f)) * 0.5f, -1.f, 1.f);
			return FMath::Abs(Angle) < 0.3f ? 0 : FMath::Sign(Value) * FMath::Max(FMath::Abs(Value), 0.17f);
		};
		Stick(EKeys::Gamepad_RightX, Tilt(Yaw, 137.5f));
		Stick(EKeys::Gamepad_RightY, Tilt(Pitch, 97.4f));
	}
	else
	{
		const float PerPixel = FMath::RadiansToDegrees(0.002f) * (Hero->IsAiming() ? 0.5f : 1);
		const float Reach = 420 * DeltaTime / PerPixel;       // a quick hand, not a teleport
		Stick(EKeys::MouseX, FMath::Clamp(Yaw / PerPixel * 0.6f, -Reach, Reach));
		Stick(EKeys::MouseY, FMath::Clamp(Pitch / PerPixel * 0.6f, -Reach, Reach));
	}
	return FMath::Sqrt(Yaw * Yaw + Pitch * Pitch);
}

void UTBSPlaytest::Forward(bool bOn, bool bSprint)
{
	if (bPad)
	{
		Stick(EKeys::Gamepad_LeftY, bOn ? 1 : 0);
		Hold(EKeys::Gamepad_LeftThumbstick, bOn && bSprint);
	}
	else
	{
		Hold(EKeys::W, bOn);
		Hold(EKeys::LeftShift, bOn && bSprint);
	}
}

bool UTBSPlaytest::WalkTo(const FVector& Place, float DeltaTime, float Near)
{
	const FVector Here = Hero->GetActorLocation();
	if (FVector::Dist2D(Here, Place) < Near)
	{
		Forward(false);
		return true;
	}
	PathAge += DeltaTime;
	if (PathAge > 1.5f || !Goal.Equals(Place, 1))
	{
		Goal = Place;
		PathAge = 0;
		Path.Reset();
		PathStep = 1;
		if (const UNavigationPath* Found = UNavigationSystemV1::FindPathToLocationSynchronously(this, Here, Place, Hero))
			if (Found->IsValid() && Found->PathPoints.Num() > 1) Path = Found->PathPoints;
	}
	while (Path.IsValidIndex(PathStep) && FVector::Dist2D(Path[PathStep], Here) < 70) ++PathStep;
	const FVector Next = Path.IsValidIndex(PathStep) ? Path[PathStep] : Place;
	// She walks where the camera faces, and the camera stands to her right, so steer by her own heading.
	const float Off = FRotator::NormalizeAxis((Next - Here).Rotation().Yaw - Mind->GetControlRotation().Yaw);
	FVector Eye;
	FRotator Turn;
	Mind->GetPlayerViewPoint(Eye, Turn);
	LookAt(Eye + FRotator(0, Turn.Yaw + Off, 0).Vector() * 1000, DeltaTime);
	Forward(FMath::Abs(Off) < 35, FMath::Abs(Off) < 10 && FVector::Dist2D(Next, Here) > 900);
	return false;
}

bool UTBSPlaytest::WalkInside(const FVector& Place, float DeltaTime, float Near)
{
	const FVector Here = Hero->GetActorLocation();
	if (FVector::Dist2D(Here, Place) < Near)
	{
		Forward(false);
		return true;
	}
	PathAge += DeltaTime;
	if (PathAge > 1 || !Goal.Equals(Place, 1))
	{
		Goal = Place;
		PathAge = 0;
		Path.Reset();
		PathStep = 0;
		// A flood over 30 cm squares from where she stands.
		constexpr float Cell = 30;
		constexpr int32 Reach = 130;
		const auto Spot = [&](FIntPoint At) { return FVector(Here.X + At.X * Cell, Here.Y + At.Y * Cell, Here.Z + 12); };
		FCollisionQueryParams Skip;
		Skip.AddIgnoredActor(Hero);
		if (const UPrimitiveComponent* Panels = UTBSInteriors::Get(this)->PanelsOf(House)) Skip.AddIgnoredComponent(Panels);
		const FCollisionShape Body = FCollisionShape::MakeCapsule(36, 80);
		TMap<FIntPoint, FIntPoint> From;
		TArray<FIntPoint> Queue = { FIntPoint::ZeroValue };
		From.Add(FIntPoint::ZeroValue, FIntPoint::ZeroValue);
		FIntPoint Closest(0, 0);
		for (int32 Next = 0; Next < Queue.Num(); ++Next)
		{
			const FIntPoint At = Queue[Next];
			if (FVector::Dist2D(Spot(At), Place) < FVector::Dist2D(Spot(Closest), Place)) Closest = At;
			if (FVector::Dist2D(Spot(At), Place) < Cell) break;
			for (const FIntPoint& Way : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				const FIntPoint To = At + Way;
				if (From.Contains(To) || FMath::Abs(To.X) > Reach || FMath::Abs(To.Y) > Reach) continue;
				if (GetWorld()->OverlapBlockingTestByChannel(Spot(To), FQuat::Identity, ECC_Pawn, Body, Skip)) continue;
				From.Add(To, At);
				Queue.Add(To);
			}
		}
		for (FIntPoint At = Closest; At != FIntPoint::ZeroValue; At = From[At]) Path.Insert(Spot(At), 0);
	}
	while (Path.IsValidIndex(PathStep) && FVector::Dist2D(Path[PathStep], Here) < 40) ++PathStep;
	// Look a few squares ahead, so she does not walk in little steps.
	const FVector Next = Path.IsEmpty() ? Place : Path[FMath::Min(PathStep + 1, Path.Num() - 1)];
	const float Off = FRotator::NormalizeAxis((Next - Here).Rotation().Yaw - Mind->GetControlRotation().Yaw);
	FVector Eye;
	FRotator Turn;
	Mind->GetPlayerViewPoint(Eye, Turn);
	LookAt(Eye + FRotator(0, Turn.Yaw + Off, 0).Vector() * 1000, DeltaTime);
	Forward(FMath::Abs(Off) < 25);
	return false;
}

int32 UTBSPlaytest::Ordinary() const
{
	const ATBSCity* City = ATBSCity::Get(this);
	int32 Closest = INDEX_NONE;
	float Near = 1e9;
	const FVector2D Here = FVector2D(Hero->GetActorLocation()) / 100;
	for (int32 Site = 0; City && Site < City->Sites.Num(); ++Site)
	{
		const FTBSSite& One = City->Sites[Site];
		if (One.bOwn || !One.bLift || One.Floors.Num() < 4 || One.Ways.IsEmpty()) continue;
		const float Far = FVector2D::Distance(One.Ways[0].At, Here);
		if (Far < Near) { Near = Far; Closest = Site; }
	}
	return Closest;
}

ATBSEnemy* UTBSPlaytest::Nearest() const
{
	ATBSEnemy* Found = nullptr;
	for (ATBSEnemy* Enemy : Game->Enemies())
		if (Enemy && (!Found || Enemy->GetDistanceTo(Hero) < Found->GetDistanceTo(Hero))) Found = Enemy;
	return Found;
}

float UTBSPlaytest::HeadHeight(const ACharacter* Who)
{
	const USkeletalMeshComponent* Body = Who->GetMesh();
	const FName Head = Body->GetBoneIndex(TEXT("Head_M")) != INDEX_NONE ? FName(TEXT("Head_M")) : FName(TEXT("head"));
	// GetSimpleCollisionHalfHeight is zero once the capsule stops colliding, as it does when they die.
	const float Feet = Who->GetActorLocation().Z - Who->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return Body->GetBoneIndex(Head) == INDEX_NONE ? 999 : Body->GetBoneLocation(Head).Z - Feet;
}

void UTBSPlaytest::Shot(const TCHAR* Name)
{
	FScreenshotRequest::RequestScreenshot(FPaths::GetPath(Report) / (FString(bPad ? TEXT("pad_") : TEXT("keys_")) + Name + TEXT(".png")), true, false);
}

// ---------------------------------------------------------------- the script

void UTBSPlaytest::Check(const FString& What, bool bPassed, const FString& Detail)
{
	const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("check"), What);
	Row->SetBoolField(TEXT("passed"), bPassed);
	Row->SetStringField(TEXT("detail"), Detail);
	Results.Add(MakeShared<FJsonValueObject>(Row));
	Failed += !bPassed;
	UE_LOG(LogTemp, Display, TEXT("playtest: %s %s %s"), bPassed ? TEXT("ok  ") : TEXT("FAIL"), *What, *Detail);
}

void UTBSPlaytest::Write()
{
	const auto Add = [this](const TCHAR* Name, float Limit, TFunction<bool(float)> Run) { Steps.Add({ Name, Limit, MoveTemp(Run) }); };
	const auto Pick = [this](const FKey& Key, const FKey& Pad) { return bPad ? Pad : Key; };
	const FKey Accept = Pick(EKeys::Enter, EKeys::Gamepad_FaceButton_Bottom), Use = Pick(EKeys::E, EKeys::Gamepad_RightShoulder),
		Fire = Pick(EKeys::LeftMouseButton, EKeys::Gamepad_RightTrigger), Aim = Pick(EKeys::RightMouseButton, EKeys::Gamepad_LeftTrigger),
		Halt = Pick(EKeys::Escape, EKeys::Gamepad_Special_Right), Roam = Pick(EKeys::F, EKeys::Gamepad_Special_Left);

	Add(TEXT("the class page shows first"), 30, [this](float)
	{
		if (Inside < 8) return false;
		if (Stage++ == 0) { Shot(TEXT("0_classes")); return false; }
		return Game->State() == ETBSState::Choosing && !Game->CanLeaveClasses() && Inside > 9;
	});
	Add(TEXT("looking through all four classes"), 12, [this](float)
	{
		if (Stage % 40 == 0 && Stage < 160) Press(bPad ? EKeys::Gamepad_DPad_Right : EKeys::Right);
		if (Stage % 40 == 30) Shot(*FString::Printf(TEXT("0_class%d"), int32(Hero->Class())));
		return ++Stage > 170 && Hero->Class() == ETBSClass::Soldier;
	});
	Add(TEXT("taking the Soldier"), 5, [this, Accept](float)
	{
		if (Stage++ == 0) Press(Accept);
		return Game->State() == ETBSState::Ready && Hero->Class() == ETBSClass::Soldier && Hero->Weapon() == ETBSWeapon::Rifle;
	});
	Add(TEXT("the briefing shows"), 30, [this](float)
	{
		if (Inside < 3) return false;          // let textures and lighting settle for the picture
		if (Stage++ == 0) { Shot(TEXT("1_briefing")); Mark = Hero->GetActorLocation(); return false; }
		return Game->State() == ETBSState::Ready && Game->Enemies().Num() == 3 && Inside > 4;
	});
	Add(TEXT("accepting starts the contract"), 5, [this, Accept](float)
	{
		if (Stage++ == 0) Press(Accept);
		return Game->IsPlaying();
	});
	Add(TEXT("walking covers ground"), 6, [this](float)
	{
		if (Stage++ == 0) Mark = Hero->GetActorLocation();
		if (bPad) Stick(EKeys::Gamepad_LeftY, -1);
		else Hold(EKeys::S, true);
		return FVector::Dist2D(Mark, Hero->GetActorLocation()) > 250;
	});
	Add(TEXT("sprinting is faster and costs stamina"), 6, [this](float)
	{
		if (Stage++ == 0) Best = 0;
		if (bPad) { Stick(EKeys::Gamepad_LeftY, -1); Hold(EKeys::Gamepad_LeftThumbstick, true); }
		else { Hold(EKeys::S, true); Hold(EKeys::LeftShift, true); }
		Best = FMath::Max(Best, float(Hero->GetVelocity().Size2D()));
		return Best > 700 && Hero->Stamina.Value < 95;
	});
	Add(TEXT("jumping leaves the ground"), 4, [this](float)
	{
		if (Stage++ == 0) Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::SpaceBar);
		return Hero->GetCharacterMovement()->IsFalling();
	});
	Add(TEXT("the sights come up"), 4, [this, Aim](float)
	{
		Hold(Aim, true);
		if (Hero->Focus < 0.99f || !Hero->IsAiming()) return false;
		if (Stage++ == 0) Shot(TEXT("2_aiming"));
		return Stage > 3;
	});
	Add(TEXT("firing uses rounds"), 5, [this, Fire](float)
	{
		Hold(Fire, true);
		return Hero->Gun(ETBSWeapon::Rifle).Loaded <= 24;
	});
	Add(TEXT("reloading fills the magazine"), 6, [this](float)
	{
		if (Stage++ == 0) Press(bPad ? EKeys::Gamepad_FaceButton_Left : EKeys::R);
		const ATBSPlayer::FGun& Gun = Hero->Gun(ETBSWeapon::Rifle);
		return Gun.Loaded == Gun.Capacity && Gun.Reserve < 140;
	});
	Add(TEXT("switching draws the pistol"), 4, [this](float)
	{
		if (Stage++ == 0) Press(bPad ? EKeys::Gamepad_FaceButton_Top : EKeys::Two);
		return Hero->Weapon() == ETBSWeapon::Pistol;
	});
	Add(TEXT("holstering puts it away"), 4, [this](float)
	{
		if (Stage++ == 0) Press(bPad ? EKeys::Gamepad_FaceButton_Right : EKeys::H);
		return Hero->Weapon() == ETBSWeapon::None;
	});
	Add(TEXT("pausing stops the world"), 5, [this, Halt](float)
	{
		if (Stage++ == 0) { Press(Halt); return false; }
		return Game->State() == ETBSState::Paused && UGameplayStatics::IsGamePaused(this);
	});
	Add(TEXT("resuming starts it again"), 5, [this, Accept](float)
	{
		if (Stage++ == 0) Press(Accept);
		return Game->IsPlaying() && !UGameplayStatics::IsGamePaused(this);
	});
	const auto InTheAir = [this]
	{
		int32 Count = 0;
		for (TActorIterator<ATBSShot> It(GetWorld()); It; ++It) Count += IsValid(*It);
		return Count;
	};
	const FKey Page = bPad ? EKeys::Gamepad_RightThumbstick : EKeys::K, Leave = bPad ? EKeys::Gamepad_FaceButton_Right : EKeys::Escape;
	Add(TEXT("the class page holds the fight still"), 40, [this, InTheAir, Page](float)
	{
		if (Stage == 0)
		{
			if (!InTheAir()) return false;
			Flying = InTheAir();
			Hero->Stamina.Value = 40;
			Breath = Hero->Health;
			Press(Page);
			Inside = 0;
			Stage = 1;
			return false;
		}
		if (Inside > 1 && Stage++ == 1) Shot(TEXT("3_held"));
		return Inside > 1.5f && Game->State() == ETBSState::Choosing && InTheAir() == Flying && FMath::Abs(Hero->Stamina.Value - 40) < 1.5f && Hero->Health == Breath;
	});
	Add(TEXT("and leaving it goes on where it was"), 5, [this, InTheAir, Leave](float)
	{
		if (Stage++ == 0) Press(Leave);
		return Game->IsPlaying() && Hero->Class() == ETBSClass::Soldier && InTheAir() == Flying && !UGameplayStatics::IsGamePaused(this);
	});
	Add(TEXT("standing still loses the contract"), 150, [this](float) { return Game->State() == ETBSState::Lost && Hero->Health <= 0; });
	Add(TEXT("the enemies found a path"), 1, [this](float)
	{
		for (const ATBSEnemy* Enemy : Game->Enemies()) if (Enemy && Enemy->bHasPath) return true;
		return false;
	});
	Add(TEXT("the defeat screen shows"), 6, [this](float)
	{
		if (Inside > 2.5f && Stage++ == 0) Shot(TEXT("3_lost"));
		return Inside > 3;
	});
	Add(TEXT("she lies where she fell"), 0.5f, [this](float) { return HeadHeight(Hero) < 60 && HeadHeight(Hero) > -20; });
	Add(TEXT("retrying restores everyone"), 5, [this, Accept](float)
	{
		if (Stage++ == 0) Press(Accept);
		return Game->IsPlaying() && Hero->Health == ATBSPlayer::MaxHealth && Game->Enemies().Num() == 3 && Hero->Weapon() == ETBSWeapon::Rifle;
	});
	Add(TEXT("she stands up again"), 2, [this](float) { return HeadHeight(Hero) > 125 && HeadHeight(Hero) < 200; });
	Add(TEXT("standing still loses it again"), 150, [this](float) { return Game->State() == ETBSState::Lost && Inside > 2; });
	Add(TEXT("the class page stands her up"), 8, [this](float)
	{
		if (Stage++ == 0) Press(bPad ? EKeys::Gamepad_FaceButton_Top : EKeys::K);
		if (Stage == 40) Shot(TEXT("3_page"));
		return Stage > 60 && Game->State() == ETBSState::Choosing && HeadHeight(Hero) > 125 && HeadHeight(Hero) < 200;
	});
	Add(TEXT("closing it offers the contract afresh"), 5, [this, Leave](float)
	{
		if (Stage++ == 0) Press(Leave);
		return Game->State() == ETBSState::Ready && Hero->Health == ATBSPlayer::MaxHealth && Game->Enemies().Num() == 3;
	});
	Add(TEXT("and it can be accepted"), 5, [this, Accept](float)
	{
		if (Stage++ == 0) Press(Accept);
		return Game->IsPlaying();
	});
	Add(TEXT("shooting wins the contract"), 150, [this](float DeltaTime) { return Fight(DeltaTime, TEXT("4_fight")) && Game->State() == ETBSState::Next; });
	Add(TEXT("the second contract is offered"), 5, [this](float)
	{
		if (Stage++ == 0) Shot(TEXT("5_next"));
		return Inside > 1 && Game->Contract() == 1 && Game->Enemies().Num() == 4;
	});
	Add(TEXT("all three hostiles lie on the ground"), 0.5f, [this](float)
	{
		int32 Down = 0;
		for (TActorIterator<ATBSEnemy> It(GetWorld()); It; ++It)
		{
			const float Height = HeadHeight(*It);
			if (Stage < 3) UE_LOG(LogTemp, Display, TEXT("playtest: %s head at %.0f cm"), ATBSEnemy::Describe(It->Kind).Name, Height);
			++Stage;
			Down += Height < 75 && Height > -20;
		}
		return Down == 3;
	});
	Add(TEXT("the machines wait"), 5, [this, Accept](float)
	{
		if (Stage++ == 0) Press(Accept);
		return Game->IsPlaying() && Hero->Health == ATBSPlayer::MaxHealth && Game->Enemies().ContainsByPredicate([](const ATBSEnemy* One) { return One->Kind == ETBSEnemy::Drone; });
	});
	Add(TEXT("shooting wins the second contract"), 400, [this](float DeltaTime) { return Fight(DeltaTime, TEXT("5_machines")) && Game->State() == ETBSState::Won; });
	Add(TEXT("the victory screen shows"), 5, [this](float)
	{
		if (Stage++ == 0) Shot(TEXT("5_won"));
		return Inside > 1;
	});
	Add(TEXT("becoming the Medic"), 15, [this](float) { return ToClass(ETBSClass::Medic) && Hero->Weapon() == ETBSWeapon::Smg && Game->Contract() == 0; });
	Add(TEXT("the Medic takes a contract"), 5, [this, Accept](float)
	{
		if (Stage++ == 0) Press(Accept);
		return Game->IsPlaying() && Game->Enemies().Num() == 3;
	});
	Add(TEXT("the SMG fires fast"), 6, [this, Fire](float)
	{
		Hold(Fire, true);
		if (Stage++ == 12) Shot(TEXT("5_smg"));
		return Hero->Gun(ETBSWeapon::Smg).Loaded <= 20;
	});
	Add(TEXT("she gets hurt"), 60, [this](float) { return Hero->Health < 85; });
	Add(TEXT("First Aid heals"), 6, [this](float)
	{
		if (Stage++ == 0) { Mark.X = Hero->Powers->Mana(); Best = Hero->Health; Press(bPad ? EKeys::Gamepad_DPad_Down : EKeys::G); return false; }
		if (Stage == 8) Shot(TEXT("5_heal"));
		return Stage > 10 && Hero->Health > Best + 15 && Hero->Powers->Mana() < Mark.X - 15;
	});
	Add(TEXT("it must cool down"), 2, [this](float)
	{
		if (Stage == 25) Press(bPad ? EKeys::Gamepad_DPad_Down : EKeys::G);
		return ++Stage > 27 && !Hero->Powers->Notice().IsEmpty();
	});
	Add(TEXT("without a round left the Medic can start over"), 5, [this](float)
	{
		if (Stage++ == 0) Hero->Empty();
		return Game->State() == ETBSState::Empty;
	});
	Add(TEXT("becoming the Soldier again"), 15, [this](float) { return ToClass(ETBSClass::Soldier) && Hero->Weapon() == ETBSWeapon::Rifle; });
	Add(TEXT("free roam starts without hostiles"), 6, [this, Roam](float)
	{
		if (Stage++ == 0) Press(Roam);
		return Game->IsPlaying() && Game->IsRoaming() && Game->Enemies().IsEmpty() && Hero->Weapon() == ETBSWeapon::None;
	});
	const auto Strolling = [this](ATBSCitizen::EMood A, ATBSCitizen::EMood B)
	{
		int32 Count = 0;
		for (const ATBSCitizen* Who : UTBSCrowd::Get(this)->Everyone()) Count += Who && (Who->Mood == A || Who->Mood == B);
		return Count;
	};
	Add(TEXT("people walk about"), 15, [this, Strolling](float)
	{
		if (Inside > 5 && Stage++ == 0) Shot(TEXT("5_people"));
		return Inside > 6 && Strolling(ATBSCitizen::EMood::Walk, ATBSCitizen::EMood::Wait) >= 6;
	});
	Add(TEXT("standing where traffic can be seen"), 4, [this](float)
	{
		// Some cities start in a square with no street near it.
		if (Stage++ == 0)
		{
			Home = Hero->GetActorLocation();
			FVector Lights = Home;
			double Near = 1e12;
			for (const FTBSPole& Pole : ATBSCity::Get(this)->Streets.Poles)
				if (const double Far = FVector::Dist2D(Pole.At, Home); Far < Near) { Near = Far; Lights = Pole.At; }
			if (Near > 11000)
			{
				// On the pavement beside the pole: in the road she would hold up the cars herself.
				FVector Spot = Lights + FVector(0, 0, 100);
				for (int32 Turn = 0; Turn < 16; ++Turn)
				{
					const FVector Try = Lights + FRotator(0, Turn * 22.5, 0).Vector() * 200;
					FHitResult Ground;
					if (GetWorld()->LineTraceSingleByChannel(Ground, Try + FVector(0, 0, 150), Try - FVector(0, 0, 100), ECC_Visibility) && Ground.ImpactPoint.Z > 10 && Ground.ImpactPoint.Z < 25)
					{
						Spot = Ground.ImpactPoint + FVector(0, 0, 100);
						break;
					}
				}
				Hero->SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
			}
			else Home = FVector::ZeroVector;
		}
		return Inside > 1;
	});
	Add(TEXT("cars drive and stop at red lights"), 90, [this](float)
	{
		const UTBSTraffic* Cars = UTBSTraffic::Get(this);
		for (const UTBSTraffic::FCar& Car : Cars->Everyone())
		{
			if (!Car.Body.IsValid()) continue;
			if (Car.Speed > 400) Stage |= 1;
			if (Car.bAtLight && Car.Speed < 5) Stage |= 2;
		}
		return Stage == 3 && Inside > 8 && Cars->Offences() == 0;
	});
	Add(TEXT("a car stops for her"), 60, [this](float)
	{
		// A car that turned off or waits at a light proves nothing: go back and try another.
		if (Stage && Inside > 10)
		{
			Hero->SetActorLocation(Stood, false, nullptr, ETeleportType::TeleportPhysics);
			Stage = 0;
		}
		// She is put 16 m in front of a car on the move.
		for (const UTBSTraffic::FCar& Car : UTBSTraffic::Get(this)->Everyone())
		{
			if (!Car.Body.IsValid()) continue;
			if (Stage == 0 && Car.Id != Chosen && Car.Speed > 600 && FVector2D::Distance(Car.At, FVector2D(Hero->GetActorLocation())) < 9000)
			{
				Stood = Hero->GetActorLocation();
				Chosen = Car.Id;
				Hero->SetActorLocation(FVector(Car.At + Car.Heading * 1600, Stood.Z + 30), false, nullptr, ETeleportType::TeleportPhysics);
				Stage = 1;
				Inside = 0;
				return false;
			}
			if (Stage == 0 || Car.Id != Chosen) continue;
			const float Ahead = (FVector2D(Hero->GetActorLocation()) - Car.At) | Car.Heading;
			if (Stage++ == 60) Shot(TEXT("5_stopped"));
			// Stopped short of her for a second or more, and not for a light.
			return Inside > 3.5f && Car.Speed < 5 && !Car.bAtLight && Ahead > 270 && Ahead < 700;
		}
		return false;
	});
	Add(TEXT("stepping out of its way"), 1, [this](float)
	{
		Hero->SetActorLocation(Home.IsZero() ? Stood : Home, false, nullptr, ETeleportType::TeleportPhysics);
		return true;
	});
	Add(TEXT("the camera circles her"), 6, [this](float)
	{
		const FKey Circle = bPad ? EKeys::Gamepad_LeftShoulder : EKeys::C;
		if (Stage++ == 0) { Hold(Circle, true); Stood.X = Hero->GetActorRotation().Yaw; }
		Stick(bPad ? EKeys::Gamepad_RightX : EKeys::MouseX, bPad ? 1 : 25);
		FVector Eye;
		FRotator Turn;
		Mind->GetPlayerViewPoint(Eye, Turn);
		const bool bRound = FMath::Abs(FRotator::NormalizeAxis(Turn.Yaw - Hero->GetActorRotation().Yaw)) > 120;
		if (bRound) { Shot(TEXT("5_circle")); Hold(Circle, false); Stick(bPad ? EKeys::Gamepad_RightX : EKeys::MouseX, 0); }
		// She keeps facing the way she did.
		return bRound && FMath::Abs(FRotator::NormalizeAxis(Hero->GetActorRotation().Yaw - Stood.X)) < 1;
	});
	Add(TEXT("walking up to someone"), 60, [this](float DeltaTime)
	{
		const ATBSCitizen* Closest = nullptr;
		for (const ATBSCitizen* Who : UTBSCrowd::Get(this)->Everyone())
			if (Who->Mood != ATBSCitizen::EMood::Away && (!Closest || Who->GetDistanceTo(Hero) < Closest->GetDistanceTo(Hero))) Closest = Who;
		if (!Closest || !WalkTo(Closest->GetActorLocation(), DeltaTime, 420)) return false;
		return Stage > 0 || LookAt(Closest->GetActorLocation(), DeltaTime) < 6;
	});
	Add(TEXT("someone is there"), 3, [this](float)
	{
		if (Stage++ == 0) Shot(TEXT("5_someone"));
		return Inside > 0.4f;
	});
	Add(TEXT("a shot scatters the crowd"), 10, [this, Strolling, Fire](float)
	{
		if (Stage++ == 0) Press(bPad ? EKeys::Gamepad_FaceButton_Right : EKeys::H);
		Hold(Fire, Stage > 20 && Stage < 40);
		if (Stage == 60) Shot(TEXT("5_panic"));
		return Stage > 62 && Strolling(ATBSCitizen::EMood::Flee, ATBSCitizen::EMood::Hide) >= 1;
	});
	const FKey Plan = Pick(EKeys::Tab, EKeys::Gamepad_Special_Left), Setup = Pick(EKeys::O, EKeys::Gamepad_FaceButton_Left);
	Add(TEXT("no car has jumped"), 1, [this](float) { return UTBSTraffic::Get(this)->Leaps() == 0; });
	Add(TEXT("the district map opens and moves"), 8, [this, Plan](float)
	{
		if (Stage++ == 0) { Press(Plan); return false; }
		if (Mind->Page() != ETBSPage::Map) return false;
		if (Stage < 5) Middle = Mind->MapMiddle();
		if (Stage == 10) Shot(TEXT("5_map"));
		Hold(bPad ? EKeys::Gamepad_DPad_Right : EKeys::D, Stage > 15);
		return FVector2D::Distance(Middle, Mind->MapMiddle()) > 3000 && UGameplayStatics::IsGamePaused(this);
	});
	Add(TEXT("the map closes"), 4, [this, Plan](float)
	{
		if (Stage++ == 0) Press(Plan);
		return Mind->Page() == ETBSPage::None && !UGameplayStatics::IsGamePaused(this);
	});
	Add(TEXT("the options change the mouse speed"), 8, [this, Halt, Setup](float)
	{
		if (Stage == 0 && bPad) Press(Halt);
		if (Stage == 10) Press(Setup);
		if (Stage == 20) { Best = FTBSSettings::Get().Mouse; Press(bPad ? EKeys::Gamepad_DPad_Right : EKeys::Right); }
		if (Stage == 30) Shot(TEXT("5_options"));
		if (Stage == 30 && FTBSSettings::Get().Mouse != int32(Best) + 5) Best = -1;
		if (Stage == 40) Press(bPad ? EKeys::Gamepad_DPad_Left : EKeys::Left);
		return ++Stage > 50 && Mind->Page() == ETBSPage::Options && FTBSSettings::Get().Mouse == int32(Best);
	});
	Add(TEXT("the options close"), 5, [this, Setup, Halt](float)
	{
		if (Stage == 0) Press(Setup);
		if (Stage == 10 && bPad) Press(Halt);
		return ++Stage > 20 && Mind->Page() == ETBSPage::None && Game->IsPlaying();
	});
	if (!bPad) Add(TEXT("M mutes and unmutes"), 4, [this](float)
	{
		if (Stage == 0) { Best = FTBSSettings::Get().bSound; Press(EKeys::M); }
		if (Stage == 10 && FTBSSettings::Get().bSound == (Best > 0)) Best = -1;
		if (Stage == 10) Press(EKeys::M);
		return ++Stage > 20 && FTBSSettings::Get().bSound == (Best > 0) && Best >= 0;
	});
	Add(TEXT("the real buildings around her are here"), 10, [this](float)
	{
		// Everything within 245 m must have streamed in, as in the browser game.
		const ATBSCity* Town = ATBSCity::Get(this);
		const FVector2D Here = FVector2D(Hero->GetActorLocation()) / 100;
		int32 Near = 0, Missing = 0;
		for (int32 Site = 0; Site < Town->Sites.Num(); ++Site)
		{
			if (Town->Sites[Site].Distance(Here) > 245) continue;
			++Near;
			Missing += !UTBSInteriors::Get(this)->Building(Site);
		}
		// Only the Louvre and a few others stand that near the start in Paris.
		return Near > 5 && Missing == 0;
	});

	struct FStop { const TCHAR* Name; const TCHAR* Title; };
	const auto Door = [this](const TCHAR* Title) -> ATBSDoor*
	{
		for (TActorIterator<ATBSDoor> It(GetWorld()); It; ++It) if (It->Title.Contains(Title)) return *It;
		return nullptr;
	};
	const auto Visit = [this, Add, Door, Use](const TCHAR* Title, const TCHAR* Picture)
	{
		Add(*FString::Printf(TEXT("walking to %s"), Title), 120, [this, Door, Title](float DeltaTime)
		{
			const ATBSDoor* To = Door(Title);
			return To && WalkTo(To->GetActorLocation() + To->GetActorForwardVector() * 190, DeltaTime);
		});
		Add(*FString::Printf(TEXT("the door of %s opens"), Title), 6, [this, Door, Title, Use](float)
		{
			if (Stage++ == 0) Press(Use);
			const ATBSDoor* To = Door(Title);
			return To && To->Progress() >= 1;
		});
		Add(*FString::Printf(TEXT("walking into %s"), Title), 20, [this, Door, Title](float DeltaTime)
		{
			const ATBSDoor* To = Door(Title);
			return To && WalkTo(To->GetActorLocation() - To->GetActorForwardVector() * 330, DeltaTime);
		});
		Add(*FString::Printf(TEXT("looking round %s"), Title), 8, [this, Picture](float)
		{
			LetGo();
			if (Inside > 2.5f && Stage++ == 0) Shot(Picture);
			return Inside > 3.2f;
		});
	};
	// The lift of a building: Century Square's was furnished by hand, the others by the game.
	const auto Lift = [this](bool bOwn) -> ATBSLift*
	{
		if (!bOwn) return UTBSInteriors::Get(this)->LiftOf(House);
		for (TActorIterator<ATBSLift> It(GetWorld()); It; ++It) if (It->Office) return *It;
		return nullptr;
	};
	const auto Ride = [this, Add, Lift, Use, Accept](bool bOwn, int32 Target, const TCHAR* List, const TCHAR* Arrived)
	{
		const FString Where = bOwn ? TEXT("Century Square: ") : TEXT("ordinary building: ");
		const auto Go = [this, bOwn](const FVector& Place, float DeltaTime, float Near) { return bOwn ? WalkTo(Place, DeltaTime, Near) : WalkInside(Place, DeltaTime, Near); };
		Add(*(Where + TEXT("walking to the lift")), 40, [this, Lift, bOwn, Go](float DeltaTime)
		{
			const ATBSLift* To = Lift(bOwn);
			return To && Go(To->GetActorLocation() + To->GetActorForwardVector() * 250, DeltaTime, 50);
		});
		Add(*(Where + TEXT("the lift doors open")), 8, [this, Lift, bOwn, Use](float)
		{
			if (Stage++ == 0) Press(Use);
			return Lift(bOwn) && Lift(bOwn)->DoorProgress() >= 1;
		});
		Add(*(Where + TEXT("stepping into the lift")), 12, [this, Lift, bOwn, Go](float DeltaTime)
		{
			const ATBSLift* To = Lift(bOwn);
			return To && Go(To->GetActorLocation(), DeltaTime, 45) && To->Holds(Hero->GetActorLocation());
		});
		Add(*(Where + TEXT("the floor list opens")), 5, [this, Use](float)
		{
			LetGo();
			if (Stage++ == 0) Press(Use);
			return Mind->Panel() != nullptr;
		});
		Add(*FString::Printf(TEXT("%schoosing floor %d"), *Where, Target + 1), 8, [this, Target, List](float)
		{
			static const FKey Digits[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
			if (bPad)
			{
				Hold(EKeys::Gamepad_DPad_Up, Mind->Choice() < Target);
				Hold(EKeys::Gamepad_DPad_Down, Mind->Choice() > Target);
			}
			else if (Stage == 0) Press(Digits[Target >= 9 ? (Target + 1) / 10 : Target + 1]);
			else if (Stage == 4 && Target >= 9) Press(Digits[(Target + 1) % 10]);
			if (++Stage < 8 || Mind->Choice() != Target) return false;
			if (Pulse <= 0) { Pulse = 1; Shot(List); return false; }
			return Stage > 14;
		});
		Add(*(Where + TEXT("the lift climbs and carries her")), 30, [this, Lift, bOwn, Accept, Target](float)
		{
			if (Stage++ == 0) { Press(Accept); return false; }
			const ATBSLift* Up = Lift(bOwn);
			return Up && !Up->IsMoving() && Up->Floor() == Target && Up->DoorProgress() >= 1
				&& FMath::Abs(Hero->GetActorLocation().Z - Up->Floors[Target] - 89) < 25;
		});
		Add(*(Where + TEXT("walking out of the lift")), 15, [this, Lift, bOwn, Go](float DeltaTime)
		{
			const ATBSLift* Up = Lift(bOwn);
			return Up && Go(Up->GetActorLocation() + Up->GetActorForwardVector() * (bOwn ? 560 : 270), DeltaTime, 60);
		});
		Add(*(Where + TEXT("looking round upstairs")), 10, [this, Lift, bOwn, Arrived](float DeltaTime)
		{
			const ATBSLift* Up = Lift(bOwn);
			if (Inside < 1.5f) LookAt(Hero->GetActorLocation() + Up->GetActorForwardVector() * 3000 + FVector(0, 0, -300), DeltaTime);
			else LetGo();
			if (Inside > 5 && Stage++ == 0) Shot(Arrived);
			return Inside > 6;
		});
		Add(*(Where + TEXT("the floor holds her")), 2, [this, Lift, bOwn, Target](float)
		{
			return FMath::Abs(Hero->GetActorLocation().Z - Lift(bOwn)->Floors[Target] - 89) < 12;
		});
	};

	const ATBSCity* City = ATBSCity::Get(this);
	const bool bSeeded = City && City->bSeeded;
	if (!bSeeded && City && City->Id == TEXT("seattle"))
	{
		Visit(TEXT("Urban Outfitters"), TEXT("6_shop"));
		Add(TEXT("walking back out"), 25, [this, Door](float DeltaTime)
		{
			const ATBSDoor* To = Door(TEXT("Urban Outfitters"));
			return To && WalkTo(To->GetActorLocation() + To->GetActorForwardVector() * 190, DeltaTime);
		});
		Visit(TEXT("Century Square"), TEXT("7_lobby"));
		Ride(true, 23, TEXT("8_floors"), TEXT("9_office"));
		Add(TEXT("a new contract puts her back in the street"), 6, [this, Halt, Roam](float)
		{
			if (Stage == 0) Press(Halt);
			else if (Stage == 10 || Stage == 20) Press(Roam);
			return ++Stage > 40 && Game->IsPlaying() && Game->IsRoaming() && Hero->GetActorLocation().Z < 300;
		});
	}
	const auto Way = [this]() -> const FTBSWay& { return ATBSCity::Get(this)->Sites[House].Ways[0]; };
	const auto Before = [this, Way](float Metres) { return FVector((Way().At + Way().Out * Metres) * 100, Hero->GetActorLocation().Z); };
	Add(TEXT("walking to an ordinary building"), 150, [this, Before](float DeltaTime)
	{
		if (Stage++ == 0 && (House = Ordinary()) != INDEX_NONE)
		{
			// The Louvre's wings stand round the start in Paris, and the way out is longer than the paths reach.
			const UNavigationPath* Known = UNavigationSystemV1::FindPathToLocationSynchronously(this, Hero->GetActorLocation(), Before(1.9f), Hero);
			if (!Known || !Known->IsValid() || Known->IsPartial())
				Hero->SetActorLocation(Before(7) + FVector(0, 0, 30), false, nullptr, ETeleportType::TeleportPhysics);
		}
		return House != INDEX_NONE && WalkTo(Before(1.9f), DeltaTime);
	});
	Add(TEXT("its door opens"), 8, [this, Use](float)
	{
		if (Stage++ == 0) Press(Use);
		const ATBSDoor* To = UTBSInteriors::Get(this)->StreetDoor(House);
		return To && To->Progress() >= 1;
	});
	Add(TEXT("its ground floor is furnished"), 3, [this](float) { return UTBSInteriors::Get(this)->IsFurnished(House, 0); });
	Add(TEXT("walking into it"), 15, [this, Before](float DeltaTime) { return WalkTo(Before(-2.2f), DeltaTime) && UTBSInteriors::Get(this)->Site() == House; });
	Add(TEXT("looking round it"), 8, [this](float)
	{
		LetGo();
		if (Inside > 2.5f && Stage++ == 0) Shot(TEXT("a_building"));
		return Inside > 3.2f;
	});
	if (bSeeded)
	{
		const auto Stair = [this](float Along) { return FVector(ATBSCity::Get(this)->Sites[House].ToWorld(FVector2D(-3, Along)) * 100, Hero->GetActorLocation().Z); };
		Add(TEXT("walking to the stairs"), 40, [this, Stair](float DeltaTime) { return WalkInside(Stair(-5.7f), DeltaTime, 35); });
		Add(TEXT("halfway up"), 15, [this, Stair](float DeltaTime)
		{
			if (!WalkTo(Stair(0), DeltaTime, 60)) return false;
			LetGo();
			if (Stage++ == 0) Shot(TEXT("b_stairs"));
			return Inside > 4;
		});
		Add(TEXT("both storeys are there on the stairs"), 1, [this](float)
		{
			const UTBSInteriors* Rooms = UTBSInteriors::Get(this);
			return Rooms->IsFurnished(House, 0) && Rooms->IsFurnished(House + (1 << 16), 1);
		});
		Add(TEXT("climbing to the next floor"), 15, [this, Stair](float DeltaTime)
		{
			return WalkTo(Stair(6), DeltaTime, 45) && FMath::Abs(Hero->GetActorLocation().Z - ATBSCity::Get(this)->Sites[House].Floors[1] * 100 - 90) < 15
				&& UTBSInteriors::Get(this)->Floor() == 1;
		});
	}
	// From an upper floor the lift must first be called, so seeded cities ride down.
	Ride(false, bSeeded ? 0 : 2, TEXT("c_floors"), TEXT("d_upstairs"));
	if (bSeeded) return;
	Add(TEXT("back to the briefing"), 5, [this, Halt, Roam](float)
	{
		if (Stage == 0) Press(Halt);
		else if (Stage == 10) Press(Roam);
		return ++Stage > 20 && Game->State() == ETBSState::Ready;
	});
	// From Seattle through the made-up districts and round to Seattle again. From any other city to the next.
	Tour.Reset();
	const int32 Now = int32(City->Place() - ATBSCity::Places().GetData());
	if (Now) Tour = { Now + 1 };
	else Tour = { ATBSController::Classic(), ATBSController::Seeded(), 0 };
	WriteTravel(0);
}

bool UTBSPlaytest::ToClass(ETBSClass Class)
{
	if (Game->State() == ETBSState::Ready && Hero->Class() == Class && Stage > 0) return true;
	if (Stage++ % 15) return false;
	if (Game->State() != ETBSState::Choosing) Press(bPad ? (Game->IsPlaying() ? EKeys::Gamepad_RightThumbstick : EKeys::Gamepad_FaceButton_Top) : EKeys::K);
	else if (!bPad)
	{
		static const FKey Digits[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
		Press(Digits[int32(Class)]);
	}
	else Press(Hero->Class() == Class ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Gamepad_DPad_Right);
	return false;
}

bool UTBSPlaytest::Fight(float DeltaTime, const TCHAR* Picture)
{
	const FKey Fire = bPad ? EKeys::Gamepad_RightTrigger : EKeys::LeftMouseButton, Aim = bPad ? EKeys::Gamepad_LeftTrigger : EKeys::RightMouseButton;
	if (Game->State() == ETBSState::Next || Game->State() == ETBSState::Won) return true;
	if (!Game->IsPlaying())
	{
		// Beaten. Take it again, a few times at most.
		LetGo();
		if (Retries >= 3) return false;
		Pulse += DeltaTime;
		if (Pulse < 1.5f) return false;
		Pulse = 0;
		++Retries;
		UE_LOG(LogTemp, Display, TEXT("playtest: beaten, retry %d"), Retries);
		Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter);
		return false;
	}
	ATBSEnemy* Enemy = Nearest();
	Hold(Aim, Enemy != nullptr);
	if (!Enemy) { Hold(Fire, false); return false; }
	const float Off = LookAt(Enemy->GetActorLocation() + FVector(0, 0, Enemy->Kind == ETBSEnemy::Drone ? 0 : 25), DeltaTime);
	Hold(Fire, Off < 2.2f && Hero->Focus > 0.9f);
	// Side to side, as anyone would who is being shot at.
	const bool bLeft = FMath::Fmod(Inside, 2.4f) < 1.2f, bDodge = Enemy->IsMachine();
	if (bPad) Stick(EKeys::Gamepad_LeftX, bDodge ? (bLeft ? -1 : 1) : 0);
	else { Hold(EKeys::A, bDodge && bLeft); Hold(EKeys::D, bDodge && !bLeft); }
	if (Hero->Hit > 0 && Stage++ == 0) Shot(Picture);
	return false;
}

void UTBSPlaytest::WriteEffects()
{
	bLoose = true;
	Steps.Add({ TEXT("becoming the Soldier"), 20, [this](float) { return Inside > 5 && ToClass(ETBSClass::Soldier); } });
	Steps.Add({ TEXT("free roam"), 20, [this](float)
	{
		if (Stage++ == 0) Press(EKeys::F);
		return Game->IsPlaying() && Inside > 1;
	} });
	TArray<FName> Names;
	ATBSCity::Get(this)->Effects.GetKeys(Names);
	Names.Sort(FNameLexicalLess());
	for (const FName Name : Names)
		Steps.Add({ Name.ToString(), 5, [this, Name](float)
		{
			if (Stage++ == 0)
			{
				const FVector Way = FRotator(0, Hero->ViewTurn().Yaw + 12, 0).Vector();
				const bool bFlat = Name.ToString().StartsWith(TEXT("bolt_")) || Name.ToString().StartsWith(TEXT("shield_"));
				ATBSCity::Get(this)->Effect(Name, Hero->GetFeet() + Way * 600 + FVector(0, 0, bFlat ? 100 : 20), bFlat ? FRotator(0, Hero->ViewTurn().Yaw + 90, 0) : FRotator::ZeroRotator);
				Pulse = 0;
			}
			if (Inside >= 0.12f && Pulse < 1) { Pulse = 1; Shot(*(TEXT("e_") + Name.ToString() + TEXT("_a"))); }
			if (Inside >= 0.6f && Pulse < 2) { Pulse = 2; Shot(*(TEXT("e_") + Name.ToString() + TEXT("_b"))); }
			return Inside > 1.3f;
		} });
}

void UTBSPlaytest::WritePowers()
{
	const auto Add = [this](const FString& Name, float Limit, TFunction<bool(float)> Run) { Steps.Add({ Name, Limit, MoveTemp(Run) }); };
	bLoose = true;
	Add(TEXT("the city settles"), 20, [this](float) { return Inside > 7; });
	for (const ETBSClass Class : { ETBSClass::Mage, ETBSClass::Martial, ETBSClass::Medic })
	{
		const FTBSClass& Who = UTBSPowers::Describe(Class);
		Add(FString::Printf(TEXT("becoming the %s"), Who.Title), 15, [this, Class](float) { return ToClass(Class); });
		for (int32 One = 0; One < Who.Powers.Num(); ++One)
			Add(FString::Printf(TEXT("%s: %s"), Who.Title, Who.Powers[One].Name), 30, [this, Class, One](float DeltaTime)
		{
			using enum ETBSPower;
			UTBSPowers& Mine = *Hero->Powers;
			const FTBSPower& Is = Mine.List()[One];
			Hero->bCannotDie = true;
			if (Stage == 0) bCast = false;
			++Stage;
			if (!Game->IsPlaying())
			{
				LetGo();
				if (int32(Inside / 0.4f) != int32((Inside - DeltaTime) / 0.4f)) Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter);
				return bCast;          // it won the contract
			}
			const auto Health = [this]
			{
				float All = 0;
				for (const ATBSEnemy* Enemy : Game->Enemies()) if (Enemy) All += Enemy->Health;
				return All;
			};
			if (!bCast)
			{
				if (Mine.Chosen() != One)
				{
					if (Stage % 4 == 1) Press(bPad ? EKeys::Gamepad_DPad_Right : EKeys::X);
					return false;
				}
				if (Game->IsClear()) return false;
				ATBSEnemy* Enemy = Nearest();
				if (!Enemy) return false;
				const bool bBodies = Is.Kind == Raise || Is.Kind == Corpse;
				if (bBodies && Game->Fallen().IsEmpty()) { Enemy->TakeHit(1000, Enemy->GetActorLocation(), FVector::ForwardVector); return false; }
				if (Is.Kind == Sedate && Enemy->IsMachine()) return false;
				const float Off = LookAt(Enemy->GetActorLocation(), DeltaTime), Far = Enemy->GetDistanceTo(Hero) / 100;
				const float Reach = Is.Kind == Chi ? (Is.Cost > 0 ? 3.4f : 1.5f) : Is.Kind == Nova ? 4 : Is.Kind == Dash ? 6 : 16;
				const bool bAims = Is.Power > 0 || Is.Kind == Curse || Is.Kind == Sedate;
				Forward(bAims && Far > Reach && Off < 20);
				if (bAims && (Far > Reach || Off > 4)) return false;
				Forward(false);
				if (Is.Kind == Heal || Is.Kind == Regen) Hero->Heal(-60);
				// Nothing an earlier power left behind may take the credit.
				Mine.Reset(Class);
				Mark = Hero->GetActorLocation();
				Sum = Is.Kind == Corpse ? Game->Fallen().Num() : Health();
				Best = Hero->Health;
				Pulse = 0;
				bCast = true;
				Stage = 1;
				Press(bPad ? EKeys::Gamepad_DPad_Down : EKeys::G);
				return false;
			}
			Pulse += DeltaTime;
			if (Stage == 4 && !Mine.IsCasting()) { UE_LOG(LogTemp, Display, TEXT("playtest: %s was not cast: %s"), Is.Name, *Mine.Notice()); Inside = 1000; return false; }
			const float Moment = Is.Kind == Meteors ? 1.2f : 0.32f;
			if (Pulse >= Moment && Pulse - DeltaTime < Moment) Shot(*FString::Printf(TEXT("p_%s_%02d"), UTBSPowers::Describe(Class).Id, One));
			if (Pulse < 0.7f) return false;
			// Traffic and moving targets get in the way of a real shot too, so try again now and then.
			if (Pulse > (Is.Kind == Meteors ? 6 : 4)) { bCast = false; Stage = 1; return false; }
			switch (Is.Kind)
			{
			case Heal: return Hero->Health > Best + 30;
			case Regen: return Hero->Health > Best + 4;
			case Sedate: return Game->Enemies().ContainsByPredicate([](const ATBSEnemy* Enemy) { return Enemy && Enemy->IsSedated(); });
			case Curse: return Game->Enemies().ContainsByPredicate([](const ATBSEnemy* Enemy) { return Enemy && Enemy->IsFrail(); });
			case Skin: return FMath::IsNearlyEqual(Mine.Incoming(10, nullptr, 100), Class == ETBSClass::Mage ? 6.f : 9.f, 0.01f);
			case Rune: return FMath::IsNearlyEqual(Mine.Incoming(10, nullptr, 100), 5.f, 0.01f);
			case Ward: case Dispel: case Mirror: case Reflect: case Recharge: case Sanctum: return Mine.Incoming(10, nullptr, 100) == 0;
			case Pact:
			{
				// A last blow, for once with nothing to protect her but the power.
				Hero->Heal(5 - Hero->Health);
				Hero->bCannotDie = false;
				Hero->Damage(10, nullptr);
				const bool bSaved = FMath::IsNearlyEqual(Hero->Health, 48.f, 0.01f);
				Hero->Damage(10, nullptr);
				const bool bOnce = FMath::IsNearlyEqual(Hero->Health, 38.f, 0.01f);
				Hero->bCannotDie = true;
				return bSaved && bOnce;
			}
			case Veil: case Parry: return Mine.IsActive(Is.Kind);
			case Corpse: return Game->Fallen().Num() < Sum;
			case Water: return Hero->GetCapsuleComponent()->GetCollisionResponseToChannel(TBSWater) == ECR_Ignore;
			case Leap: case Flash: case Roll: case Teleport: return FVector::Dist2D(Mark, Hero->GetActorLocation()) > 180;
			case Knight: case Raise:
			{
				for (TActorIterator<ATBSEnemy> It(GetWorld()); It; ++It) if (It->bFriend) return true;
				return false;
			}
			default: return Health() < Sum - 0.01f;
			}
		});
	}
}

void UTBSPlaytest::WriteTravel(int32 Leg)
{
	const auto Add = [this](const FString& Name, float Limit, TFunction<bool(float)> Run) { Steps.Add({ Name, Limit, MoveTemp(Run) }); };
	const auto Name = [](int32 Which) { return Which < ATBSController::Classic() ? FString(ATBSCity::Places()[Which].Name) : FString(Which == ATBSController::Classic() ? TEXT("the classic district") : TEXT("a seeded city")); };
	if (Leg > 0) Add(FString::Printf(TEXT("%s stands"), *Name(Tour[Leg - 1])), 60, [this, Leg](float)
	{
		if (Inside < 6) return false;
		if (Stage++ == 0) Shot(*FString::Printf(TEXT("e_city%d"), Leg));
		const ATBSCity* City = ATBSCity::Get(this);
		const FVector Here = Hero->GetActorLocation();
		if (!City || City->Sites.Num() < 100 || Here.Z < 50 || Here.Z > 200 || Game->Enemies().Num() != 3) return false;
		const int32 At = Tour[Leg - 1];
		if (At < ATBSController::Classic()) return City->Place() == &ATBSCity::Places()[At];
		return City->bSeeded && (At == ATBSController::Classic() ? Mind->Seed() == TEXT("classic") : bPad ? Mind->Seed().Len() > 3 && Mind->Seed() != TEXT("classic") : Mind->Seed() == TBSSeed::Normalize(Typed));
	});
	if (Leg == Tour.Num()) return;
	const int32 Want = Tour[Leg];
	Add(FString::Printf(TEXT("choosing %s"), *Name(Want)), 12, [this, Want](float)
	{
		// To the right until it is there.
		if (Mind->City() != Want) { if (++Pulse >= 4) { Pulse = 0; Press(bPad ? EKeys::Gamepad_DPad_Right : EKeys::Right); } return false; }
		if (Want == ATBSController::Seeded() && !bPad)
		{
			// Type over the suggested seed in the box, letter by letter.
			FSlateApplication& Slate = FSlateApplication::Get();
			const int32 Letter = Stage - 20, Length = FCString::Strlen(Typed);
			if (Stage == 8) Press(EKeys::T);
			else if (Letter >= 0 && Letter < Length) Slate.ProcessKeyCharEvent(FCharacterEvent(Typed[Letter], FModifierKeysState(), 0, false));
			else if (Letter == Length + 2) Slate.ProcessKeyDownEvent(FKeyEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0));
		}
		else if (Want == ATBSController::Seeded() && Stage == 8) Press(EKeys::Gamepad_RightShoulder);
		if (Stage == 50) Shot(*FString::Printf(TEXT("e_choice%d"), Want));
		return ++Stage > 60 && !Mind->IsTyping() && Mind->City() == Want && Mind->IsLeaving();
	});
	Add(FString::Printf(TEXT("travelling to %s"), *Name(Want)), 90, [this, Leg](float)
	{
		if (Stage++ > 0) return false;
		Carried = Results;
		StepsBefore += Steps.Num() - 1;
		Travelled = Leg + 1;
		Press(bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter);
		return false;
	});
}

void UTBSPlaytest::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (bDone) return;
	if (!Travel.IsEmpty())
	{
		bDone = true;
		UGameplayStatics::OpenLevel(this, FName(*(TEXT("/Game/TBS/Maps/") + Travel)));
		return;
	}
	Mind = Cast<ATBSController>(GetWorld()->GetFirstPlayerController());
	Hero = Mind ? Cast<ATBSPlayer>(Mind->GetPawn()) : nullptr;
	Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	if (!Hero || !Game) return;
	// A press lasts one frame.
	const TArray<FKey> Let = MoveTemp(Releases);
	Releases.Reset();
	for (const FKey& Key : Let) Hold(Key, false);

	if (Index >= Steps.Num())
	{
		Finish();
		return;
	}
	FStep& Step = Steps[Index];
	const float Real = FMath::Min(DeltaTime > 0 ? DeltaTime : 0.033f, 0.1f);
	Inside += Real;
	const bool bPassed = Step.Run(Real);
	if (!bPassed && Inside < Step.Limit) return;
	const FVector Here = Hero->GetActorLocation();
	Check(Step.Name, bPassed, FString::Printf(TEXT("%.1f s, at %.1f %.1f %.1f, health %.0f, %d hostiles"), Inside, Here.X / 100, Here.Y / 100, Here.Z / 100,
		Hero->Health, Game->Enemies().Num()));
	LetGo();
	++Index;
	Inside = Pulse = 0;
	Stage = 0;
	PathAge = 99;
	// A later step cannot mean much after a failure, and must not hang the run.
	if (!bPassed && !bLoose) Finish();
}

void UTBSPlaytest::Finish()
{
	bDone = true;
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("input"), bPad ? TEXT("pad") : TEXT("keys"));
	Root->SetNumberField(TEXT("steps"), StepsBefore + Steps.Num());
	Root->SetNumberField(TEXT("ran"), Results.Num());
	Root->SetBoolField(TEXT("passed"), Failed == 0 && Results.Num() == StepsBefore + Steps.Num());
	Root->SetArrayField(TEXT("results"), Results);
	FString Text;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
	const bool bSaved = FFileHelper::SaveStringToFile(Text, *Report);
	FPlatformMisc::RequestExitWithStatus(false, bSaved && Failed == 0 ? 0 : 1);
}
