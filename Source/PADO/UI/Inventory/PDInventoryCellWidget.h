// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PDInventoryCellWidget.generated.h"

/**
 * 슬롯 격자의 빈 칸 하나다. 격자가 슬롯 수만큼 만들어 배경에 깐다.
 * 필수 위젯이 없다. 위치와 크기는 격자가 정하므로 WBP 안은 자유다.
 * 칸 수만큼 만들어지므로 WBP 그래프(특히 Tick)를 넣지 않는다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventoryCellWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()
};
