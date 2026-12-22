#pragma once

#include "CoreMinimal.h"

class ATBSCity;

/** Raises a whole city from a seed when its map opens: 1 km square, by the plan in TBSSeedPlan. */
namespace TBSSeedCity
{
	/** Fill in the city's sites, roads and parks, and build everything. */
	void Build(ATBSCity& City, const FString& Seed);

	/** The seed to open with: from the briefing, or -TBSSeed=. */
	FString Wanted();
	void Want(const FString& Seed);
}
