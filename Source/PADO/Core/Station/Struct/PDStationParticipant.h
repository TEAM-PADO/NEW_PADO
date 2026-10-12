#pragma once

#include "CoreMinimal.h"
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

	/** 출격 준비와 별개인 정상 종료 동의 상태입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bExchangeComplete = false;

	/** 플레이어 담당이 서버 변경 요청을 차단할 때 조회하는 종료 상태입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bLeaving = false;
};
