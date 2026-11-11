// 포함 기능
// - 서버에서 행동(사격·폭발 등)이 AI 청각 소음을 낼 때 함께 보내는 게임플레이 메시지와 태그
// - 청각 반응과 별도로 소음을 집계하는 시스템(카르카스 소음 구역 점수 등)이 받는다
#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"
#include "PDNoiseMessage.generated.h"

PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_Message_AI_Noise);

USTRUCT(BlueprintType)
struct PADO_API FPDNoiseMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="PADO|Noise")
	FVector Location = FVector::ZeroVector;
	/** 소리를 낸 주체(사격한 플레이어, 수류탄을 던진 사람). */
	UPROPERTY(BlueprintReadOnly, Category="PADO|Noise")
	TObjectPtr<AActor> Instigator = nullptr;
	/** 소음 종류. 무기 데이터의 소음 태그(예: Gunshot, Explosion)다. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|Noise")
	FName NoiseTag = NAME_None;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Noise")
	float Loudness = 1.0f;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Noise")
	float MaxRange = 0.0f;
};
