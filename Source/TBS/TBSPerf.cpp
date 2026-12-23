#include "TBSPerf.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "DynamicResolutionState.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "RenderTimer.h"
#include "Scalability.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TBSBuilding.h"
#include "TBSCity.h"
#include "TBSDoors.h"
#include "TBSGame.h"
#include "TBSInteriors.h"
#include "TBSPlayer.h"
#include "UnrealClient.h"
#include "UObject/UObjectIterator.h"

namespace
{
	// Read back into the report, so a run with a feature off cannot pass for the real thing.
	const TCHAR* const Features[] = {
		TEXT("r.Nanite"), TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("r.ReflectionMethod"),
		TEXT("r.RayTracing"), TEXT("r.Lumen.HardwareRayTracing"), TEXT("r.Shadow.Virtual.Enable"),
		TEXT("r.MegaLights.EnableForProject"), TEXT("r.Substrate"), TEXT("r.AntiAliasingMethod"),
		TEXT("r.ScreenPercentage"), TEXT("r.VSync"), TEXT("t.MaxFPS"),
		TEXT("r.DynamicRes.OperationMode"), TEXT("r.DynamicRes.FrameTimeBudget"), TEXT("r.DynamicRes.MaxScreenPercentage"), TEXT("r.DynamicRes.MinScreenPercentage"),
	};

	// What the city beyond the edge costs. Add up: 1 out of ray tracing, 2 without shadows, 4 hidden.
	FAutoConsoleVariable Beyond(TEXT("tbs.Beyond"), 0, TEXT("Leaves parts of the distant city out, to measure them"), FConsoleVariableDelegate::CreateLambda([](IConsoleVariable* Variable)
	{
		const int32 Out = Variable->GetInt();
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (!It->IsRegistered() || !It->GetStaticMesh() || !It->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Stand_")) || It->Bounds.SphereRadius < 90000) continue;
			It->SetVisibleInRayTracing(!(Out & 1));
			It->SetCastShadow(!(Out & 2));
			It->SetVisibility(!(Out & 4));
		}
	}));

	float Percentile(TArray<float> Values, float Fraction)
	{
		if (Values.IsEmpty()) return 0;
		Values.Sort();
		return Values[FMath::Min(Values.Num() - 1, FMath::FloorToInt32(Values.Num() * Fraction))];
	}

	void Set(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name)) Variable->Set(Value, ECVF_SetByConsole);
	}
}

bool UTBSPerf::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Path;
	return Super::ShouldCreateSubsystem(Outer) && FParse::Value(FCommandLine::Get(), TEXT("TBSPerf="), Path);
}

bool UTBSPerf::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UTBSPerf::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTBSPerf, STATGROUP_Tickables);
}

