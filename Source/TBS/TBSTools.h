#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TBSTools.generated.h"

class UMaterialInterface;
class UPhysicsAsset;
class USkeletalMesh;
class UStaticMesh;

/** What the pipeline's Python scripts cannot do on their own. Every function does nothing outside the editor. */
UCLASS()
class UTBSTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Create or replace a static mesh asset from triangles in centimetres. Path is like /Game/Derived/Seattle/SM_Road.
	 * Faces that look up get the Top material when there is one.
	 * A triangle faces the side that (b - a) x (c - a) points to. Colliding meshes are walked on triangle by triangle.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static UStaticMesh* BuildMesh(const FString& Path, const TArray<FVector>& Points, const TArray<int32>& Triangles,
		const TArray<FVector2D>& UVs, UMaterialInterface* Material, bool bNanite, bool bCollide, UMaterialInterface* Top = nullptr);

	/**
	 * The same from a file that city_layout.py wrote: two counts, points, UVs in metres, triangles and a surface for each.
	 * Every surface has a material, and a scale that turns metres into its UVs.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static UStaticMesh* BuildMeshFile(const FString& Path, const FString& File, const TArray<UMaterialInterface*>& Materials, const TArray<float>& Scales, bool bNanite, bool bCollide);

	/** Read the buildings that city_layout.py describes into the city. Returns how many. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static int32 LoadSites(class ATBSCity* City, const FString& File);

	/** Read its pavements, driving routes and traffic lights, which city_layout.py works out as well. Returns how many routes. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static int32 LoadStreets(class ATBSCity* City, const FString& File);

	/** Open an empty map, either plain or one that streams. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static bool NewMap(bool bStreams);

	/**
	 * Set up streaming in the open map, with squares of this many centimetres loaded within a distance of the player.
	 * Call it on an empty map.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static bool Stream(int32 Square, int32 Distance);

	/** Mark the box that enemies can find their way through, then work the paths out. Returns true if there are any. AsYouPlay keeps working them out in the game. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static bool BuildPaths(const FVector& Centre, const FVector& HalfSize, bool bAsYouPlay = false);

	/** Physics bodies for a character that came without any, as an asset of ours. The mesh itself is not changed. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static UPhysicsAsset* BuildBody(const FString& Path, USkeletalMesh* Mesh);

	/** How many flat pictures Lumen keeps of a mesh for bounced light. None suits trees, whose leaves come out black. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	static bool SetLumenCards(UStaticMesh* Mesh, int32 Count);
};
