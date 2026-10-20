// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Struct/PDServicePersistenceContext.h"
#include "PDServiceCheckpointReceipt.generated.h"

/** 코어가 확정 사본을 세션 상태에 반영(접수)했다는 표시입니다. 파일 저장 성공이 아닙니다. ResultId는 코어가 만듭니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceCheckpointReceipt
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FPDServicePersistenceContext Context;

	UPROPERTY(BlueprintReadOnly)
	int64 NpcRequestId = 0;

	UPROPERTY(BlueprintReadOnly)
	int64 NpcRevision = 0;

	UPROPERTY(BlueprintReadOnly)
	FGuid ResultId;
};
