#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDStationExitVoteResponse.h"
#include "PDStationParticipant.generated.h"

class APlayerState;

/** 전투 데이터와 분리된 정거장 참가자별 공용 상태입니다. */
USTRUCT(BlueprintType)
struct FPDStationParticipant
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	TObjectPtr<APlayerState> PlayerState = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bHost = false;

	/** 현재 ExitVoteId에 대한 응답이며 다음 투표를 시작하면 초기화합니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	EPDStationExitVoteResponse ExitVoteResponse = EPDStationExitVoteResponse::Pending;

	/** 기존 UI의 이행용 필드입니다. 서버는 값을 설정하거나 종료 조건으로 사용하지 않습니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bExchangeComplete = false;

	/** 플레이어 담당이 서버 변경 요청을 차단할 때 조회하는 종료 상태입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bLeaving = false;
};
