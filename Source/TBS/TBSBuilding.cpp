#include "TBSBuilding.h"

#include "TBSCity.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/RectLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "TBSInteriors.h"

namespace
{
	bool AllowsInstances(const UStaticMesh* Mesh)
	{
		for (const FStaticMaterial& Slot : Mesh->GetStaticMaterials())
		{
			const UMaterial* Base = Slot.MaterialInterface ? Slot.MaterialInterface->GetMaterial() : nullptr;
			if (Base && !Base->GetUsageByFlag(MATUSAGE_InstancedStaticMeshes)) return false;
		}
		return true;
	}
}

ATBSBuilding::ATBSBuilding()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
}

void ATBSBuilding::SetMovable()
{
	RootComponent->SetMobility(EComponentMobility::Movable);
}

UInstancedStaticMeshComponent* ATBSBuilding::AddPieces(UStaticMesh* Mesh, const TArray<FTransform>& Places, UMaterialInterface* Material, bool bCollide, bool bMoves)
{
	if (!Mesh || Places.IsEmpty()) return nullptr;
	Modify();
	const EComponentMobility::Type Mobility = bMoves ? EComponentMobility::Movable : RootComponent->Mobility.GetValue();
	if (!Material && Places.Num() <= 40 && !AllowsInstances(Mesh))
	{
		// Some pack materials are not compiled for instances and would show the grey checkerboard.
		for (const FTransform& Place : Places)
		{
			UStaticMeshComponent* Single = NewObject<UStaticMeshComponent>(
				this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), Mesh->GetFName()), RF_Transactional);
			Single->CreationMethod = EComponentCreationMethod::Instance;
			Single->SetMobility(Mobility);
			Single->SetupAttachment(RootComponent);
			Single->SetRelativeTransform(Place);
			Single->SetStaticMesh(Mesh);
			if (!bCollide)
			{
				Single->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Single->SetCanEverAffectNavigation(false);
			}
			AddInstanceComponent(Single);
			Single->RegisterComponent();
		}
		return nullptr;
	}
	UInstancedStaticMeshComponent* Pieces = NewObject<UInstancedStaticMeshComponent>(
		this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), Mesh->GetFName()), RF_Transactional);
	Pieces->CreationMethod = EComponentCreationMethod::Instance;
	Pieces->SetMobility(Mobility);
	Pieces->SetupAttachment(RootComponent);
	Pieces->SetStaticMesh(Mesh);
	if (Material)
	{
		for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot) Pieces->SetMaterial(Slot, Material);
	}
	if (!bCollide)
	{
		Pieces->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Pieces->SetCanEverAffectNavigation(false);
	}
	AddInstanceComponent(Pieces);
	Pieces->AddInstances(Places, false);
	Pieces->RegisterComponent();
	return Pieces;
}

ULightComponent* ATBSBuilding::AddLight(const FVector& Place, const FVector2D& Size, float Lumens, float Reach)
{
	Modify();
	URectLightComponent* Light = NewObject<URectLightComponent>(
		this, MakeUniqueObjectName(this, URectLightComponent::StaticClass()), RF_Transactional);
	Light->CreationMethod = EComponentCreationMethod::Instance;
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(RootComponent);
	Light->SetRelativeLocationAndRotation(Place, FRotator(-90, 0, 0));
	Light->SetIntensityUnits(ELightUnits::Lumens);
	Light->SetIntensity(Lumens);
	Light->SetAttenuationRadius(Reach);
	// Turned down like this, the panel's width runs along Y and its height along X.
	Light->SetSourceWidth(Size.Y);
	Light->SetSourceHeight(Size.X);
	Light->SetUseTemperature(true);
	Light->SetTemperature(5200);
	AddInstanceComponent(Light);
	Light->RegisterComponent();
	return Light;
}

void ATBSBuilding::AddCollision(UStaticMesh* Mesh, const FVector& Place)
{
	AddBlocks(Mesh, { FTransform(Place) });
}

void ATBSBuilding::AddShore(UStaticMesh* Mesh)
{
	AddBlocks(Mesh, { FTransform::Identity }, true);
}

void ATBSBuilding::AddBlocks(UStaticMesh* Mesh, const TArray<FTransform>& Places, bool bWater)
{
	// Naming a material keeps them in one component, which is then hidden as a whole.
	if (UInstancedStaticMeshComponent* Pieces = AddPieces(Mesh, Places, UMaterial::GetDefaultMaterial(MD_Surface)))
	{
		Pieces->SetVisibility(false);
		Pieces->SetHiddenInGame(true);
		Pieces->SetCastShadow(false);
		Pieces->SetCollisionProfileName(TEXT("BlockAll"));
		if (bWater)
		{
			Pieces->SetCollisionObjectType(TBSWater);
			Pieces->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
			Pieces->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		}
		// It must not block the light that Lumen traces either.
		Pieces->SetAffectDynamicIndirectLighting(false);
		Pieces->SetVisibleInRayTracing(false);
	}
}

void ATBSBuilding::SetPresent(bool bPresent)
{
	SetActorHiddenInGame(!bPresent);
	SetActorEnableCollision(bPresent);
}

