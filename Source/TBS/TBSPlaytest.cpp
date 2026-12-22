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
#include "TBSDoors.h"
#include "TBSEnemy.h"
#include "TBSGame.h"
#include "TBSInteriors.h"
#include "TBSPlayer.h"
#include "TBSSeedPlan.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealClient.h"

namespace
{
	// What outlives a change of map.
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
	Write();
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

	Add(TEXT("the briefing shows"), 30, [this](float)
	{
		if (Inside < 8) return false;          // let textures and lighting settle for the picture
		if (Stage++ == 0) { Shot(TEXT("1_briefing")); Mark = Hero->GetActorLocation(); return false; }
		return Game->State() == ETBSState::Ready && Game->Enemies().Num() == 3 && Inside > 9;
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
	Add(TEXT("shooting wins the contract"), 120, [this, Fire, Aim](float DeltaTime)
	{
		if (Game->State() == ETBSState::Won) return true;
		ATBSEnemy* Enemy = Game->IsPlaying() ? Nearest() : nullptr;
		Hold(Aim, Enemy != nullptr);
		if (!Enemy) { Hold(Fire, false); return false; }
		const float Off = LookAt(Enemy->GetActorLocation() + FVector(0, 0, 25), DeltaTime);
		Hold(Fire, Off < 2.2f && Hero->Focus > 0.9f);
		if (Hero->Hit > 0 && Stage++ == 0) Shot(TEXT("4_fight"));
		return false;
	});
	Add(TEXT("the victory screen shows"), 5, [this](float)
	{
		if (Stage++ == 0) Shot(TEXT("5_won"));
		return Inside > 1;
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
	Add(TEXT("free roam starts without hostiles"), 6, [this, Roam](float)
	{
		if (Stage++ == 0) Press(Roam);
		return Game->IsPlaying() && Game->IsRoaming() && Game->Enemies().IsEmpty();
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
	if (!bSeeded)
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
	Add(TEXT("walking to an ordinary building"), 120, [this, Before](float DeltaTime)
	{
		if (Stage++ == 0) House = Ordinary();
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
	WriteTravel(0);
}

void UTBSPlaytest::WriteTravel(int32 Leg)
{
	const auto Add = [this](const FString& Name, float Limit, TFunction<bool(float)> Run) { Steps.Add({ Name, Limit, MoveTemp(Run) }); };
	static const TCHAR* const Names[] = { TEXT("Seattle"), TEXT("the classic district"), TEXT("a seeded city"), TEXT("Seattle") };
	if (Leg > 0) Add(FString::Printf(TEXT("%s stands"), Names[Leg]), 60, [this, Leg](float)
	{
		if (Inside < 6) return false;
		if (Stage++ == 0) Shot(*FString::Printf(TEXT("e_city%d"), Leg));
		const ATBSCity* City = ATBSCity::Get(this);
		const FVector Here = Hero->GetActorLocation();
		if (!City || City->Sites.Num() < 100 || Here.Z < 50 || Here.Z > 200 || Game->Enemies().Num() != 3) return false;
		if (Leg == 3) return City->bMapped && !City->bSeeded;
		return City->bSeeded && (Leg == 1 ? Mind->Seed() == TEXT("classic") : bPad ? Mind->Seed().Len() > 3 && Mind->Seed() != TEXT("classic") : Mind->Seed() == TBSSeed::Normalize(Typed));
	});
	if (Leg == 3) return;
	const int32 Want = (Leg + 1) % 3;
	Add(FString::Printf(TEXT("choosing %s"), Names[Leg + 1]), 10, [this, Want](float)
	{
		if (Stage == 0) Press(bPad ? EKeys::Gamepad_DPad_Right : EKeys::Right);
		if (Want == 2 && !bPad)
		{
			// Type over the suggested seed in the box, letter by letter.
			FSlateApplication& Slate = FSlateApplication::Get();
			const int32 Letter = Stage - 20, Length = FCString::Strlen(Typed);
			if (Stage == 8) Press(EKeys::T);
			else if (Letter >= 0 && Letter < Length) Slate.ProcessKeyCharEvent(FCharacterEvent(Typed[Letter], FModifierKeysState(), 0, false));
			else if (Letter == Length + 2) Slate.ProcessKeyDownEvent(FKeyEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0));
		}
		else if (Want == 2 && Stage == 8) Press(EKeys::Gamepad_FaceButton_Left);
		if (Stage == 50) Shot(*FString::Printf(TEXT("e_choice%d"), Want));
		return ++Stage > 60 && !Mind->IsTyping() && Mind->City() == Want && Mind->IsLeaving();
	});
	Add(FString::Printf(TEXT("travelling to %s"), Names[Leg + 1]), 90, [this, Leg](float)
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
	if (!bPassed) Finish();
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
