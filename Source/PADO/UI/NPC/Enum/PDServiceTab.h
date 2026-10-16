// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceTab.generated.h"

/** NPC 창의 탭이다. 역할마다 쓰는 탭이 다르다. */
UENUM(BlueprintType)
enum class EPDServiceTab : uint8
{
	Trade		UMETA(DisplayName = "Trade"),
	Craft		UMETA(DisplayName = "Craft"),
	Quest		UMETA(DisplayName = "Quest"),
	CoreCraft	UMETA(DisplayName = "Core Craft"),
	Upgrade		UMETA(DisplayName = "Upgrade")
};