UInstancedStaticMeshComponent* ATBSBuilding::AddPacked(UStaticMesh* Mesh, const TArray<float>& Numbers, FName Kind, UMaterialInterface* Material, bool bCollide)
{
	TArray<FTransform> Places;
	Places.Reserve(Numbers.Num() / 7);
	for (int32 At = 0; At + 6 < Numbers.Num(); At += 7)
		Places.Emplace(FRotator(0, Numbers[At + 3], 0), FVector(Numbers[At], Numbers[At + 1], Numbers[At + 2]) * 100, FVector(Numbers[At + 4], Numbers[At + 5], Numbers[At + 6]));
	UInstancedStaticMeshComponent* Pieces = AddPieces(Mesh, Places, Material, bCollide);
	if (Pieces && !Kind.IsNone()) Pieces->ComponentTags.Add(Kind);
	return Pieces;
}

void ATBSBuilding::SetShares(UInstancedStaticMeshComponent* Pieces, const TArray<int32>& Counts)
{
	if (!Pieces) return;
	FTBSShares& One = Shares.AddDefaulted_GetRef();
	One.Pieces = Pieces;
	One.Counts = Counts;
}

void ATBSBuilding::BeginPlay()
{
	Super::BeginPlay();
	if (Sites.Num()) if (UTBSInteriors* Rooms = UTBSInteriors::Get(this)) Rooms->Arrive(this);
}

void ATBSBuilding::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Sites.Num()) if (UTBSInteriors* Rooms = UTBSInteriors::Get(this)) Rooms->Leave(this);
	Super::EndPlay(Reason);
}

void ATBSBuilding::HideStorey(int32 Site, float From, float To)
{
	if (Site == HiddenSite && From == HiddenFrom && To == HiddenTo) return;
	ShowStorey();
	HiddenSite = Site;
	HiddenFrom = From;
	HiddenTo = To;
	const auto Hide = [this, From, To](UInstancedStaticMeshComponent* Pieces, int32 First, int32 End)
	{
		FHidden Away{ Pieces };
		for (int32 Index = First; Index < End; ++Index)
		{
			FTransform Place;
			Pieces->GetInstanceTransform(Index, Place);
			if (Place.GetLocation().Z < From - 5 || Place.GetLocation().Z >= To - 5) continue;
			Away.Which.Add(Index);
			Away.Places.Add(Place);
			Place.SetScale3D(FVector(0.0001));
			Pieces->UpdateInstanceTransform(Index, Place, false, false, true);
		}
		if (Away.Which.IsEmpty()) return;
		Pieces->MarkRenderStateDirty();
		Hidden.Add(MoveTemp(Away));
	};
	if (Shares.Num())
	{
		for (const FTBSShares& One : Shares)
		{
			if (!One.Pieces || !One.Pieces->ComponentHasTag(TEXT("Facade"))) continue;
			int32 First = 0;
			for (int32 At = 0; At + 1 < One.Counts.Num(); At += 2)
			{
				if (One.Counts[At] == Site) Hide(One.Pieces, First, First + One.Counts[At + 1]);
				First += One.Counts[At + 1];
			}
		}
		return;
	}
	TInlineComponentArray<UInstancedStaticMeshComponent*> All(this);
	for (UInstancedStaticMeshComponent* Pieces : All) if (Pieces->ComponentHasTag(TEXT("Facade"))) Hide(Pieces, 0, Pieces->GetInstanceCount());
}

void ATBSBuilding::ShowStorey()
{
	for (const FHidden& Away : Hidden)
	{
		UInstancedStaticMeshComponent* Pieces = Away.Pieces.Get();
		if (!Pieces) continue;
		for (int32 Index = 0; Index < Away.Which.Num(); ++Index) Pieces->UpdateInstanceTransform(Away.Which[Index], Away.Places[Index], false, false, true);
		Pieces->MarkRenderStateDirty();
	}
	Hidden.Reset();
	HiddenSite = INDEX_NONE;
	HiddenFrom = HiddenTo = -1;
}

ATBSFar::ATBSFar()
{
	RootComponent = Plain = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Plain"));
	Plain->SetMobility(EComponentMobility::Static);
}

void ATBSFar::BeginPlay()
{
	Super::BeginPlay();
	if (UTBSInteriors* Rooms = UTBSInteriors::Get(this)) Rooms->Stand(this, true);
}

void ATBSFar::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UTBSInteriors* Rooms = UTBSInteriors::Get(this)) Rooms->Stand(this, false);
	Super::EndPlay(Reason);
}

void ATBSFar::SetShown(bool bShown) { Plain->SetVisibility(bShown); }
bool ATBSFar::IsShown() const { return Plain->IsVisible(); }

void ATBSFar::Show(UStaticMesh* Mesh)
{
	Plain->SetStaticMesh(Mesh);
	Plain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Plain->SetCanEverAffectNavigation(false);
}

#if WITH_EDITOR
void ATBSBuilding::GetStreamingBounds(FBox& Runtime, FBox& Editor) const
{
	Super::GetStreamingBounds(Runtime, Editor);
	if (StreamBox.IsValid) Runtime = Editor = StreamBox;
}

#endif