void UTBSPerf::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	const TCHAR* Line = FCommandLine::Get();
	FParse::Value(Line, TEXT("TBSPerf="), Report);
	FParse::Value(Line, TEXT("TBSMap="), Travel);
	if (Travel == World.GetMapName()) Travel.Empty();
	FParse::Value(Line, TEXT("TBSSettle="), Settle);
	FParse::Value(Line, TEXT("TBSMeasure="), Measure);
	FParse::Value(Line, TEXT("TBSPercent="), Percent);
	bShots = FParse::Param(Line, TEXT("TBSShots"));

	Scalability::FQualityLevels Quality;
	Quality.SetFromSingleQualityLevel(3);
	Scalability::SetQualityLevels(Quality, true);
	Set(TEXT("r.ScreenPercentage"), Percent);
	Set(TEXT("r.DynamicRes.MaxScreenPercentage"), Percent);
	if (FParse::Param(Line, TEXT("TBSFixed"))) Set(TEXT("r.DynamicRes.OperationMode"), 0);
	Set(TEXT("r.VSync"), 0);
	Set(TEXT("t.MaxFPS"), 0);

	for (TActorIterator<AActor> It(&World); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("TBSPerf"))) continue;
		FPlace Place;
		Place.Name = It->Tags.Num() > 1 ? It->Tags[1].ToString() : It->GetName();
		if (It->Tags.Num() > 2) Place.Mode = It->Tags[2].ToString();
		Place.View = FTransform(It->GetActorRotation(), It->GetActorLocation());
		if (Place.Mode == TEXT("flight")) Place.Seconds = 42;
		if (Place.Name.Contains(TEXT("long"))) Place.Seconds = 40;
		Places.Add(MoveTemp(Place));
	}
	if (FParse::Param(Line, TEXT("TBSRooms"))) AddRooms();
	// -TBSView=name,x,y,z,pitch,yaw[,pose]+... looks from places that are not in the map, in metres.
	FString Views;
	TArray<FString> Each;
	if (FParse::Value(Line, TEXT("TBSView="), Views, false) && Views.ParseIntoArray(Each, TEXT("+")) > 0)
	{
		Places.Reset();
		for (const FString& One : Each)
		{
			TArray<FString> Parts;
			if (One.ParseIntoArray(Parts, TEXT(",")) < 6) continue;
			FPlace& Place = Places.AddDefaulted_GetRef();
			Place.Name = Parts[0];
			if (Parts.Num() > 6) Place.Mode = Parts[6];
			Place.View = FTransform(FRotator(FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), 0),
				FVector(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3])) * 100);
		}
	}
	// -TBSOnly=2_avenue+9_above looks at those places alone.
	FString Only;
	TArray<FString> Wanted;
	if (FParse::Value(Line, TEXT("TBSOnly="), Only) && Only.ParseIntoArray(Wanted, TEXT("+")) > 0)
		Places.RemoveAll([&Wanted](const FPlace& Place) { return !Wanted.ContainsByPredicate([&Place](const FString& Part) { return Place.Name.Contains(Part); }); });
	Places.Sort([](const FPlace& A, const FPlace& B) { return A.Name < B.Name; });
	// -TBSTry=name:r.X=1;r.Y=2+other:r.X=3 looks at every place again with those settings, one set at a time.
	FString Tries;
	TArray<FString> Sets;
	if (FParse::Value(Line, TEXT("TBSTry="), Tries, false) && Tries.ParseIntoArray(Sets, TEXT("+")) > 0)
	{
		const TArray<FPlace> Plain = Places;
		for (const FString& One : Sets)
			for (FPlace Place : Plain)
			{
				FString Name;
				if (!One.Split(TEXT(":"), &Name, &Place.Settings)) continue;
				Place.Name += TEXT("__") + Name;
				Places.Add(MoveTemp(Place));
			}
	}
}

void UTBSPerf::AddRooms()
{
	const ATBSCity* City = ATBSCity::Get(this);
	if (!City) return;
	Places.Reset();
	for (int32 Type = 0; Type <= 10; ++Type)
	{
		const FTBSSite* Best = nullptr;
		for (const FTBSSite& Site : City->Sites)
			if (Site.Type == Type && !Site.bOwn && Site.Ways.Num() && (!Best || (Site.bLift && Site.Floors.Num() > 1) > (Best->bLift && Best->Floors.Num() > 1)
				|| ((Site.bLift && Site.Floors.Num() > 1) == (Best->bLift && Best->Floors.Num() > 1) && Site.At.SizeSquared() < Best->At.SizeSquared()))) Best = &Site;
		if (!Best) continue;
		const FTBSWay& Way = Best->Ways[0];
		const auto Stand = [&](const TCHAR* Name, const FVector2D& Spot, float Floor, const FVector2D& Look)
		{
			FPlace& Place = Places.AddDefaulted_GetRef();
			Place.Name = FString::Printf(TEXT("%02d_%s"), Type, Name);
			Place.Mode = TEXT("stand");
			Place.View = FTransform(FVector(Look, -0.08).Rotation(), FVector(Spot * 100, Floor * 100 + 95));
		};
		Stand(TEXT("a_street"), Way.At + Way.Out * 7, Best->Floors[0], -Way.Out);
		Stand(TEXT("b_ground"), Way.At - Way.Out * 2.6, Best->Floors[0], -Way.Out);
		if (!Best->bLift || Best->Floors.Num() < 2) continue;
		const FVector2D Out = FVector2D(0, -1).GetRotated(Best->Angle);
		Stand(TEXT("c_lift"), Best->ToWorld(Best->Lift) + Out * 4, Best->Floors[1], -Out);
		Stand(TEXT("d_upper"), Best->ToWorld(Best->Lift) + Out * 2.6, Best->Floors[1], Out.GetRotated(35));
		// Two closed rooms, or two halves of a seeded city's floor.
		const auto Turned = [&](float Angle) { return FVector2D(1, 0).GetRotated(Best->Angle + Angle); };
		if (Best->Rooms.Num())
			for (int32 Which = 0; Which < 2; ++Which)
			{
				const FVector& Room = Best->Rooms[Which ? Best->Rooms.Num() - 1 : 0];
				Stand(Which ? TEXT("f_room") : TEXT("e_room"), Best->ToWorld(FVector2D(Room)), Best->Floors[1], Turned(Room.Z > 0 ? 70 : -70));
			}
		else if (Best->bClassic)
			for (const float Side : { -1.f, 1.f })
				Stand(Side > 0 ? TEXT("f_room") : TEXT("e_room"), Best->At + FVector2D(Side * (Best->Half.X - 4), Best->Half.Y - 4), Best->Floors[1], Turned(-90 - Side * 25));
	}
}

