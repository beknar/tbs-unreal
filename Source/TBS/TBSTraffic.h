#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "TBSCrowd.h"
#include "TBSTraffic.generated.h"

class UBoxComponent;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

/** A car being driven. Its parts come from the same list as the parked ones. */
UCLASS()
class ATBSVehicle : public AActor
{
	GENERATED_BODY()

public:
	ATBSVehicle();

	void Dress(const FTBSCar& Car);
	void Roll(float Centimetres);

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UBoxComponent> Body;

private:
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	TArray<int32> Wheels;
	TArray<FRotator> Rests;
	float Turned = 0;
};

/** Cars that follow the streets, wait at red lights and stop for whoever steps in front of them, and the lights themselves. */
UCLASS()
class UTBSTraffic : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UTBSTraffic* Get(const UObject* Context);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual TStatId GetStatId() const override;
	virtual void Tick(float DeltaTime) override;

	enum ELight { Green, Amber, Red };
	/** Streets that cross belong to different groups, 0 and 1, which are never open together. */
	static ELight Phase(int32 Group, double Time);
	/** Which group a heading belongs to at a junction whose first street runs along Axis. */
	static int32 Group(const FVector2D& Heading, const FVector2D& Axis) { return FMath::Abs(Heading | Axis) > 0.7 ? 0 : 1; }

	struct FCar
	{
		int32 Id = 0, Route = 0;
		bool bBack = false;
		/** Centimetres it has driven along its way, and to the right of the middle of the street. */
		double Along = 0;
		float Side = 0, Speed = 0, Stuck = 0, Pushy = 0;
		FVector2D At = FVector2D::ZeroVector, Heading = FVector2D(1, 0);
		TWeakObjectPtr<ATBSVehicle> Body;
		/** How far it is from the player, and the time it still has to make up. Those out of sight move only now and then. */
		double Away = 0;
		float Owed = 0;
		/** It waits for a red light rather than for someone in the way. */
		bool bAtLight = false;
	};
	const TArray<FCar>& Everyone() const { return Cars; }
	/** Whether a car has run a red light. The playtest looks. */
	int32 Offences() const { return Ran; }
	/** How often a car in sight has jumped to another place. */
	int32 Leaps() const { return Leapt; }

private:
	struct FStop { double At; int32 Group; };
	struct FRoute
	{
		FTBSTrack2D Track;
		float Width = 700;
		bool bOneWay = false;
		FBox2D Box = FBox2D(ForceInit);
		/** Where to wait, going forwards and going back. */
		TArray<FStop> Stops[2];
	};

	void Prepare(const ATBSCity& City);
	void Lights(const ATBSCity& City);
	void Place(FCar& Car) const;
	/** Bring a car from far away to where the player will soon see it, when the streets here have run empty. */
	void Refill(const FVector2D& Here);
	/** Carry on into another street where this one ends. */
	bool Turn(FCar& Car);
	float Lane(const FRoute& Route, int32 Id) const;
	float Room(const FCar& Car, const TArray<FVector>& People, const TArray<int32>& Active, double Time);

	TArray<FRoute> Routes;
	TArray<FCar> Cars;
	TArray<FVector2D> Axes;
	UPROPERTY() TArray<TObjectPtr<ATBSVehicle>> Spare;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Lamps;
	float StopAt = 1400, Empty = 0;
	int32 Shown[2] = { -1, -1 }, Ran = 0, Leapt = 0, Turns = 0;
	bool bReady = false;
};
