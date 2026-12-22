#include "TBSCity.h"

#include "Animation/AnimSequence.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"

ATBSCity* ATBSCity::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	if (!World) return nullptr;
	static TWeakObjectPtr<ATBSCity> Last;
	if (Last.IsValid() && Last->GetWorld() == World) return Last.Get();
	for (TActorIterator<ATBSCity> It(World); It; ++It)
	{
		Last = *It;
		return *It;
	}
	return nullptr;
}

void ATBSCity::BeginPlay()
{
	Super::BeginPlay();
	for (FTBSSite& Site : Sites) Site.Settle();
}

void ATBSCity::Around(const FVector2D& Where, const TArray<int32>*& NearRoads, const TArray<int32>*& NearParks) const
{
	if (FVector2D::DistSquared(Where, Looked) > FMath::Square(2500.0))
	{
		constexpr double Reach = 9500;
		Looked = Where;
		FoundRoads.Reset();
		FoundParks.Reset();
		for (int32 Index = 0; Index < Roads.Num(); ++Index)
		{
			const FVector4& Line = Roads[Index];
			if (FMath::PointDistToSegment(FVector(Where, 0), FVector(Line.X, Line.Y, 0), FVector(Line.Z, Line.W, 0)) < Reach) FoundRoads.Add(Index);
		}
		for (int32 Index = 0; Index + 2 < Parks.Num(); Index += 3)
			for (int32 Corner = 0; Corner < 3; ++Corner)
				if (FVector2D::Distance(Parks[Index + Corner], Where) < Reach)
				{
					FoundParks.Add(Index);
					break;
				}
	}
	NearRoads = &FoundRoads;
	NearParks = &FoundParks;
}

UAnimSequence* ATBSCity::Clip(FName Name) const
{
	const TObjectPtr<UAnimSequence>* Found = Clips.Find(Name);
	ensureMsgf(Found, TEXT("no clip called %s"), *Name.ToString());
	return Found ? Found->Get() : nullptr;
}

void ATBSCity::Play(FName Name, float Volume, float Pitch) const
{
	if (const TObjectPtr<USoundWave>* Sound = Sounds.Find(Name)) UGameplayStatics::PlaySound2D(this, Sound->Get(), Volume, Pitch);
}

void ATBSCity::PlayAt(FName Name, const FVector& Place, float Volume, float Pitch) const
{
	static TStrongObjectPtr<USoundAttenuation> Fade;
	if (!Fade.IsValid())
	{
		Fade.Reset(NewObject<USoundAttenuation>());
		Fade->Attenuation.AttenuationShapeExtents = FVector(1000, 0, 0);
		Fade->Attenuation.FalloffDistance = 6000;
		Fade->Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::Inverse;
	}
	if (const TObjectPtr<USoundWave>* Sound = Sounds.Find(Name))
		UGameplayStatics::PlaySoundAtLocation(this, Sound->Get(), Place, Volume, Pitch, 0, Fade.Get());
}

void ATBSCity::Effect(FName Name, const FVector& Place, const FRotator& Turn, float Scale) const
{
	if (const TObjectPtr<UNiagaraSystem>* System = Effects.Find(Name))
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System->Get(), Place, Turn, FVector(Scale));
}
