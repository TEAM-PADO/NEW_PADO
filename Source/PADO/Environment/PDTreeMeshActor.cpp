#include "PDTreeMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneComponent.h"

APDTreeMeshActor::APDTreeMeshActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetReplicates(false);
	TreeRoot = CreateDefaultSubobject<USceneComponent>(TEXT("TreeRoot"));
	SetRootComponent(TreeRoot);
	TreeRoot->SetMobility(EComponentMobility::Static);
	TreeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TreeMesh"));
	TreeMesh->SetupAttachment(TreeRoot);
	TreeMesh->SetMobility(EComponentMobility::Static);
	TreeMesh->SetCollisionProfileName(TEXT("BlockAll"));
}

void APDTreeMeshActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	// Placement comes from the actor/PCG transform, never an additional mesh-component multiplier.
	TreeMesh->SetRelativeTransform(FTransform::Identity);
}
