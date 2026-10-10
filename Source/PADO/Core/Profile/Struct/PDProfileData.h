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
};
