#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TBSDoors.generated.h"

class ATBSBuilding;
class UStaticMesh;
class UStaticMeshComponent;

/** A pair of leaves that slide apart. Local X points out through the doorway and Y runs along the wall. */
UCLASS()
class ATBSDoor : public AActor
{
	GENERATED_BODY()

public:
	ATBSDoor();

	/** The box that decides which part of the map this streams in with: its building's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FBox StreamBox = FBox(ForceInit);
#if WITH_EDITOR
	virtual void GetStreamingBounds(FBox& Runtime, FBox& Editor) const override;
#endif
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<UStaticMesh> Leaf;
	/** Width of one leaf in centimetres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float LeafWidth = 120;
	/** Height of the opening, and of the leaf's own model. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float LeafHeight = 270;
	float ModelHeight = 270;
	/** A street door opens when used; a lift's doors only follow the lift. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") bool bStreet = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") float Speed = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FString Title;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	void SetOpen(bool bNow) { bOpen = bNow; }
	bool IsOpen() const { return bOpen; }
	float Progress() const { return Amount; }
	/** Close at once, for a new contract. */
	void Reset();

private:
	void Slide();

	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Left;
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<UStaticMeshComponent> Right;
	/** The name over a street door. */
	UPROPERTY() TObjectPtr<class UTextRenderComponent> Sign;
	float Amount = 0;
	bool bOpen = false;
};

/**
 * A lift. The cabin really climbs. In the tower the pipeline furnished, one office moves to whichever floor is chosen, and
 * Fronts are the outside wall panels before it. In every other building the city furnishes the floor it is heading for.
 */
UCLASS()
class ATBSLift : public AActor
{
	GENERATED_BODY()

public:
	ATBSLift();

	/** The box that decides which part of the map this streams in with: its building's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FBox StreamBox = FBox(ForceInit);
#if WITH_EDITOR
	virtual void GetStreamingBounds(FBox& Runtime, FBox& Editor) const override;
#endif
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<ATBSBuilding> Cabin;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<ATBSBuilding> Office;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<ATBSDoor> CabinDoor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<ATBSDoor> LobbyDoor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TObjectPtr<ATBSDoor> OfficeDoor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<TObjectPtr<ATBSBuilding>> Fronts;
	/** Height of every floor, lobby first, in centimetres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") TArray<float> Floors;
	/** Whose lift it is, for the floor list. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FString Title;
	/** The one pair of landing doors that follows the cabin in an ordinary building. */
	UPROPERTY() TObjectPtr<ATBSDoor> LandingDoor;
	int32 Site = INDEX_NONE, Start = 0;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	/** Whether someone stands inside the cabin. */
	bool Holds(const FVector& Place) const;
	/** Whether someone waits at the doors on the cabin's floor. */
	bool Waits(const FVector& Place) const;
	void Go(int32 Target);
	/** The floor someone at the shaft stands on. */
	int32 FloorAt(const FVector& Place) const;
	/** Send the empty cabin to a floor. */
	void Call(int32 Target);
	/** Keep the shaft shut on the floor someone reached by the stairs. */
	void Close(int32 AtFloor);
	/** Be at a floor at once with the doors open, for measuring. */
	void Jump(int32 Target);
	void OpenDoors();
	void Reset();
	bool IsMoving() const { return bRiding; }
	int32 Floor() const { return Current; }
	/** 1 when the doors stand open. */
	float DoorProgress() const { return CabinDoor ? CabinDoor->Progress() : 0; }

private:
	void Place(float Height);
	void Show(int32 Target);
	ATBSDoor* Landing() const { return LandingDoor ? LandingDoor.Get() : Current ? OfficeDoor.Get() : LobbyDoor.Get(); }

	int32 Current = 0, Next = 0;
	float Clock = 0, Length = 0, From = 0;
	bool bRiding = false, bWaiting = false, bEmpty = false;
};
