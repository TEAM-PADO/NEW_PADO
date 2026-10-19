// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceType.generated.h"

/** NPC 서비스 요청 종류입니다(L-01 `Service`). 결과 통지에서 RequestId와 함께 확인합니다. */
UENUM(BlueprintType)
enum class EPDServiceType : uint8
{
	/** 아직 요청이 없습니다. */
	None,
	/** 상점에서 해금된 물품을 삽니다. TargetId는 아이템, Quantity는 개수입니다. */
	Buy,
	/** 가진 물품을 팝니다. SourceSlots에 팔 칸을 담고 TargetId는 그 칸의 아이템입니다. */
	Sell,
	/** 대장장이 레시피로 만듭니다. TargetId는 결과 아이템입니다. */
	Craft,
	/** 코어 전문가에게 코어 조각으로 하급 코어를 만듭니다. TargetId는 결과 아이템입니다. */
	CoreCraft,
	/** 의뢰를 수락합니다. TargetId는 의뢰(`Quest.Id.*`)입니다. */
	QuestAccept,
	/** 의뢰 재료를 제출합니다. TargetId는 의뢰(`Quest.Id.*`)입니다. */
	QuestSubmit,
	/** 하급 코어를 써서 연구 항목을 한 단계 올립니다. TargetId는 연구 항목(`Research.Id.*`)입니다. */
	ResearchUpgrade,
	/** 실패한 개인 저장을 다시 요청합니다. 대상은 없습니다. */
	SaveRetry
};
