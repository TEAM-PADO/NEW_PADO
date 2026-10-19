// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceSlot.generated.h"

/** 판매 요청이 가리키는 내 칸 하나입니다. 가방(배낭 칸 포함) 또는 개인 창고의 칸 번호입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceSlot
{
	GENERATED_BODY()

	/** 참이면 개인 창고 칸입니다. 거짓이면 가방 칸입니다. */
	UPROPERTY(BlueprintReadOnly)
	bool bStash = false;

	UPROPERTY(BlueprintReadOnly)
	int32 SlotIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	int32 Quantity = 1;

	/** Stale slot protection; required for real sale requests. */
	UPROPERTY(BlueprintReadOnly)
	FGuid InstanceId;

	bool operator==(const FPDServiceSlot& Other) const { return bStash == Other.bStash && SlotIndex == Other.SlotIndex; }
};
