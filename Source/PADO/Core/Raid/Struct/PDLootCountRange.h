#pragma once

#include "CoreMinimal.h"
#include "PDLootCountRange.generated.h"

/** @brief 확정 시작 인원에 대응하는 건물 한 동의 상자 추첨 범위입니다. */
USTRUCT(BlueprintType)
struct FPDLootCountRange
{
	GENERATED_BODY()

	/** @brief 모든 대상 건물에 상자를 배치하므로 최소 한 개 이상입니다. */
	UPROPERTY(EditAnywhere, Category = "상자 배치", meta = (ClampMin = "1"))
	int32 MinBoxCount = 1;

	/** @brief 최소 개수 이상이어야 하며 공간 수 부족은 배치 실패로 알립니다. */
	UPROPERTY(EditAnywhere, Category = "상자 배치", meta = (ClampMin = "1"))
	int32 MaxBoxCount = 1;
};
