#pragma once

#include "CoreMinimal.h"
#include "Core/Profile/Enum/PDProfileResultCode.h"
#include "PDProfileSlotInfo.generated.h"

/** 슬롯 목록의 읽기 전용 요약입니다. 목록 조회는 인벤토리 복원·미완료 출격 손실을 실행하지 않습니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDProfileSlotInfo
{
	GENERATED_BODY()

	/** UI 번호이며 0~2입니다. 저장 ID는 코어가 slot1~slot3으로 변환합니다. */
	UPROPERTY(BlueprintReadOnly)
	int32 SlotIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly)
	FString SlotId;

	/** 손상·미지원 파일도 존재하는 슬롯으로 표시하여 새 데이터로 덮어쓰지 않습니다. */
	UPROPERTY(BlueprintReadOnly)
	bool bExists = false;

	/** Success이면 읽을 수 있고 SlotNotFound이면 빈 슬롯입니다. 나머지는 파일별 문제입니다. */
	UPROPERTY(BlueprintReadOnly)
	EPDProfileResultCode Code = EPDProfileResultCode::SlotNotFound;

	UPROPERTY(BlueprintReadOnly)
	FGuid ProfileId;

	UPROPERTY(BlueprintReadOnly)
	int64 ProfileRevision = 0;

	/** 성공한 파일에 기록된 UTC 시각입니다. 미저장·잘못된 파일은 기본값을 유지합니다. */
	UPROPERTY(BlueprintReadOnly)
	FDateTime LastSavedAtUtc;

	/** 실제 로드 시 손실 복구 대상인지 미리 알립니다. 조회만으로 기록을 변경하지 않습니다. */
	UPROPERTY(BlueprintReadOnly)
	bool bHasUnfinishedRaid = false;
};
