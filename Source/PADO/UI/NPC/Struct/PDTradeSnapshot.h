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
	/** 가격·크레딧이 정해지지 않은 미리보기다(거래 연결 전, 내 인벤토리로만 만듦). 금액·크레딧은 "확인 필요"로 보이고 확정할 수 없다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bPreviewOnly = false;
};
