// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Enum/PDServiceFileSaveFailure.h"
#include "NPC/Service/Enum/PDServiceFileSaveState.h"
#include "NPC/Service/Struct/PDServiceCheckpointReceipt.h"
#include "PDServiceSaveNotification.generated.h"

/**
 * 접수된 확정 결과의 파일 저장 상태입니다. 여러 결과를 하나로 합쳐 저장하면 코어가 포함된 접수마다 따로 보냅니다.
 * 저장 시도 번호(SaveRequestId)는 코어가 만들며 다른 번호와 비교하지 않습니다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceSaveNotification
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FPDServiceCheckpointReceipt Receipt;

	/** NotScheduled면 0, 실제 파일 저장 시도면 1 이상입니다. */
	UPROPERTY(BlueprintReadOnly)
	int64 SaveRequestId = 0;

	UPROPERTY(BlueprintReadOnly)
	EPDServiceFileSaveState State = EPDServiceFileSaveState::NotScheduled;

	UPROPERTY(BlueprintReadOnly)
	EPDServiceFileSaveFailure Failure = EPDServiceFileSaveFailure::None;

	UPROPERTY(BlueprintReadOnly)
	FString Error;
};
