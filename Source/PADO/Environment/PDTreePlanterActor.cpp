#include "PDTreePlanterActor.h"
#include "PDTreeMeshActor.h"
#include "Components/ChildActorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "PCGComponent.h"
#include "PCGGraph.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"

APDTreePlanterActor::APDTreePlanterActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetReplicates(false);
	PlanterRoot = CreateDefaultSubobject<USceneComponent>(TEXT("PlanterRoot"));
	SetRootComponent(PlanterRoot);
	PlanterRoot->SetMobility(EComponentMobility::Static);
	BorderSouth = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderSouth"));
	BorderNorth = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderNorth"));
	BorderWest = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderWest"));
	BorderEast = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderEast"));
	SoilBase = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SoilBase"));
	SoilSurface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SoilSurface"));
	for (UStaticMeshComponent* Mesh : {BorderSouth.Get(), BorderNorth.Get(), BorderWest.Get(), BorderEast.Get(), SoilBase.Get(), SoilSurface.Get()})
	{
		Mesh->SetupAttachment(PlanterRoot);
		Mesh->SetMobility(EComponentMobility::Static);
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	}
	SoilSurface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Tree = CreateDefaultSubobject<UChildActorComponent>(TEXT("Tree"));
	Tree->SetupAttachment(PlanterRoot);
	Tree->SetMobility(EComponentMobility::Static);
	GrassPCG = CreateDefaultSubobject<UPCGComponent>(TEXT("GrassPCG"));
	GrassPCG->GenerationTrigger = EPCGComponentGenerationTrigger::GenerateOnLoad;
}

void APDTreePlanterActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyStoredTree();
	GrassPCG->Seed = AppliedGrassSeed;
	if (GrassPCG->GetGraph() != GrassGraph)
	{
		GrassPCG->SetGraph(GrassGraph);
	}
}

void APDTreePlanterActor::ApplyPCGPlacement(FPCGPoint Point, const UPCGMetadata* Metadata)
{
	const FPCGMetadataAttribute<FSoftClassPath>* ClassAttribute = Metadata
		? Metadata->GetConstTypedAttribute<FSoftClassPath>(TEXT("TreeActorClass")) : nullptr;
	const FPCGMetadataAttribute<FTransform>* TransformAttribute = Metadata
		? Metadata->GetConstTypedAttribute<FTransform>(TEXT("TreeWorldTransform")) : nullptr;
	if (!ClassAttribute || !TransformAttribute)
	{
		ClearTree();
		return;
	}
	const FSoftClassPath ClassPath = ClassAttribute->GetValueFromItemKey(Point.MetadataEntry);
	UClass* Class = ClassPath.ResolveClass();
	if (!Class)
	{
		Class = ClassPath.TryLoadClass<APDTreeMeshActor>();
	}
	const FTransform WorldTransform = TransformAttribute->GetValueFromItemKey(Point.MetadataEntry);
	const FTransform ParentTransform = GetActorTransform();
	if (!Class || !Class->IsChildOf(APDTreeMeshActor::StaticClass()) || Class->HasAnyClassFlags(CLASS_Abstract) || WorldTransform.ContainsNaN()
		|| !WorldTransform.GetRotation().IsNormalized() || WorldTransform.GetScale3D().GetMin() <= UE_KINDA_SMALL_NUMBER
		|| ParentTransform.ContainsNaN() || ParentTransform.GetScale3D().GetMin() <= UE_KINDA_SMALL_NUMBER)
	{
		ClearTree();
		return;
	}
	AppliedTreeClass = Class;
	AppliedTreeRelativeTransform = WorldTransform.GetRelativeTransform(ParentTransform);
	bHasPCGPlacement = true;
	AppliedGrassSeed = Point.Seed;
	ApplyStoredTree();
	GenerateGrass();
}

void APDTreePlanterActor::ApplyStoredTree()
{
	if (bHasPCGPlacement && AppliedTreeClass)
	{
		Tree->SetRelativeTransform(AppliedTreeRelativeTransform);
		if (Tree->GetChildActorClass() != AppliedTreeClass || !IsValid(Tree->GetChildActor()))
		{
			Tree->SetChildActorClass(AppliedTreeClass);
		}
		if (APDTreeMeshActor* TreeActor = Cast<APDTreeMeshActor>(Tree->GetChildActor()))
		{
			// Child reconstruction can restore cached component transforms after OnConstruction.
			TreeActor->TreeMesh->SetRelativeTransform(FTransform::Identity);
		}
	}
	else
	{
		Tree->SetChildActorClass(nullptr);
	}
}

void APDTreePlanterActor::ClearTree()
{
	bHasPCGPlacement = false;
	AppliedTreeClass = nullptr;
	AppliedTreeRelativeTransform = FTransform::Identity;
	Tree->SetChildActorClass(nullptr);
	Tree->SetRelativeTransform(FTransform::Identity);
}

void APDTreePlanterActor::GenerateGrass()
{
	if (!IsTemplate() && IsValid(GrassGraph) && GrassPCG->IsRegistered())
	{
		GrassPCG->Seed = AppliedGrassSeed;
		if (GrassPCG->GetGraph() != GrassGraph)
		{
			GrassPCG->SetGraph(GrassGraph);
		}
		GrassPCG->Generate(true);
	}
}

void APDTreePlanterActor::ClearGrass()
{
	GrassPCG->Cleanup(true);
}
