// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDTradeDragSource.generated.h"

/** NPC 창에서 끈 아이템이 어디서 왔는지다. 놓은 곳에 따라 이동·판매 등록·판매 취소가 달라진다. */
UENUM(BlueprintType)
enum class EPDTradeDragSource : uint8
{
	Inventory	UMETA(DisplayName = "Inventory"),
	Stash		UMETA(DisplayName = "Stash"),
	Sale		UMETA(DisplayName = "Sale")
};
