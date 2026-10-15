#pragma once

#include "CoreMinimal.h"
#include "Core/Profile/Enum/PDProfileOperation.h"
#include "Core/Profile/Struct/PDProfileSlotInfo.h"
#include "PDProfileOperationResult.generated.h"

/** 반환값은 Pending 또는 즉시 거절이며, 접수된 작업은 같은 ID로 완료를 한 번 통지합니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDProfileOperationResult
{
	GENERATED_BODY()

	/** 0은 접수 전 거절입니다. 접수된 요청은 1 이상입니다. */
	UPROPERTY(BlueprintReadOnly)
	int64 RequestId = 0;

	UPROPERTY(BlueprintReadOnly)
	EPDProfileOperation Operation = EPDProfileOperation::None;

	UPROPERTY(BlueprintReadOnly)
	EPDProfileResultCode Code = EPDProfileResultCode::Success;

	UPROPERTY(BlueprintReadOnly)
	int32 SlotIndex = INDEX_NONE;

	/** 목록 완료 때 세 항목을 반환합니다. 개별 파일 문제는 각 항목의 Code로 표시합니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FPDProfileSlotInfo> Slots;

	/** 로그용 상세 설명입니다. UI 번역과 분기는 Code를 사용합니다. */
	UPROPERTY(BlueprintReadOnly)
	FString Error;
};
