// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Enum/PDServiceDelivery.h"
#include "NPC/Service/Enum/PDServiceResultCode.h"
#include "NPC/Service/Enum/PDServiceSaveState.h"
#include "NPC/Service/Enum/PDServiceType.h"
#include "NPC/Service/Struct/PDServiceMissing.h"
#include "PDServiceResult.generated.h"

/**
 * NPC 서비스 요청의 결과입니다(L-02). 요청 함수의 반환값은 Pending 또는 접수 전 거절이며, 접수된 요청은 같은 RequestId로
 * 완료를 한 번 통지합니다. 성공이 아니면 서버는 재화·물품·의뢰·해금을 하나도 바꾸지 않은 상태입니다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceResult
{
	GENERATED_BODY()

	/** 0은 접수 전 거절입니다. 접수된 요청은 1 이상입니다. */
	UPROPERTY(BlueprintReadOnly)
	int64 RequestId = 0;

	UPROPERTY(BlueprintReadOnly)
	EPDServiceType Service = EPDServiceType::None;

	UPROPERTY(BlueprintReadOnly)
	EPDServiceResultCode Code = EPDServiceResultCode::Success;

	/** Authoritative quest reason; local UI must not reconstruct it from a newer snapshot. */
	UPROPERTY(BlueprintReadOnly)
	EPDQuestBlockReason QuestBlockReason = EPDQuestBlockReason::None;

	/** NotEnoughItems일 때 아이템별 부족분입니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FPDServiceMissing> Missing;

	/** 성공한 지급이 들어간 곳입니다. */
	UPROPERTY(BlueprintReadOnly)
	EPDServiceDelivery DeliveredTo = EPDServiceDelivery::None;

	/** 처리 뒤의 개인 진행 개정 번호입니다. 화면은 이 번호 이상의 진행 스냅샷(L-03)으로 다시 그립니다. */
	UPROPERTY(BlueprintReadOnly)
	int64 NewRevision = 0;

	/** UI waits for this inventory replication revision before redrawing a successful trade. */
	UPROPERTY(BlueprintReadOnly)
	int32 InventoryRevision = 0;

	UPROPERTY(BlueprintReadOnly)
	EPDServiceSaveState SaveState = EPDServiceSaveState::None;

	/** 로그용 상세 설명입니다. UI 번역과 분기는 Code를 사용합니다. */
	UPROPERTY(BlueprintReadOnly)
	FString Error;

	bool IsSuccess() const { return Code == EPDServiceResultCode::Success; }
};
