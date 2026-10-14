#pragma once

#include "CoreMinimal.h"
#include "PDRaidExtractionMessage.generated.h"

class APlayerState;

/** 서버 판정이 복제된 뒤 각 머신에서 발행하는 개인 탈출 알림 Payload입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDRaidExtractionMessage
{
	GENERATED_BODY()

	/** 탈출 대기·취소·완료 상태가 바뀐 플레이어입니다. */
	UPROPERTY(BlueprintReadOnly)
	TObjectPtr<APlayerState> PlayerState = nullptr;

	/** 상태 변경이 발생한 탈출구 식별자입니다. */
	UPROPERTY(BlueprintReadOnly)
	FName ExtractionId = NAME_None;

	/** UI가 최초 진행률을 구성할 때 사용하는 전체 체류 시간입니다. */
	UPROPERTY(BlueprintReadOnly)
	float ExtractionDurationSeconds = 0.0f;

	/** 서버 공통 시간 기준 탈출 완료 예정 시각입니다. 완료·취소 알림에도 원래 값을 전달합니다. */
	UPROPERTY(BlueprintReadOnly)
	double ExtractionEndServerTime = 0.0;
};
