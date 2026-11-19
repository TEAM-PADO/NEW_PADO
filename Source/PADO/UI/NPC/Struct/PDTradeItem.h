#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "NPC/Service/Enum/PDShopTab.h"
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
	/** Offer quantity counts purchases; an ammunition purchase grants this many rounds. Owned stacks stay in items. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "1")) int32 UnitsPerPurchase = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0")) int32 AvailableQuantity = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCanTrade = true;
	/** Catalog entries remain inspectable while their action is locked. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bLocked = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAffordable = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText UnavailableReason;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Category;
	/** 판매 칸을 인벤토리 타일 모양으로 그릴 때 쓰는 아이템 값이다. 비어 있으면(ItemId 없음) 거래용 타일로 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FPDItemInstance Item;
	/** 구매 목록 탭이다. 모든 구매 품목이 Other면(분류 없는 상점) 탭 없이 모두 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EPDShopTab ShopTab = EPDShopTab::Other;
};
