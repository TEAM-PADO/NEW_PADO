// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDNPCService.generated.h"

/** NPC가 제공하는 서비스다(`Plan/데이터/NPCs.csv`의 Services 열). NPC 창의 탭이 된다. */
UENUM(BlueprintType)
enum class EPDNPCService : uint8
{
	Craft		UMETA(DisplayName = "Craft"),
	Buy			UMETA(DisplayName = "Buy"),
	Sell		UMETA(DisplayName = "Sell"),
	CoreCraft	UMETA(DisplayName = "Core Craft"),
	Research	UMETA(DisplayName = "Research")
};
