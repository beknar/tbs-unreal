#include "TBSTools.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "TBSCity.h"

#if WITH_EDITOR
#include "ActorFactories/ActorFactory.h"
#include "AssetCompilingManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Builders/CubeBuilder.h"
#include "Editor.h"
#include "JsonObjectConverter.h"
#include "WorldPartition/RuntimeHashSet/RuntimePartitionLHGrid.h"
#include "WorldPartition/RuntimeHashSet/WorldPartitionRuntimeHashSet.h"
#include "WorldPartition/WorldPartition.h"
#include "MeshDescription.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/FileHelper.h"
#include "PhysicsAssetUtils.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#endif

UStaticMesh* UTBSTools::BuildMesh(const FString& Path, const TArray<FVector>& Points, const TArray<int32>& Triangles,
	const TArray<FVector2D>& UVs, UMaterialInterface* Material, bool bNanite, bool bCollide, UMaterialInterface* Top)
{
#if WITH_EDITOR
	if (Points.IsEmpty() || Points.Num() != UVs.Num() || Triangles.Num() % 3) return nullptr;
	const FString Name = FPaths::GetBaseFilename(Path);
	UPackage* Package = CreatePackage(*Path);
	Package->FullyLoad();
	UStaticMesh* Mesh = FindObject<UStaticMesh>(Package, *Name);
	const bool bNew = !Mesh;
	if (bNew) Mesh = NewObject<UStaticMesh>(Package, *Name, RF_Public | RF_Standalone);

	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	const FPolygonGroupID Group = Description.CreatePolygonGroup();
	Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Surface");
	const FPolygonGroupID Up = Top ? Description.CreatePolygonGroup() : Group;
	if (Top) Attributes.GetPolygonGroupMaterialSlotNames()[Up] = TEXT("Top");
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector2f> Corners = Attributes.GetVertexInstanceUVs();
	Description.ReserveNewVertices(Points.Num());
	Description.ReserveNewVertexInstances(Triangles.Num());
	Description.ReserveNewTriangles(Triangles.Num() / 3);
	TArray<FVertexID> Vertices;
	Vertices.Reserve(Points.Num());
	for (const FVector& Point : Points)
	{
		const FVertexID Vertex = Description.CreateVertex();
		Positions[Vertex] = FVector3f(Point);
		Vertices.Add(Vertex);
	}
	for (int32 Index = 0; Index < Triangles.Num(); Index += 3)
	{
		// Unreal's front faces wind the other way round.
		const int32 Order[3] = { Triangles[Index], Triangles[Index + 2], Triangles[Index + 1] };
		const FVector Cross = FVector::CrossProduct(Points[Order[2]] - Points[Order[0]], Points[Order[1]] - Points[Order[0]]);
		if (Cross.SizeSquared() < 1.0) continue;
		FVertexInstanceID Instances[3];
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			Instances[Corner] = Description.CreateVertexInstance(Vertices[Order[Corner]]);
			Corners.Set(Instances[Corner], 0, FVector2f(UVs[Order[Corner]]));
		}
		Description.CreateTriangle(Cross.Z > 0.7 * Cross.Size() ? Up : Group, Instances);
	}
	if (Description.Triangles().Num() == 0) return nullptr;

	TArray<FStaticMaterial> Slots = { FStaticMaterial(Material, TEXT("Surface"), TEXT("Surface")) };
	if (Top) Slots.Add(FStaticMaterial(Top, TEXT("Top"), TEXT("Top")));
	Mesh->SetStaticMaterials(Slots);
	FMeshNaniteSettings Nanite = Mesh->GetNaniteSettings();
	Nanite.bEnabled = bNanite;
	Mesh->SetNaniteSettings(Nanite);
	// Distance fields are for Lumen's software tracing. This game traces in hardware, and thousands of walls take
	// the editor many minutes to work out. Lumen's surface cards are made all the same.
	Mesh->SetNumSourceModels(1);
	Mesh->GetSourceModel(0).BuildSettings.DistanceFieldResolutionScale = 0;
	UStaticMesh::FBuildMeshDescriptionsParams Build;
	Build.bCommitMeshDescription = true;
	if (!Mesh->BuildFromMeshDescriptions({ &Description }, Build)) return nullptr;
	Mesh->CreateBodySetup();
	Mesh->GetBodySetup()->CollisionTraceFlag = bCollide ? CTF_UseComplexAsSimple : CTF_UseDefault;
	Mesh->GetBodySetup()->DefaultInstance.SetCollisionProfileName(bCollide ? TEXT("BlockAll") : TEXT("NoCollision"));
	Mesh->GetBodySetup()->InvalidatePhysicsData();
	Mesh->GetBodySetup()->CreatePhysicsMeshes();
	Mesh->MarkPackageDirty();
	if (bNew) FAssetRegistryModule::AssetCreated(Mesh);
	return Mesh;
#else
	return nullptr;
#endif
}

