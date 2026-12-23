#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "TBSPerf.generated.h"

class ACameraActor;

/**
 * Measures the frame rate at fixed places and quits. Runs only with -TBSPerf=<report.json>.
 *
 * A place is any actor tagged "TBSPerf"; its second tag is the place's name. A map without one is
 * measured from the player's own view. Each place settles, then is measured with no frame cap.
 * A third tag measures the real player there instead of a camera: stand, sprint, office or fight.
 * Flight moves the camera 2.5 km across the map at 60 m/s. Every run also checks that no building is missing or drawn twice.
 * -TBSView=name,x,y,z,pitch,yaw[,pose]+... looks from there instead.
 * -TBSTry=name:r.X=1;r.Y=2+... looks at every place again with other settings, to compare them in one run.
 * -TBSRooms visits one building of each kind instead, on the ground and on the floor above.
 *   -TBSMap=<name in /Game/TBS/Maps> -TBSSettle=<seconds> -TBSMeasure=<seconds> -TBSPercent=<screen percentage> -TBSShots
 */
UCLASS()
class UTBSPerf : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	struct FPlace
	{
		FString Name, Mode, Settings;
		FTransform View;
		TArray<float> Frames;
		double Game = 0, Draw = 0, Rhi = 0, Gpu = 0, Percent = 0;
		float Seconds = 0;
		/** The most buildings missing or drawn twice in one look, and how near a stand-in still showed, in metres. */
		int32 Missing = 0, Doubled = 0;
		float Late = 1e6;
		TArray<float> GpuFrames;
	};

	void Enter(int32 Index);
	void Perform(const FPlace& Place);
	void Hold(const struct FKey& Key, bool bDown);
	void Audit(FPlace& Place);
	void AddRooms();
	float Length(const FPlace& Place) const { return Place.Seconds > 0 ? Place.Seconds : Measure; }
	void Finish();

	TArray<FPlace> Places;
	/** What the settings changed for this place were before. */
	TMap<FString, FString> Before;
	/** Buildings already reported for showing their stand-in too near. */
	TSet<int32> Late;
	TWeakObjectPtr<ACameraActor> Camera;
	FString Report, Travel;
	double Entered = 0, Last = 0;
	float Settle = 10, Measure = 15, Percent = 67;
	int32 Current = INDEX_NONE;
	TArray<struct FKey> Held;
	bool bShots = false, bShotTaken = false, bDone = false;
};
