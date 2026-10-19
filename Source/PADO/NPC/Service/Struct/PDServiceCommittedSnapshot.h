// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Inventory/Struct/PDPersonalItemSnapshot.h"
#include "NPC/Service/Enum/PDServiceType.h"
#include "NPC/Service/Struct/PDServicePersistenceContext.h"
#include "NPC/Service/Struct/PDServiceProgressData.h"
#include "PDServiceCommittedSnapshot.generated.h"

/**
 * 상태를 바꾼 서비스 요청이 확정된 직후의 값 사본입니다(물품 + NPC 진행). 코어가 세션 상태에 반영할 때 씁니다.
 * 파일 저장 완료가 아닙니다. 받는 쪽은 콜백 안에서 사본을 따로 보관하고 참조를 들고 있지 않습니다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceCommittedSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FPDServicePersistenceContext Context;

	UPROPERTY(BlueprintReadOnly)
	int64 NpcRequestId = 0;

	UPROPERTY(BlueprintReadOnly)
	EPDServiceType Service = EPDServiceType::None;

	UPROPERTY(BlueprintReadOnly)
	FName NpcId;

	UPROPERTY(BlueprintReadOnly)
	FPDServiceProgressData Progress;

	UPROPERTY(BlueprintReadOnly)
	FPDPersonalItemSnapshot Items;
};