bool UTBSTools::BuildPaths(const FVector& Centre, const FVector& HalfSize, bool bAsYouPlay)
{
#if WITH_EDITOR
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World) return false;
	ANavMeshBoundsVolume* Volume = World->SpawnActor<ANavMeshBoundsVolume>(Centre, FRotator::ZeroRotator);
	UCubeBuilder* Cube = NewObject<UCubeBuilder>();
	Cube->X = HalfSize.X * 2;
	Cube->Y = HalfSize.Y * 2;
	Cube->Z = HalfSize.Z * 2;
	UActorFactory::CreateBrushForVolumeActor(Volume, Cube);
	if (!UNavigationSystemV1::GetCurrent(World)) FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
	if (!Navigation) return false;
	Navigation->OnNavigationBoundsUpdated(Volume);
	// The editor holds paths back while assets load, and lets go on a later tick that a script never reaches.
	// Finish that work here, so the paths see every mesh.
	FlushAsyncLoading();
	FAssetCompilingManager::Get().FinishAllCompilation();
	Navigation->RemoveNavigationBuildLock(ENavigationBuildLock::AsyncLoadLock, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
	Navigation->Tick(0);                         // takes in the new bounds and everything placed so far
	Navigation->Build();
	ARecastNavMesh* Mesh = Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance());
	if (Mesh && bAsYouPlay)
		if (FProperty* When = Mesh->GetClass()->FindPropertyByName(TEXT("RuntimeGeneration")))
			*When->ContainerPtrToValuePtr<ERuntimeGenerationType>(Mesh) = ERuntimeGenerationType::Dynamic;
	UE_LOG(LogTemp, Display, TEXT("paths: %d tiles"), Mesh ? Mesh->GetNavMeshTilesCount() : -1);
	return Mesh && (bAsYouPlay || Mesh->GetNavMeshTilesCount() > 0);
#else
	return false;
#endif
}

UPhysicsAsset* UTBSTools::BuildBody(const FString& Path, USkeletalMesh* Mesh)
{
#if WITH_EDITOR
	if (!Mesh) return nullptr;
	UPackage* Package = CreatePackage(*Path);
	UPhysicsAsset* Asset = NewObject<UPhysicsAsset>(Package, *FPaths::GetBaseFilename(Path), RF_Public | RF_Standalone);
	FPhysAssetCreateParams Make;
	Make.MinBoneSize = 12;
	FText Problem;
	if (!FPhysicsAssetUtils::CreateFromSkeletalMesh(Asset, Mesh, Make, Problem, false, false))
	{
		UE_LOG(LogTemp, Error, TEXT("no physics bodies: %s"), *Problem.ToString());
		return nullptr;
	}
	Asset->SetPreviewMesh(Mesh, false);
	Asset->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Asset);
	return Asset;
#else
	return nullptr;
#endif
}

bool UTBSTools::SetLumenCards(UStaticMesh* Mesh, int32 Count)
{
#if WITH_EDITOR
	if (!Mesh || Mesh->GetNumSourceModels() == 0) return false;
	FMeshBuildSettings& Settings = Mesh->GetSourceModel(0).BuildSettings;
	if (Settings.MaxLumenMeshCards == Count) return false;
	Mesh->Modify();
	Settings.MaxLumenMeshCards = Count;
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

int32 UTBSTools::LoadSites(ATBSCity* City, const FString& File)
{
#if WITH_EDITOR
	FString Text;
	if (!City || !FFileHelper::LoadFileToString(Text, *File)) return 0;
	City->Modify();
	City->Sites.Reset();
	FText Problem;
	if (!FJsonObjectConverter::JsonArrayStringToUStruct(Text, &City->Sites, 0, 0, false, &Problem))
	{
		UE_LOG(LogTemp, Error, TEXT("sites: %s"), *Problem.ToString());
		return 0;
	}
	return City->Sites.Num();
#else
	return 0;
#endif
}

int32 UTBSTools::LoadStreets(ATBSCity* City, const FString& File)
{
#if WITH_EDITOR
	FString Text;
	if (!City || !FFileHelper::LoadFileToString(Text, *File)) return 0;
	City->Modify();
	FText Problem;
	City->Streets = FTBSStreets();
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Text, &City->Streets, 0, 0, false, &Problem))
	{
		UE_LOG(LogTemp, Error, TEXT("streets: %s"), *Problem.ToString());
		return 0;
	}
	return City->Streets.Routes.Num();
#else
	return 0;
#endif
}

bool UTBSTools::NewMap(bool bStreams)
{
#if WITH_EDITOR
	return GEditor && GEditor->NewMap(bStreams) != nullptr;
#else
	return false;
#endif
}

bool UTBSTools::Stream(int32 Square, int32 Distance)
{
#if WITH_EDITOR
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	UWorldPartition* Partition = World ? World->GetWorldPartition() : nullptr;
	if (!Partition) return false;
	// Buildings bring their own distant twins, so the engine's generated ones are not wanted.
	Partition->SetDefaultHLODLayer(nullptr);
	UWorldPartitionRuntimeHashSet* Hash = nullptr;
	ForEachObjectWithOuter(Partition, [&Hash](UObject* Inner) { if (UWorldPartitionRuntimeHashSet* Found = Cast<UWorldPartitionRuntimeHashSet>(Inner)) Hash = Found; });
	if (!Hash || Hash->GetRuntimePartitionNames().IsEmpty()) return false;
	URuntimePartitionLHGrid* Grid = Cast<URuntimePartitionLHGrid>(Hash->GetRuntimePartition(Hash->GetRuntimePartitionNames()[0]));
	if (!Grid) return false;
	Grid->LoadingRange = Distance;
	const FUInt32Property* Size = FindFProperty<FUInt32Property>(Grid->GetClass(), TEXT("CellSize"));
	FBoolProperty* Flat = FindFProperty<FBoolProperty>(Grid->GetClass(), TEXT("bIs2D"));
	if (!Size || !Flat) return false;
	Size->SetPropertyValue_InContainer(Grid, Square);
	Flat->SetPropertyValue_InContainer(Grid, true);
	Hash->OnRuntimePartitionChanged(Grid);
	Partition->SetEnableStreaming(true);
	return true;
#else
	return false;
#endif
}
