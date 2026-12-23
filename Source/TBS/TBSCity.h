#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TBSSite.h"
#include "TBSCity.generated.h"

class UAnimSequence;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UPhysicsAsset;
class USkeletalMesh;
class USoundWave;
class UStaticMesh;

/** What walls off deep water. People stop at it, but bullets and the camera pass, and so does she while she walks on water. */
constexpr ECollisionChannel TBSWater = ECC_GameTraceChannel1;

/** A line that people or cars follow, in centimetres. */
USTRUCT()
struct FTBSTrail
{
	GENERATED_BODY()

	UPROPERTY() TArray<FVector2D> Points;
	/** A pavement that ends where it began. */
	UPROPERTY() bool bLoop = false;
	UPROPERTY() bool bOneWay = false;
	UPROPERTY() float Width = 700;
};

/** A traffic light on its pole. Its arm reaches along Yaw, and it speaks to cars that drive along Yaw + 90. */
USTRUCT()
struct FTBSPole
{
	GENERATED_BODY()

	UPROPERTY() FVector At = FVector::ZeroVector;
	UPROPERTY() float Yaw = 0;
};

/** What moves in the streets, and by which rules. */
USTRUCT()
struct FTBSStreets
{
	GENERATED_BODY()

	UPROPERTY() TArray<FTBSTrail> Walks;
	UPROPERTY() TArray<FTBSTrail> Routes;
	UPROPERTY() TArray<FVector2D> Junctions;
	UPROPERTY() TArray<FTBSPole> Poles;
	/** How far before the middle of a junction cars wait. */
	UPROPERTY() float Stop = 1400;
};

/** A parked car: its parts, and where each sits. Cars point along Y. */
USTRUCT(BlueprintType)
struct FTBSCar
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<TObjectPtr<UStaticMesh>> Parts;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<FTransform> Places;
};

/** The wall pieces for one storey, repeated along each wall. */
USTRUCT(BlueprintType)
struct FTBSRow
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<TObjectPtr<UStaticMesh>> Pieces;
};

/** One look for a building: its street storey, its upper rows and its edges. Heights are in metres. */
USTRUCT(BlueprintType)
struct FTBSFamily
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float Ground = 6;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float Upper = 4;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> Base;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> BaseCorner;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<FTBSRow> Rows;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> Corner;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> Trim;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> TrimCorner;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> Middle;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> MiddleCorner;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FName Post;
	/** Our reflective glass in place of the pack's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") bool bBlue = false;
};

/** A real city that the briefing offers. */
struct FTBSPlace
{
	/** Its folder under data/, its name and its map. */
	const TCHAR* Id;
	const TCHAR* Name;
	const TCHAR* Map;
	/** Where the first contract is fought, in the middle of a sentence and at the end of one. */
	const TCHAR* Ground;
	const TCHAR* Quiet;
};

/** Everything the game looks up by name, and the street plan for the radar. One per map, filled in by the pipeline. */
UCLASS()
class ATBSCity : public AActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<UAnimSequence>> Clips;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<USkeletalMesh>> Bodies;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<UStaticMesh>> Meshes;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<USoundWave>> Sounds;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<UNiagaraSystem>> Effects;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<UMaterialInterface>> Materials;
	/** Where things sit in the hand, relative to the hand_r bone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, FTransform> Grips;
	/** Physics bodies for characters whose own mesh has none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<UPhysicsAsset>> Physics;

	/** What rooms are furnished with, by the names in TBSSite.cpp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<UStaticMesh>> Furniture;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<FTBSCar> Cars;
	UPROPERTY() FTBSStreets Streets;
	/** The middle of each amber lamp on a traffic light, how far red lies above it, and a lamp's radius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<FVector> Lamps;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float LampStep = 30;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float LampSize = 11;
	/** Every building, for doors, rooms and lifts. */
	UPROPERTY() TArray<FTBSSite> Sites;
	/** Only for a city that grows from a seed when it opens: its walls, its street things and its skyline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") bool bSeeded = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<FTBSFamily> Families;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TMap<FName, TObjectPtr<UStaticMesh>> Kit;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<TObjectPtr<UStaticMesh>> Skyline;
	/** Low buildings for the blocks beyond the district, each small enough for a quarter of a block. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<TObjectPtr<UStaticMesh>> Suburb;
	/** Metres from the middle to the edge of the ground, or nothing for a map without a city. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float Edge = 0;
	/** How far the start lies from where the first map had it, in centimetres. Whoever waits there moves along. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FVector2D Shift = FVector2D::ZeroVector;
	/** Which of Places this is. Seeded cities have none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FString Id = TEXT("seattle");
	/** What the radar calls this place, and whether the map came from OpenStreetMap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FString PlaceName = TEXT("SEATTLE");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") bool bMapped = true;

	/** Road centre lines as start X, start Y, end X, end Y in centimetres, and their widths. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<FVector4> Roads;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<float> RoadWidths;
	/** Park outlines as triangles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<FVector2D> Parks;
	/** From this corner on, the triangles in Parks are rivers, lakes and basins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") int32 FirstWater = MAX_int32;

	/** Every real city, in the briefing's order. */
	static TConstArrayView<FTBSPlace> Places();
	/** This one's entry, or none for a seeded city. */
	const FTBSPlace* Place() const;

	virtual void BeginPlay() override;
	/** The sites within a hundred metres of a place in metres. Only looks through the whole city again after some way. */
	const TArray<int32>& Close(const FVector2D& Where) const;
	/** The roads and park triangles near a place. Only looks through the whole city again after some way. */
	void Around(const FVector2D& Where, const TArray<int32>*& NearRoads, const TArray<int32>*& NearParks) const;

	static ATBSCity* Get(const UObject* Context);

	UAnimSequence* Clip(FName Name) const;
	/** Play a sound at the ear, or at a place. Missing sounds are skipped, so the game runs without the voice library. */
	void Play(FName Name, float Volume = 1, float Pitch = 1) const;
	void PlayAt(FName Name, const FVector& Place, float Volume = 1, float Pitch = 1) const;
	/** A burst: it is over within three seconds. */
	UNiagaraComponent* Effect(FName Name, const FVector& Place, const FRotator& Turn = FRotator::ZeroRotator, float Scale = 1) const;
	/** The same, but it stays until told to stop. */
	UNiagaraComponent* Leave(FName Name, const FVector& Place, float Scale = 1) const;
	/** The same, but it moves along with something and stays until told to stop. */
	UNiagaraComponent* Wear(FName Name, USceneComponent* On, const FVector& Offset, float Scale = 1) const;

private:
	mutable FVector2D Looked = FVector2D(1e12, 0);
	mutable TArray<int32> FoundRoads, FoundParks;
	mutable FVector2D Asked = FVector2D(1e12, 0);
	mutable TArray<int32> FoundSites;
	mutable int32 OutOf = 0;
};
