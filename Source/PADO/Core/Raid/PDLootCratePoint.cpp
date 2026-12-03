#include "Core/Raid/PDLootCratePoint.h"

#include "Components/SceneComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#if WITH_EDITORONLY_DATA
#include "Components/ArrowComponent.h"
#include "Components/BillboardComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#endif

APDLootCratePoint::APDLootCratePoint()
{
	PrimaryActorTick.bCanEverTick = false;
	bIsEditorOnlyActor = false;
	SetHidden(true);
	Placement = CreateDefaultSubobject<USceneComponent>(TEXT("Placement"));
	RootComponent = Placement;
	BoxClass = TSoftClassPtr<APDLootBoxActor>(FSoftObjectPath(TEXT("/Game/PADO/Item/Loot/Containers/BP_LootBox_Supplies.BP_LootBox_Supplies_C")));
#if WITH_EDITORONLY_DATA
	if (UArrowComponent* Arrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Facing")))
	{
		Arrow->SetupAttachment(Placement);
		Arrow->ArrowSize = 0.5f;
	}
	if (UBillboardComponent* Sprite = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("Sprite")))
	{
		Sprite->SetupAttachment(Placement);
	}
	Preview = CreateEditorOnlyDefaultSubobject<UStaticMeshComponent>(TEXT("Preview"));
	if (Preview)
	{
		Preview->SetupAttachment(Placement);
		Preview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Preview->SetCanEverAffectNavigation(false);
		Preview->SetHiddenInGame(true);
		Preview->SetCastShadow(false);
	}
#endif
}

#if WITH_EDITOR
void APDLootCratePoint::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (!Preview) return;
	UStaticMesh* Mesh = nullptr;
	if (const UClass* Class = BoxClass.LoadSynchronous())
	{
		const APDLootBoxActor* Box = Class->GetDefaultObject<APDLootBoxActor>();
		if (Box && Box->GetBoxMesh()) Mesh = Box->GetBoxMesh()->GetStaticMesh();
	}
	Preview->SetStaticMesh(Mesh);
}
#endif

bool APDLootCratePoint::ShouldSpawn(const FGuid& RaidId, const int32 StartingPlayers) const
{
	if (StartingPlayers < FMath::Clamp(MinimumStartingPlayers, 1, 4)) return false;
	const float Chance = FMath::Clamp(SpawnChance, 0.0f, 1.0f);
	if (Chance >= 1.0f) return true;
	if (Chance <= 0.0f) return false;
	FRandomStream Random(HashCombine(GetTypeHash(RaidId), GetTypeHash(GetPathName())));
	return Random.FRand() < Chance;
}