void UTBSPerf::Audit(FPlace& Place)
{
	const UTBSInteriors* Rooms = UTBSInteriors::Get(this);
	const ATBSCity* City = ATBSCity::Get(this);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Rooms || !City || !Player) return;
	FVector Eye;
	FRotator Turn;
	Player->GetPlayerViewPoint(Eye, Turn);
	int32 Missing = 0, Doubled = 0;
	for (TActorIterator<ATBSFar> It(GetWorld()); It; ++It)
	{
		const bool bReal = Rooms->IsHere(It->Block), bFar = It->IsShown();
		Missing += !bReal && !bFar;
		Doubled += bReal && bFar;
		if (!bFar) continue;
		int32 Which = INDEX_NONE;
		float Away = 1e9;
		for (const int32 Each : It->Sites)
			if (const float Far = City->Sites.IsValidIndex(Each) ? City->Sites[Each].Distance(FVector2D(Eye) / 100) : 1e9f; Far < Away) { Away = Far; Which = Each; }
		if (Which == INDEX_NONE) continue;
		if ((bReal || Away < 150) && !Late.Contains(Which))
		{
			Late.Add(Which);
			const FTBSSite& Site = City->Sites[Which];
			UE_LOG(LogTemp, Display, TEXT("audit: %s, the twin of block %s shows %.0f m away%s, nearest %s (%s) at %.0f %.0f"), *Place.Name, *It->Block.ToString(), Away, bReal ? TEXT(", over the real one") : TEXT(""),
				*Site.Title, *Site.Id, Site.At.X, Site.At.Y);
		}
		Place.Late = FMath::Min(Place.Late, Away);
	}
	Place.Missing = FMath::Max(Place.Missing, Missing);
	Place.Doubled = FMath::Max(Place.Doubled, Doubled);
}

void UTBSPerf::Enter(int32 Index)
{
	Current = Index;
	Entered = Last = FPlatformTime::Seconds();
	bShotTaken = false;
	for (const TPair<FString, FString>& Old : Before)
		if (IConsoleVariable* Setting = IConsoleManager::Get().FindConsoleVariable(*Old.Key)) Setting->Set(*Old.Value, ECVF_SetByConsole);
	Before.Reset();
	TArray<FString> Changes;
	Places[Index].Settings.ParseIntoArray(Changes, TEXT(";"));
	for (const FString& Change : Changes)
	{
		FString Name, Value;
		IConsoleVariable* Setting = Change.Split(TEXT("="), &Name, &Value) ? IConsoleManager::Get().FindConsoleVariable(*Name) : nullptr;
		if (!Setting) { UE_LOG(LogTemp, Error, TEXT("try: no setting called %s"), *Change); continue; }
		Before.Add(Name, Setting->GetString());
		Setting->Set(*Value, ECVF_SetByConsole);
	}
	if (Camera.IsValid()) Camera->SetActorTransform(Places[Index].View);
	Perform(Places[Index]);
}

void UTBSPerf::Hold(const FKey& Key, bool bDown)
{
	if (Held.Contains(Key) == bDown) return;
	if (bDown) Held.Add(Key);
	else Held.Remove(Key);
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController())
		Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
}

