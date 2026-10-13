#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDTreeMeshActor.generated.h"

class UStaticMeshComponent;
class USceneComponent;

/** A reusable tree actor. Configure the mesh in a child BP; no destruction yet. */
UCLASS(Blueprintable)
class PADO_API APDTreeMeshActor : public AActor
{
	GENERATED_BODY()

public:
	APDTreeMeshActor();
	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tree")
	TObjectPtr<USceneComponent> TreeRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tree")
	TObjectPtr<UStaticMeshComponent> TreeMesh;
};
