#pragma once

#include "CoreMinimal.h"
#include "Inventory/Struct/PDPersonalItemSnapshot.h"
#include "PDProfileData.generated.h"

/** 개인 영구 데이터의 값 사본입니다. 전투 및 준비 같은 일시적인 상태는 포함하지 않습니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDProfileData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FGuid ProfileId;

	UPROPERTY(BlueprintReadOnly)
	int64 ProfileRevision = 0;

	/** 신규 프로필의 빈 스냅샷을 시작 인벤토리에 잘못 적용하지 않도록 구분합니다. */
	UPROPERTY(BlueprintReadOnly)
	bool bHasItemSnapshot = false;

	UPROPERTY(BlueprintReadOnly)
	FPDPersonalItemSnapshot Items;

	/** 결과가 디스크에 확정되지 않은 출격입니다. 유효한 기록을 로드하면 휴대품 손실을 적용합니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid ActiveRaidId;

	/** 마지막으로 탈출·실패·시작 전 취소 결과를 반영한 출격입니다. 늦은 결과와 구분합니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid ResolvedRaidId;
};
