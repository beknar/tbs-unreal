#pragma once

#include "CoreMinimal.h"

/** What the options page changes. Kept in the game's own settings file on this computer. */
struct FTBSSettings
{
	/** Percent of the usual speed. */
	int32 Mouse = 100;
	int32 Music = 100;
	bool bSound = true;
	bool bVSync = true;

	static FTBSSettings& Get();
	void Save();
	/** Hand sound and VSync to the engine. */
	void Apply(const UObject* Context) const;
	float MusicVolume() const { return 0.21f * Music / 100; }
};
