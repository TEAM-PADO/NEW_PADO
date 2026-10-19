// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PDServiceMissing.generated.h"

/** 부족한 재료 하나입니다(L-02 `Missing`). 인벤토리와 창고를 합쳐도 모자란 개수입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceMissing
{
	GENERATED_BODY()

	/** 부족한 아이템(`Item.Id.*`)입니다. */
	UPROPERTY(BlueprintReadOnly)
	FGameplayTag ItemId;

	/** 더 필요한 개수입니다. */
	UPROPERTY(BlueprintReadOnly)
	int32 Count = 0;
};
