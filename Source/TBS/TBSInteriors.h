#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TBSSite.h"
#include "TBSInteriors.generated.h"

class ATBSBuilding;
class ATBSDoor;
class ATBSFar;
class ATBSLift;
class UInstancedStaticMeshComponent;
class ULightComponent;
class UStaticMesh;

/** Pieces of a very large storey that are still to come. The city keeps their mesh and material loaded. */
struct FTBSBatch
{
	UStaticMesh* Mesh = nullptr;
	class UMaterialInterface* Look = nullptr;
	bool bSolid = false;
	TArray<FTransform> Places;
};

/** A storey that is furnished right now, with its lift if the building has one. */
USTRUCT()
struct FTBSRoom
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<ATBSBuilding> Actor;
	UPROPERTY() TObjectPtr<ATBSBuilding> Cabin;
	UPROPERTY() TObjectPtr<ATBSLift> Lift;
	UPROPERTY() TArray<TObjectPtr<ATBSDoor>> LiftDoors;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Panels;
	/** One for each of Glows, made when the player first comes near it. */
	UPROPERTY() TArray<TObjectPtr<ULightComponent>> Lamps;
	TArray<FTBSStorey::FLamp> Glows;
	/** What is more than 40 m away, the nearest last. Some is added every frame. */
	TArray<FTBSBatch> Later;
	int32 Floor = INDEX_NONE;
	TArray<FTBSStorey::FPanel> Doors;
	TArray<float> Open;
};

/**
 * Opens the city's buildings. Street doors stand near the player, and only two kinds of storey are furnished:
 * the one the player is on, and the ground floors behind the nearest doors. Works the same for every city.
 */
UCLASS()
class UTBSInteriors : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UTBSInteriors* Get(const UObject* Context);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual TStatId GetStatId() const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float DeltaTime) override;

	/** Buildings have streamed in with their real walls, or are leaving. */
	void Arrive(ATBSBuilding* Building);
	void Leave(ATBSBuilding* Building);
	/** A block's distant twin is here, or going. It shows only while the real one is not. */
	void Stand(ATBSFar* Far, bool bHere);
	bool IsHere(FName Block) const { return Loaded.FindRef(Block).IsValid(); }
	ATBSBuilding* Building(int32 Site) const;
	/** Every building whose real walls are here. */
	int32 Count() const { return Buildings.Num(); }

	/** The lift tells where it is heading, so that floor is ready when its doors open. */
	void Ride(int32 Site, int32 Floor, bool bMoving);

	/** Where the player is: a building and floor, or none outside. */
	int32 Site() const { return Here; }
	int32 Floor() const { return HereFloor; }
	bool IsFurnished(int32 InSite, int32 InFloor) const;
	ATBSLift* LiftOf(int32 InSite) const;
	/** The sliding doors inside a furnished building. People walk through these. */
	UInstancedStaticMeshComponent* PanelsOf(int32 InSite) const;
	/** The street door in front of a building's nth way in, while it is near. */
	ATBSDoor* StreetDoor(int32 InSite, int32 Way = 0) const { return Street.FindRef(InSite * 8 + Way); }
	/** The blocks that came and went since somebody last emptied this, for the log of long frames. */
	FString Moves;
	/** The longest a storey took to furnish, in milliseconds. */
	double Slowest = 0;

	/** Close every door and empty every room, for a new contract. */
	void Reset();

private:
	/** The floor of a storey and the ceiling 16 cm below it, laid when it is first wanted. The city only brings what people stand on. */
	UStaticMesh* Plate(int32 Site, bool bTower);
	void Survey(const FVector& Player);
	void Doors(const FVector2D& Player);
	/** Storeys are kept by site. The far end of a flight of stairs is kept as well, under the site plus Upstairs. */
	static constexpr int32 Upstairs = 1 << 16;
	void Furnish(int32 Key, int32 Floor);
	void Clear(int32 Key, bool bLiftToo);
	void Stairs(const FVector& Player);
	void AddLift(int32 Site, FTBSRoom& Room);
	void Unpack();
	void Slide(float DeltaTime, const FVector& Player);

	UPROPERTY() TMap<int32, TObjectPtr<ATBSDoor>> Street;
	UPROPERTY() TMap<int32, FTBSRoom> Rooms;
	TMap<int32, TWeakObjectPtr<ATBSBuilding>> Buildings;
	TMap<FName, TWeakObjectPtr<ATBSBuilding>> Loaded;
	TMap<FName, TWeakObjectPtr<ATBSFar>> Fars;
	/** By site, twice, plus one for the tower. */
	UPROPERTY() TMap<int32, TObjectPtr<UStaticMesh>> Plates;
	int32 Here = INDEX_NONE, HereFloor = INDEX_NONE, Riding = INDEX_NONE, RidingTo = 0;
	float Wait = 0;
};
