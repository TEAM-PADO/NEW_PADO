#pragma once

#include "CoreMinimal.h"
#include "UI/NPC/Struct/PDTradeItem.h"
#include "PDTradeSnapshot.generated.h"

/** Read-only UI copy. Revision must increase when authoritative shop/player state changes. */
USTRUCT(BlueprintType)
struct PADO_API FPDTradeSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName ShopId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText ShopName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int64 Revision = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int64 Credits = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FPDTradeItem> Offers;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FPDTradeItem> SellableStacks;
};
