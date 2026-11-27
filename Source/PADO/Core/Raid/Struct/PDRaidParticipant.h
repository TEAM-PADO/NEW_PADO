#pragma once

#include "CoreMinimal.h"
#include "Core/Raid/Enum/PDRaidParticipantState.h"
#include "PDRaidParticipant.generated.h"

class APlayerState;

/** 클라이언트 UI와 관전 흐름이 읽는 개인별 레이드 결과 상태입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDRaidParticipant
{
	GENERATED_BODY()

	bool IsUnresolved() const
	{
		return State == EPDRaidParticipantState::Active || State == EPDRaidParticipantState::Extracting;
	}

	/** 서버 참가자 명단에 속한 플레이어입니다. */
	UPROPERTY(BlueprintReadOnly)
	TObjectPtr<APlayerState> PlayerState = nullptr;

	/** 서버가 확정한 현재 레이드 상태입니다. */
	UPROPERTY(BlueprintReadOnly)
	EPDRaidParticipantState State = EPDRaidParticipantState::Active;

	/** 서버가 나가기를 승인했거나 연결 종료 처리를 시작했습니다. 탈출 성공 여부와는 별개입니다. */
	UPROPERTY(BlueprintReadOnly)
	bool bLeaving = false;

	/** 현재 대기 중이거나 완료한 탈출구 식별자입니다. */
	UPROPERTY(BlueprintReadOnly)
	FName ExtractionId = NAME_None;

	/** 탈출구가 정한 전체 연속 체류 시간입니다. */
	UPROPERTY(BlueprintReadOnly)
	float ExtractionDurationSeconds = 0.0f;

	/** 서버 공통 시간 기준 탈출 완료 예정 시각입니다. 대기 중이 아니면 0입니다. */
	UPROPERTY(BlueprintReadOnly)
	double ExtractionEndServerTime = 0.0;

	UPROPERTY(NotReplicated)
	double ResolvedAtServerTime = 0.0;
};
