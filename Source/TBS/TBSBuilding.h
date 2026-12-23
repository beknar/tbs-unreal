#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TBSBuilding.generated.h"

class UInstancedStaticMeshComponent;
class ULightComponent;
class UMaterialInterface;
class UStaticMesh;

/**
 * A building, room or street assembled from pieces, one instanced component per mesh and material.
 * The pipeline works the layout out in the editor and saves it with the map. Seeded cities and rooms do it as you play.
 */
UCLASS()
class ATBSBuilding : public AActor
{
	GENERATED_BODY()

public:
	ATBSBuilding();

	/** Which of the city's sites this is the outside of. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") int32 Site = INDEX_NONE;
	/** The box that decides which part of the map this streams in with. Its distant twin has the same one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") FBox StreamBox = FBox(ForceInit);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
#if WITH_EDITOR
	virtual void GetStreamingBounds(FBox& Runtime, FBox& Editor) const override;
#endif

	/** Call before adding anything to a room that travels. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void SetMovable();

	/** Add copies of a mesh, placed relative to the building. Material replaces every slot when given. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	UInstancedStaticMeshComponent* AddPieces(UStaticMesh* Mesh, const TArray<FTransform>& Places, UMaterialInterface* Material = nullptr, bool bCollide = true, bool bMoves = false);

	/**
	 * The same from plain numbers, which scripts can hand over quickly: x, y, z in metres, yaw, and the scale along x, y and z.
	 * Kind is Facade for the outer wall of a storey, Slab for a floor, or nothing.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	UInstancedStaticMeshComponent* AddPacked(UStaticMesh* Mesh, const TArray<float>& Numbers, FName Kind, UMaterialInterface* Material = nullptr, bool bCollide = false);

	/** A ceiling panel of so many lumens that shines down. Size is in centimetres along the building's X and Y. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	ULightComponent* AddLight(const FVector& Place, const FVector2D& Size, float Lumens, float Reach);

	/** Blocks movement, the camera and bullets, but is never drawn. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void AddCollision(UStaticMesh* Mesh, const FVector& Place = FVector::ZeroVector);

	/** The same for the edge of deep water, which only stops people. */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void AddShore(UStaticMesh* Mesh);

	/** The same for many places at once, for example plain boxes. */
	void AddBlocks(UStaticMesh* Mesh, const TArray<FTransform>& Places, bool bWater = false);

	/** Show the building and let it block, or neither. */
	void SetPresent(bool bPresent);

	/** Take away the outer wall between two heights in centimetres, or put it back. */
	void HideStorey(float From, float To);
	void ShowStorey();
	/** Whether the floors are there. A lift on its way passes through them. */
	void SetSlabs(bool bThere);

private:
	struct FHidden { TWeakObjectPtr<UInstancedStaticMeshComponent> Pieces; TArray<int32> Which; TArray<FTransform> Places; };
	TArray<FHidden> Hidden;
	float HiddenFrom = -1, HiddenTo = -1;
	bool bSlabs = true;
};

/** A building seen from far away: one plain block, always there, that gives way while the real one is streamed in. */
UCLASS()
class ATBSFar : public AActor
{
	GENERATED_BODY()

public:
	ATBSFar();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS") int32 Site = INDEX_NONE;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION(BlueprintCallable, Category = "TBS")
	void Show(UStaticMesh* Mesh);
	void SetShown(bool bShown);
	bool IsShown() const;

private:
	UPROPERTY(VisibleAnywhere, Category = "TBS") TObjectPtr<class UStaticMeshComponent> Block;
};
