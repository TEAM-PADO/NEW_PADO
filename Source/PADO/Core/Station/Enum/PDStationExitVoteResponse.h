#pragma once

#include "CoreMinimal.h"
#include "PDStationExitVoteResponse.generated.h"

/** 플레이어별 종료 투표 응답입니다. 창을 닫거나 응답하지 않으면 Pending을 유지합니다. */
UENUM(BlueprintType)
enum class EPDStationExitVoteResponse : uint8
{
	/** 현재 투표에 아직 응답하지 않았습니다. */
	Pending,
	/** 현재 투표의 세션 종료에 동의했습니다. */
	Agree,
	/** 현재 투표의 세션 종료에 반대해 즉시 부결시켰습니다. */
	Disagree
};
