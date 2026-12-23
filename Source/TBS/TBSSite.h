#pragma once

#include "CoreMinimal.h"
#include "TBSSite.generated.h"

/** A stretch of outside wall in metres, and how high a neighbour stands against it. There are no windows below that. */
USTRUCT()
struct FTBSWall
{
	GENERATED_BODY()

	UPROPERTY() FVector2D P = FVector2D::ZeroVector;
	UPROPERTY() FVector2D Q = FVector2D::ZeroVector;
	UPROPERTY() float Top = 0;
};

/** A front door in metres: the middle of its threshold, the way out, and the size of the opening. */
USTRUCT()
struct FTBSWay
{
	GENERATED_BODY()

	UPROPERTY() FVector2D At = FVector2D::ZeroVector;
	UPROPERTY() FVector2D Out = FVector2D(1, 0);
	UPROPERTY() float Wide = 2.4f;
	UPROPERTY() float High = 2.7f;
};

/**
 * What the game must know about a building to furnish it when someone comes near. Everything is in metres.
 * Rooms, fixtures and the lift are in the building's own frame, which Angle turns about At.
 * The map's cities bring their own rooms. Seeded cities follow the browser game's rules for Half, Shape and Type.
 */
USTRUCT()
struct FTBSSite
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Title;
	UPROPERTY() int32 Type = 0;
	UPROPERTY() int64 Seed = 0;
	UPROPERTY() FVector2D At = FVector2D::ZeroVector;
	UPROPERTY() float Angle = 0;
	/** Height of each floor, the street's first, and of the roof. */
	UPROPERTY() TArray<float> Floors;
	UPROPERTY() float Roof = 0;
	/** From this floor up the building is its narrower tower. */
	UPROPERTY() int32 TowerFloor = 1000;
	UPROPERTY() TArray<FTBSWall> Walls;
	UPROPERTY() TArray<FTBSWall> TowerWalls;
	/** The floor of every storey, with a hole for the lift, as triangles: x and y of one corner after another. The tower's may differ. */
	UPROPERTY() TArray<float> Slab;
	UPROPERTY() TArray<float> TowerSlab;
	UPROPERTY() bool bLift = false;
	UPROPERTY() FVector2D Lift = FVector2D::ZeroVector;
	/** X, Y and the side of the room its door is not on, 1 or -1. */
	UPROPERTY() TArray<FVector> Rooms;
	UPROPERTY() TArray<FVector> TowerRooms;
	UPROPERTY() TArray<FVector2D> Fixtures;
	UPROPERTY() TArray<FVector2D> TowerFixtures;
	UPROPERTY() TArray<FTBSWay> Ways;
	/** Furnished by hand in the pipeline, so the game leaves it alone. */
	UPROPERTY() bool bOwn = false;

	/** Seeded cities only. */
	UPROPERTY() bool bClassic = false;
	UPROPERTY() FVector2D Half = FVector2D::ZeroVector;
	UPROPERTY() FString Shape;

	const TArray<FTBSWall>& Outline(int32 Floor) const { return Floor >= TowerFloor && TowerWalls.Num() ? TowerWalls : Walls; }
	float Height(int32 Floor) const { return (Floors.IsValidIndex(Floor + 1) ? Floors[Floor + 1] : Roof) - Floors[Floor]; }
	FVector2D ToLocal(const FVector2D& Place) const { return (Place - At).GetRotated(-Angle); }
	FVector2D ToWorld(const FVector2D& Place) const { return At + Place.GetRotated(Angle); }
	/** The floor someone stands on, or none outside. Place is in metres and Feet is the height of their soles. */
	int32 FloorAt(const FVector2D& Place, float Feet) const;
	bool Contains(const FVector2D& Place, int32 Floor) const;
	/** The material of its floors. */
	FName Finish() const;
	/** Metres to the footprint's bounding box. */
	float Distance(const FVector2D& Place) const;
	/** Work out the bounding box. Call once after filling in the walls. */
	void Settle();

	FBox2D Box = FBox2D(ForceInit);
};

/** One furnished storey, in metres in the building's frame with the floor at zero. */
struct FTBSStorey
{
	struct FBlock { FName Look; FVector At, Size; float Yaw = 0; bool bSolid = true; };
	struct FThing { FName Kind; FVector At; float Yaw = 0; FVector Scale = FVector::OneVector; bool bSolid = true; };
	struct FLamp { FVector At; FVector2D Size; float Lumens = 0, Reach = 0; };
	/** A door that slides along Y when someone comes near. */
	struct FPanel { FVector At, Size; float Slide = 0; };

	TArray<FBlock> Blocks;
	/** At is the middle of the thing's footprint and its underside. Yaw is the way it faces. */
	TArray<FThing> Things;
	TArray<FLamp> Lamps;
	TArray<FPanel> Panels;

	/** Furnish a storey by the browser game's rules. */
	static FTBSStorey Make(const FTBSSite& Site, int32 Floor);

	/** How far a model must turn so that it faces along X. */
	static float Natural(FName Kind);
};
