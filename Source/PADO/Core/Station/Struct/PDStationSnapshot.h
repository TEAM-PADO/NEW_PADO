#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDStationPhase.h"
#include "Core/Station/Enum/PDStationExitVoteState.h"
#include "Core/Station/Struct/PDStationParticipant.h"
#include "Core/Station/Struct/PDStationRegionState.h"
#include "PDStationSnapshot.generated.h"

/** 단계와 참가자 정보를 같은 복제 프로퍼티로 전달하는 정거장 상태입니다. */
USTRUCT(BlueprintType)
struct FPDStationSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	EPDStationPhase Phase = EPDStationPhase::StationOpen;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	TArray<FPDStationParticipant> Participants;

	/** 호스트가 서버에서 선택한 지역입니다. 로컬 UI 선택값이 원본이 아닙니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	FName SelectedRegionId;

	/** 늦게 입장한 참가자도 같은 목록·미해금 대상·제공 여부를 수신합니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	TArray<FPDStationRegionState> Regions;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bAdmissionOpen = true;

	/** 늦은 응답이 새 투표에 반영되지 않도록 투표마다 발급하는 식별자입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	FGuid ExitVoteId;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	EPDStationExitVoteState ExitVoteState = EPDStationExitVoteState::Idle;

	/** GetServerWorldTimeSeconds 기준 만료 시각입니다. 클라이언트는 남은 시간을 계산합니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	double ExitVoteEndServerTime = 0.0;

	/** 취소·부결·만료·신규 합류 뒤 호스트가 다시 요청할 수 있는 서버 시각입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	double NextExitVoteAllowedServerTime = 0.0;
};
