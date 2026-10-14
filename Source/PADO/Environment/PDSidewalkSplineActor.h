#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDSidewalkSplineActor.generated.h"

class USplineComponent;
class UStaticMeshComponent;

/** Repeats tiles along a spline, with an integer number of columns. */
UCLASS(Blueprintable)
class PADO_API APDSidewalkSplineActor : public AActor
{
	GENERATED_BODY()

public:
	APDSidewalkSplineActor();
	virtual void OnConstruction(const FTransform& Transform) override;
#if WITH_EDITOR
	virtual void PostEditUndo() override;
#endif

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sidewalk")
	TObjectPtr<USplineComponent> TileSpline;

	/** Hidden input component: set its mesh, materials and scale in the BP. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sidewalk")
	TObjectPtr<UStaticMeshComponent> TileSource;

	/** Number of tiles across the path. The strip is centered on the spline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk", meta = (ClampMin = "1", ClampMax = "128"))
	int32 WidthCount = 1;

	/** Zero uses the scaled mesh length; a positive value is the repeat pitch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk", meta = (ClampMin = "0", Units = "cm"))
	float LengthSpacing = 0.0f;

	/** Zero uses the scaled mesh width. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk", meta = (ClampMin = "0", Units = "cm"))
	float WidthSpacing = 0.0f;

	/** Places each mesh pivot at the spline sample without tile-center or bounds offsets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk")
	bool bUseMeshPivotPlacement = false;

	/** Shrinks the final row along its forward axis to fit an open spline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk")
	bool bFitLastRowToSplineEnd = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk")
	bool bMeshForwardIsY = false;

	/** Rotates the mesh around the path's forward axis. 90 degrees lays a wall flat. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk", meta = (Units = "deg"))
	float MeshRoll = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk", meta = (Units = "cm"))
	float HeightOffset = 0.0f;

	/** Moves the strip sideways relative to the spline, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk", meta = (Units = "cm"))
	float SideOffset = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk")
	bool bEnableCollision = true;

	/** Stops preview generation after baking, to avoid duplicate surfaces. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sidewalk")
	bool bGenerateTiles = true;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Sidewalk")
	void BuildTiles();

	/** Editor only. Leaves individual StaticMeshActors and disables the preview. */
	UFUNCTION(CallInEditor, Category = "Sidewalk")
	void BakeToIndividualActors();

private:
	void ClearGeneratedTiles();
};
