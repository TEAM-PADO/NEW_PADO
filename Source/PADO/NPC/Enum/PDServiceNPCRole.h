// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceNPCRole.generated.h"

/** 정거장 서비스 NPC의 역할이다. 역할마다 NPC 창의 탭(거래·제작·의뢰·강화)이 다르다. 창고지기는 따로 있다. */
UENUM(BlueprintType)
enum class EPDServiceNPCRole : uint8
{
	Blacksmith			UMETA(DisplayName = "Blacksmith"),
	Supplier			UMETA(DisplayName = "Supplier"),
	CoreSpecialist		UMETA(DisplayName = "Core Specialist"),
	FurnitureMerchant	UMETA(DisplayName = "Furniture Merchant")
};
