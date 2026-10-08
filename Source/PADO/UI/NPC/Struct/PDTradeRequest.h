#pragma once

#include "CoreMinimal.h"
#include "UI/NPC/Enum/PDTradeMode.h"
#include "UI/NPC/Struct/PDTradeLine.h"
#include "PDTradeRequest.generated.h"

/** Intent only. The backend must recheck identity, distance, stock, ownership and prices. */
USTRUCT(BlueprintType)
struct PADO_API FPDTradeRequest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FGuid RequestId;
	UPROPERTY(BlueprintReadOnly) FName ShopId;
	UPROPERTY(BlueprintReadOnly) int64 SnapshotRevision = 0;
	UPROPERTY(BlueprintReadOnly) EPDTradeMode Mode = EPDTradeMode::Buy;
	UPROPERTY(BlueprintReadOnly) TArray<FPDTradeLine> Lines;
};
