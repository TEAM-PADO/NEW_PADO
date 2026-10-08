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
};
