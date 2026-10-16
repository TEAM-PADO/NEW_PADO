#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDTradeItem.generated.h"

class UTexture2D;

/** An offer or an owned inventory stack, supplied by the gameplay owner. */
USTRUCT(BlueprintType)
struct PADO_API FPDTradeItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName EntryId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TSoftObjectPtr<UTexture2D> Icon;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0")) int32 UnitPrice = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0")) int32 AvailableQuantity = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCanTrade = true;
	/** 판매 칸을 인벤토리 타일 모양으로 그릴 때 쓰는 아이템 값이다. 비어 있으면(ItemId 없음) 거래용 타일로 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FPDItemInstance Item;
};
