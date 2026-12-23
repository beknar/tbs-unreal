#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "TBSCity.h"
#include "TBSCrowd.generated.h"

class UCapsuleComponent;
class USkeletalMeshComponent;

/** A line with its length worked out, so that something can be so many centimetres along it. */
struct FTBSTrack2D
{
	TArray<FVector2D> Points;
	TArray<double> Before;
	double Long = 0;
	bool bLoop = false;

	FTBSTrack2D() = default;
	explicit FTBSTrack2D(const FTBSTrail& Trail);
	FVector2D At(double Along) const;
	/** Keeps a distance on the line: round and round a loop, or stopping at an end. */
	double Fit(double Along) const;
	/** The distance along the line that is nearest to a place, and how far away that is. */
	double Nearest(const FVector2D& Place, double* Away = nullptr) const;
};

/** Someone out for a walk. */
UCLASS()
class ATBSCitizen : public AActor
{
	GENERATED_BODY()

public:
	ATBSCitizen();

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UCapsuleComponent> Capsule;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<USkeletalMeshComponent> Mesh;

	enum class EMood : uint8 { Away, Walk, Wait, Flee, Hide };
	EMood Mood = EMood::Away;
	int32 Trail = 0;
	double Along = 0, Goal = 0;
	float Way = 1, Clock = 0, Blocked = 0, Speed = 0;
};

/** The people on the pavements near the player. They stroll, stop now and then, and run and hide from a fight. */
UCLASS()
class UTBSCrowd : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UTBSCrowd* Get(const UObject* Context);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual TStatId GetStatId() const override;
	virtual void Tick(float DeltaTime) override;

	/** Something loud or dangerous happened here. */
	void Alarm(const FVector& Place);
	/** Everyone calms down somewhere else, for a new contract. */
	void Reset();
	const TArray<TObjectPtr<ATBSCitizen>>& Everyone() const { return People; }

	static constexpr int32 Most = 14;

private:
	struct FSpot { int32 Trail; float Along; FVector2D At; };

	void Prepare(const ATBSCity& City);
	bool Place(ATBSCitizen& Who, const FVector& Player, bool bSettled);
	void Walk(ATBSCitizen& Who, float DeltaTime);
	bool InView(const FVector& Place) const;

	UPROPERTY() TArray<TObjectPtr<ATBSCitizen>> People;
	TArray<FTBSTrack2D> Trails;
	TArray<FSpot> Spots;
	TArray<int32> Near;
	FVector2D Looked = FVector2D(1e12, 0);
	float Quiet = 0, Fresh = 0;
	bool bReady = false, bFresh = true;
};