void UTBSPerf::Perform(const FPlace& Place)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	ATBSPlayer* Hero = Player ? Cast<ATBSPlayer>(Player->GetPawn()) : nullptr;
	ATBSGameMode* Game = GetWorld()->GetAuthGameMode<ATBSGameMode>();
	for (const FKey& Key : TArray<FKey>(Held)) Hold(Key, false);
	if (!Hero || !Game) return;
	const bool bPerson = !Place.Mode.IsEmpty() && Place.Mode != TEXT("flight"), bFight = Place.Mode == TEXT("fight");
	Hero->SetActorHiddenInGame(!bPerson);
	Player->SetViewTarget(bPerson ? static_cast<AActor*>(Hero) : Camera.Get());
	if (!bPerson) return;
	Hero->bCannotDie = true;
	if (Game->State() == ETBSState::Choosing) Game->Choose();
	if (Game->IsPlaying() && Game->IsRoaming() == bFight) Game->Pause();
	if (!Game->IsPlaying() && Game->IsRoaming() == bFight) Game->ToggleRoam();
	if (!Game->IsPlaying()) Game->Confirm();
	if (Place.Mode == TEXT("office"))
	{
		for (TActorIterator<ATBSLift> It(GetWorld()); It; ++It) if (It->Office) It->Jump(23);
	}
	if (!bFight)
	{
		Hero->SetActorLocation(Place.View.GetLocation(), false, nullptr, ETeleportType::ResetPhysics);
		Player->SetControlRotation(Place.View.Rotator());
	}
	Hold(EKeys::W, Place.Mode == TEXT("sprint"));
	Hold(EKeys::LeftShift, Place.Mode == TEXT("sprint"));
	Hold(EKeys::LeftMouseButton, bFight);
}

void UTBSPerf::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (UTBSInteriors* Rooms = UTBSInteriors::Get(this))
	{
		if (DeltaTime > 0.06f) UE_LOG(LogTemp, Display, TEXT("long frame: %.0f ms, blocks%s"), DeltaTime * 1000, *Rooms->Moves);
		Rooms->Moves.Reset();
	}
	if (bDone) return;
	if (!Travel.IsEmpty())
	{
		// A Shipping build ignores a map named on the command line, so go there from the default one.
		bDone = true;
		UGameplayStatics::OpenLevel(this, FName(*(TEXT("/Game/TBS/Maps/") + Travel)));
		return;
	}
	if (Current == INDEX_NONE)
	{
		APlayerController* Player = GetWorld()->GetFirstPlayerController();
		if (!Player) return;
		if (Places.IsEmpty())
		{
			FVector Location;
			FRotator Rotation;
			Player->GetPlayerViewPoint(Location, Rotation);
			Places.AddDefaulted_GetRef().Name = TEXT("start");
			Places[0].View = FTransform(Rotation, Location);
		}
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Camera = GetWorld()->SpawnActor<ACameraActor>(Places[0].View.GetLocation(), Places[0].View.Rotator(), Spawn);
		if (!Camera.IsValid()) return;
		Camera->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		// The game's own view: 51 degrees vertical is 80.6 horizontal at 16:9.
		Camera->GetCameraComponent()->SetFieldOfView(80.6f);
		Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
		Player->SetViewTarget(Camera.Get());
		// The default pawn is a grey ball; keep it out of the pictures.
		if (APawn* Pawn = Player->GetPawn()) Pawn->SetActorHiddenInGame(true);
		Enter(0);
		return;
	}

	const double Now = FPlatformTime::Seconds();
	const float Frame = float((Now - Last) * 1000);
	Last = Now;
	const double Inside = Now - Entered;
	if (Inside < Settle) return;
	FPlace& Place = Places[Current];
	if (Inside < Settle + Length(Place))
	{
		if (Place.Mode == TEXT("flight") && Camera.IsValid())
		{
			const FVector Way = FRotator(0, Place.View.Rotator().Yaw, 0).Vector();
			Camera->SetActorLocation(Place.View.GetLocation() + Way * 6000 * (Inside - Settle));
		}
		if (Place.Frames.Num() % 5 == 0) Audit(Place);
		const float Gpu = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
		Place.Frames.Add(Frame);
		Place.GpuFrames.Add(Gpu);
		Place.Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
		Place.Draw += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		Place.Rhi += FPlatformTime::ToMilliseconds(GRHIThreadTime);
		Place.Gpu += Gpu;
		FDynamicResolutionStateInfos Drawn;
		GEngine->GetDynamicResolutionCurrentStateInfos(Drawn);
		Place.Percent += Drawn.Status == EDynamicResolutionStatus::Enabled ? Drawn.ResolutionFractionApproximations[GDynamicPrimaryResolutionFraction] * 100 : Percent;
		return;
	}
	// The picture is taken after the measure, so writing it cannot slow a measured frame.
	if (bShots && !bShotTaken)
	{
		bShotTaken = true;
		FScreenshotRequest::RequestScreenshot(FPaths::GetPath(Report) / (Place.Name + TEXT(".png")), false, false);
		return;
	}
	if (bShots && Inside < Settle + Length(Place) + 2) return;
	if (Current + 1 < Places.Num()) Enter(Current + 1);
	else Finish();
}

