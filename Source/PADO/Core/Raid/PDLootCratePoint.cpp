#include "Core/Raid/PDLootCratePoint.h"

#include "Components/SceneComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#if WITH_EDITORONLY_DATA
#include "Components/ArrowComponent.h"
#include "Components/BillboardComponent.h"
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
#endif
}

bool APDLootCratePoint::ShouldSpawn(const FGuid& RaidId, const int32 StartingPlayers) const
{
	if (StartingPlayers < FMath::Clamp(MinimumStartingPlayers, 1, 4)) return false;
	const float Chance = FMath::Clamp(SpawnChance, 0.0f, 1.0f);
	if (Chance >= 1.0f) return true;
	if (Chance <= 0.0f) return false;
	FRandomStream Random(HashCombine(GetTypeHash(RaidId), GetTypeHash(GetPathName())));
	return Random.FRand() < Chance;
}
