// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Enum/PDServiceRestoreCode.h"
#include "PDServiceRestoreResult.generated.h"

/** NPC 진행 복원 단계의 결과입니다. 분기는 `Code`로 하고 `Error`는 진단용입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceRestoreResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	EPDServiceRestoreCode Code = EPDServiceRestoreCode::NotPrepared;

	/** Prepare가 검증한 값 사본의 토큰입니다. Apply·Complete에 그대로 넘깁니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid PreparationId;

	/** Begin이 정한 요청 구간입니다. 코어는 이후 문맥에 이 값을 담습니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid RequestContextId;

	UPROPERTY(BlueprintReadOnly)
	FString Error;

	bool IsSuccess() const { return Code == EPDServiceRestoreCode::Success || Code == EPDServiceRestoreCode::NoChange; }
};
