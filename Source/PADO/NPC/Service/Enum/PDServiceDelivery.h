// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceDelivery.generated.h"

/** 결과물이 들어간 곳입니다(L-02 `DeliveredTo`). 인벤토리를 먼저 쓰고, 전량이 안 들어가면 창고입니다. */
UENUM(BlueprintType)
enum class EPDServiceDelivery : uint8
{
	/** 지급한 물품이 없습니다(수락·연구·거절 등). */
	None,
	/** 인벤토리에 넣었습니다. */
	Inventory,
	/** 인벤토리에 다 들어가지 않아 개인 창고에 넣었습니다. */
	Stash
};
