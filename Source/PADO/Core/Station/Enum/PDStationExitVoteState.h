#pragma once

#include "CoreMinimal.h"
#include "PDStationExitVoteState.generated.h"

/** 정거장 종료 투표의 진행 상태와 마지막 종료 사유입니다. */
UENUM(BlueprintType)
enum class EPDStationExitVoteState : uint8
{
	/** 아직 투표가 시작되지 않았습니다. */
	Idle,
	/** 현재 참가자들의 동의를 기다립니다. */
	Voting,
	/** 현재 투표 대상 전원이 동의하여 종료가 승인됐습니다. */
	Approved,
	/** 투표 참여자의 반대로 투표가 부결됐습니다. */
	Rejected,
	/** 호스트가 투표를 취소했습니다. */
	Cancelled,
	/** 제한 시간 내에 전원 동의를 받지 못했습니다. */
	TimedOut,
	/** 신규 참가자가 합류해 새 명단으로 재투표해야 합니다. */
	ParticipantJoined,
	/** 정거장을 떠나거나 호스트 연결이 종료돼 투표가 무효화됐습니다. */
	Invalidated
};
