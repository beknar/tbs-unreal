#pragma once

#include "CoreMinimal.h"

/**
 * The browser game's city generator, number for number: city-plan.js, lots.js and the footprints of structure.js.
 * The same seed must give the same streets, buildings and names in both games. TBSSeedTest compares them.
 */
namespace TBSSeed
{
	/** One building plot. X and Y are its middle in metres; W and D are half its size. A and B are its corner of the tile. */
	struct FLot
	{
		int32 X = 0, Y = 0, W = 0, D = 0, A = 0, B = 0, Type = 0;
		uint32 Seed = 0;
		int32 Levels = 0;
		FString Shape, Name;
		/** Left, top, right and bottom of each part of the footprint, from the middle. */
		TArray<FIntRect> Rects;
	};
	struct FBlock { int32 X, Y, W, D; };
	struct FTile
	{
		int32 X = 0, Y = 0;
		uint32 Salt = 0;
		FString Label, Land;
		TArray<FLot> Lots;
	};
	struct FPlan
	{
		FString Seed;
		TArray<int32> RoadsX, RoadsY;
		TArray<FBlock> Blocks;
		TArray<FTile> Tiles;
		bool bClassic = true;
	};

	/** Random numbers that depend only on a name. */
	struct FStream
	{
		explicit FStream(const FString& Key);
		double Next();
		uint32 State;
	};

	uint32 Hash(const FString& Text);
	/** Trim, compose accents and cut to 48 characters as the browser does. Nothing left means classic. */
	FString Normalize(const FString& Raw);
	FPlan Make(const FString& Raw);
	/** The plan as lines of text, for comparing with the browser's. */
	FString Describe(const FPlan& Plan);

	extern const TCHAR* const Uses[11];
}
