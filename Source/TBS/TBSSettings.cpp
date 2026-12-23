#include "TBSSettings.h"

#include "AudioDevice.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	const TCHAR* const Section = TEXT("TBS");
}

FTBSSettings& FTBSSettings::Get()
{
	static FTBSSettings Now;
	static bool bRead = false;
	if (!bRead && GConfig)
	{
		bRead = true;
		GConfig->GetInt(Section, TEXT("Mouse"), Now.Mouse, GGameUserSettingsIni);
		GConfig->GetInt(Section, TEXT("Music"), Now.Music, GGameUserSettingsIni);
		GConfig->GetBool(Section, TEXT("Sound"), Now.bSound, GGameUserSettingsIni);
		GConfig->GetBool(Section, TEXT("VSync"), Now.bVSync, GGameUserSettingsIni);
		Now.Mouse = FMath::Clamp(Now.Mouse, 10, 300);
		Now.Music = FMath::Clamp(Now.Music, 0, 100);
	}
	return Now;
}

void FTBSSettings::Save()
{
	if (!GConfig) return;
	GConfig->SetInt(Section, TEXT("Mouse"), Mouse, GGameUserSettingsIni);
	GConfig->SetInt(Section, TEXT("Music"), Music, GGameUserSettingsIni);
	GConfig->SetBool(Section, TEXT("Sound"), bSound, GGameUserSettingsIni);
	GConfig->SetBool(Section, TEXT("VSync"), bVSync, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void FTBSSettings::Apply(const UObject* Context) const
{
	if (const UWorld* World = Context ? Context->GetWorld() : nullptr)
		if (FAudioDeviceHandle Device = World->GetAudioDevice()) Device->SetTransientPrimaryVolume(bSound ? 1 : 0);
	// A measuring run must not wait for the screen.
	FString Ignored;
	if (FParse::Value(FCommandLine::Get(), TEXT("TBSPerf="), Ignored)) return;
	if (IConsoleVariable* Sync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))) Sync->Set(bVSync ? 1 : 0, ECVF_SetByGameSetting);
}
