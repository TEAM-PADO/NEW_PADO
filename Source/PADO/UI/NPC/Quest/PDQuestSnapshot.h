#pragma once
#include "CoreMinimal.h"
#include "UI/NPC/Quest/PDQuestDefinition.h"
#include "PDQuestSnapshot.generated.h"

USTRUCT(BlueprintType)
struct PADO_API FPDQuestSnapshot
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite) FPDQuestDefinition Definition;
	UPROPERTY(BlueprintReadWrite) int64 Revision = 0;
	UPROPERTY(BlueprintReadWrite) bool bAccepted = false;
	UPROPERTY(BlueprintReadWrite) bool bCompleted = false;
	UPROPERTY(BlueprintReadWrite) int32 InventoryMaterials = 0;
	UPROPERTY(BlueprintReadWrite) int32 WarehouseMaterials = 0;
	UPROPERTY(BlueprintReadWrite) int32 WarehouseReward = 0;
};
