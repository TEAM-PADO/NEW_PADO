#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Struct/PDRegionAccessResult.h"
#include "PDStationRegionState.generated.h"

/** 서버의 지역 목록과 파티별 접근 판정입니다. 실제 맵 경로는 클라이언트 요청에 포함하지 않습니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDStationRegionState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly)
	bool bDefaultUnlocked = false;

	UPROPERTY(BlueprintReadOnly)
	bool bIsAvailable = false;

	UPROPERTY(BlueprintReadOnly)
	FPDRegionAccessResult Access;

	bool operator==(const FPDStationRegionState& Other) const
	{
		return DisplayName.EqualTo(Other.DisplayName) && bDefaultUnlocked == Other.bDefaultUnlocked
			&& bIsAvailable == Other.bIsAvailable && Access == Other.Access;
	}
};
