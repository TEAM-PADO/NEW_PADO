#pragma once

#include "CoreMinimal.h"
#include "PDRaidParticipantState.generated.h"

/** 서버가 확정하고 RaidGameState가 복제하는 개인별 레이드 진행 상태입니다. */
UENUM(BlueprintType)
enum class EPDRaidParticipantState : uint8
{
	/** 레이드를 진행하며 탈출구 진입을 기다리는 상태입니다. */
	Active,

	/** 탈출구 안에서 탈출 완료 시간을 기다리는 상태입니다. */
	Extracting,

	/** 정상 탈출이 확정되어 개인 결과 저장을 요청한 상태입니다. */
	Extracted,

	/** 사망 또는 미탈출 이탈로 이번 레이드에 실패한 상태입니다. */
	Failed
};
