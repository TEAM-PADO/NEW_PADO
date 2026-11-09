#pragma once

#include "CoreMinimal.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "PDStationScatterActor.generated.h"

/** Keep the instanced draw batches, but measure texture demand at each actual piece. */
UCLASS(ClassGroup = (PADO), meta = (BlueprintSpawnableComponent))
class PADO_API UPDStationScatterComponent : public UHierarchicalInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	virtual void GetStreamingRenderAssetInfo(FStreamingTextureLevelContext& LevelContext,
		TArray<FStreamingRenderAssetPrimitiveInfo>& OutStreamingRenderAssets) const override;
};

/** Static station debris with editable instances and no per-frame gameplay work. */
UCLASS(Blueprintable)
class PADO_API APDStationScatterActor : public AActor
{
	GENERATED_BODY()

public:
	APDStationScatterActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Station|Scatter")
	TObjectPtr<UPDStationScatterComponent> Instances;
};
