#pragma once

#include "CoreMinimal.h"
#include "Core/Profile/Enum/PDProfileResultCode.h"
#include "PDProfileSaveResult.generated.h"

/** 저장 완료를 해당 요청 및 확정된 데이터 버전과 연결하는 결과입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDProfileSaveResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	int64 RequestId = 0;

	UPROPERTY(BlueprintReadOnly)
	int64 ProfileRevision = 0;

	/** 성공한 저장 사본의 UTC 시각입니다. 실패·취소에는 기본값을 반환합니다. */
	UPROPERTY(BlueprintReadOnly)
	FDateTime LastSavedAtUtc;

	UPROPERTY(BlueprintReadOnly)
	FString SlotName;

	UPROPERTY(BlueprintReadOnly)
	bool bSuccess = false;

	/** 기존 bSuccess·Error는 유지하고 문자열 비교 없는 분기를 추가합니다. */
	UPROPERTY(BlueprintReadOnly)
	EPDProfileResultCode Code = EPDProfileResultCode::SaveFailed;

	UPROPERTY(BlueprintReadOnly)
	FString Error;
};
