// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceNPCRole.generated.h"

/** 캠프 서비스 NPC의 역할이다. 이름표의 역할 이름과 상점 구분에 쓴다. 제공하는 서비스는 NPC 데이터(`FPDNPCData`)가 정한다. */
UENUM(BlueprintType)
enum class EPDServiceNPCRole : uint8
{
	Blacksmith			UMETA(DisplayName = "Blacksmith"),
	Supplier			UMETA(DisplayName = "Supplier"),
	CoreSpecialist		UMETA(DisplayName = "Core Specialist")
};