void UTBSPerf::Finish()
{
	bDone = true;
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("engine"), FEngineVersion::Current().ToString());
	Root->SetStringField(TEXT("configuration"), LexToString(FApp::GetBuildConfiguration()));
	Root->SetStringField(TEXT("gpu"), GRHIAdapterName);
	Root->SetStringField(TEXT("rhi"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none"));
	Root->SetStringField(TEXT("map"), GetWorld()->GetMapName());
	Root->SetNumberField(TEXT("width"), GSystemResolution.ResX);
	Root->SetNumberField(TEXT("height"), GSystemResolution.ResY);

	const TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
	for (const TCHAR* Name : Features)
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		Values->SetStringField(Name, Variable ? Variable->GetString() : TEXT("missing"));
	}
	const Scalability::FQualityLevels Quality = Scalability::GetQualityLevels();
	Values->SetNumberField(TEXT("sg.GlobalIlluminationQuality"), Quality.GlobalIlluminationQuality);
	Values->SetNumberField(TEXT("sg.ReflectionQuality"), Quality.ReflectionQuality);
	Values->SetNumberField(TEXT("sg.ShadowQuality"), Quality.ShadowQuality);
	Root->SetObjectField(TEXT("settings"), Values);

	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const FPlace& Place : Places)
	{
		double Total = 0;
		for (const float Frame : Place.Frames) Total += Frame;
		const int32 Count = FMath::Max(1, Place.Frames.Num());
		const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("place"), Place.Name);
		Row->SetNumberField(TEXT("frames"), Place.Frames.Num());
		Row->SetNumberField(TEXT("fps"), Total > 0 ? Place.Frames.Num() * 1000.0 / Total : 0);
		Row->SetNumberField(TEXT("p95"), Percentile(Place.Frames, 0.95f));
		Row->SetNumberField(TEXT("p99"), Percentile(Place.Frames, 0.99f));
		Row->SetNumberField(TEXT("longest"), Percentile(Place.Frames, 1));
		Row->SetNumberField(TEXT("missing"), Place.Missing);
		Row->SetNumberField(TEXT("doubled"), Place.Doubled);
		if (Place.Late < 1e6) Row->SetNumberField(TEXT("standin_m"), Place.Late);
		Row->SetNumberField(TEXT("game"), Place.Game / Count);
		Row->SetNumberField(TEXT("draw"), Place.Draw / Count);
		Row->SetNumberField(TEXT("rhi"), Place.Rhi / Count);
		Row->SetNumberField(TEXT("gpu"), Place.Gpu / Count);
		Row->SetNumberField(TEXT("percent"), Place.Percent / Count);
		Row->SetNumberField(TEXT("gpu_p95"), Percentile(Place.GpuFrames, 0.95f));
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	Root->SetArrayField(TEXT("places"), Rows);
	if (const UTBSInteriors* Rooms = UTBSInteriors::Get(this)) Root->SetNumberField(TEXT("furnish_ms"), Rooms->Slowest);

	FString Text;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
	const bool bSaved = FFileHelper::SaveStringToFile(Text, *Report);
	FPlatformMisc::RequestExitWithStatus(false, bSaved ? 0 : 1);
}
