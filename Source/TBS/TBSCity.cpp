#include "TBSCity.h"

#include "Animation/AnimSequence.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"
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

TConstArrayView<FTBSPlace> ATBSCity::Places()
{
	static const FTBSPlace All[] = {
		{ TEXT("seattle"), TEXT("Seattle"), TEXT("L_Seattle"), TEXT("Westlake Park"), TEXT("park") },
		{ TEXT("warsaw"), TEXT("Warsaw"), TEXT("L_Warsaw"), TEXT("Pi\u0142sudski Square"), TEXT("square") },
		{ TEXT("moscow"), TEXT("Moscow"), TEXT("L_Moscow"), TEXT("Revolution Square"), TEXT("square") },
		{ TEXT("berlin"), TEXT("Berlin"), TEXT("L_Berlin"), TEXT("Pariser Platz"), TEXT("square") },
		{ TEXT("paris"), TEXT("Paris"), TEXT("L_Paris"), TEXT("the court of the Louvre"), TEXT("palace") },
		{ TEXT("midtown"), TEXT("New York  \u00B7  Midtown"), TEXT("L_Midtown"), TEXT("Bryant Park"), TEXT("park") } };
	return All;
}

const FTBSPlace* ATBSCity::Place() const
{
	return bSeeded ? nullptr : Places().FindByPredicate([this](const FTBSPlace& One) { return Id == One.Id; });
}

const TArray<int32>& ATBSCity::Close(const FVector2D& Where) const
{
	if (OutOf != Sites.Num() || FVector2D::DistSquared(Where, Asked) > 100)
	{
		OutOf = Sites.Num();
		Asked = Where;
		FoundSites.Reset();
		for (int32 Index = 0; Index < Sites.Num(); ++Index) if (Sites[Index].Distance(Where) < 110) FoundSites.Add(Index);
	}
	return FoundSites;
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

/** The packs' effects come in every size. This makes 1 fit a street fight. */
static float Fitting(FName Name)
{
	static const TMap<FName, float> Sizes = { { TEXT("vortex_void"), 0.25f }, { TEXT("vortex_space"), 0.25f }, { TEXT("wave_blood"), 0.45f }, { TEXT("wave_blue"), 0.45f },
		{ TEXT("curse"), 0.6f }, { TEXT("raise"), 0.6f }, { TEXT("plague"), 0.7f }, { TEXT("heal"), 0.6f }, { TEXT("regen"), 0.7f }, { TEXT("doze"), 0.6f }, { TEXT("puff"), 0.7f }, { TEXT("boom_big"), 0.6f } };
	const float* Found = Sizes.Find(Name);
	return Found ? *Found : 1;
}

UNiagaraComponent* ATBSCity::Effect(FName Name, const FVector& Place, const FRotator& Turn, float Scale) const
{
	const TObjectPtr<UNiagaraSystem>* System = Effects.Find(Name);
	if (!System) UE_LOG(LogTemp, Warning, TEXT("no effect called %s"), *Name.ToString());
	UNiagaraComponent* Shown = System ? UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System->Get(), Place, Turn, FVector(Scale * Fitting(Name))) : nullptr;
	if (!Shown) return nullptr;
	// Some of the packs' bursts start over for ever. Nothing that happens once may last longer than this.
	const TWeakObjectPtr<UNiagaraComponent> Weak = Shown;
	FTimerHandle Ending, Gone;
	GetWorldTimerManager().SetTimer(Ending, [Weak] { if (Weak.IsValid()) Weak->Deactivate(); }, 0.9f, false);
	GetWorldTimerManager().SetTimer(Gone, [Weak] { if (Weak.IsValid()) Weak->DestroyComponent(); }, 2.6f, false);
	return Shown;
}

UNiagaraComponent* ATBSCity::Leave(FName Name, const FVector& Place, float Scale) const
{
	return Wear(Name, nullptr, Place, Scale);
}

UNiagaraComponent* ATBSCity::Wear(FName Name, USceneComponent* On, const FVector& Offset, float Scale) const
{
	const TObjectPtr<UNiagaraSystem>* System = Effects.Find(Name);
	if (!System) UE_LOG(LogTemp, Warning, TEXT("no effect called %s"), *Name.ToString());
	if (System && !On) return UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System->Get(), Offset, FRotator::ZeroRotator, FVector(Scale * Fitting(Name)), false);
	UNiagaraComponent* Shown = System ? UNiagaraFunctionLibrary::SpawnSystemAttached(System->Get(), On, NAME_None, Offset, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false) : nullptr;
	if (Shown) Shown->SetRelativeScale3D(FVector(Scale * Fitting(Name)));
	return Shown;
}
