#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "PDAIAmmoSupplyPolicy.generated.h"

class UPDInventoryComponent;
struct FPDAIStartingItem;

/**
 * StartingItems에 지정한 탄약의 Quantity를 예비탄 목표 수량으로 유지한다.
 * 프리셋에 넣으면 서버가 부족분만 공용 인벤토리에 지급한다. 빼면 유한 탄약이며 소모품은 보급하지 않는다.
 * 수량의 원본은 StartingItems 하나이고, 이 정책에는 런타임 상태를 저장하지 않는다.
 */
UCLASS(BlueprintType, EditInlineNew, DefaultToInstanced, meta = (DisplayName = "시작 탄약 수량 유지"))
class PADO_API UPDAIAmmoSupplyPolicy : public UObject
{
	GENERATED_BODY()

public:
	void RefillAmmo(UPDInventoryComponent& Inventory, const TArray<FPDAIStartingItem>& StartingItems) const;
};
