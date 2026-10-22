#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDRunNoiseComponent.generated.h"

/**
 * 플레이어 몸이 달리는 동안 AI 청각에 달리기 소리를 알린다.
 *
 * 서버에서만 동작한다. Interval마다 달리는 중인지 보고, 달리면 이름 `Run`, 크기 1, 발생자 몸,
 * 반경 GetRadius()로 알린다. 달리기는 땅 위에서 걷기·조준·앉기가 아니고 수평 속도가 걷기 속도보다
 * 빠를 때다(기본 달리기와 전력 질주). 반경이 0이면 알리지 않는다. 0은 엔진에서 거리 제한 없음이다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDRunNoiseComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDRunNoiseComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintPure, Category = "PD|Noise")
	bool IsMakingNoise() const;

	/** Radius를 몸 주인 기준 사용자 값 규칙(Value.RunNoiseRadius)으로 보정한 반경이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Noise")
	float GetRadius() const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Noise", meta = (ClampMin = "0.1", Units = "s"))
	float Interval = 0.5f;

	/** 기본 반경이다. 시험값 3m. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Noise", meta = (ClampMin = "0", Units = "cm"))
	float Radius = 300.0f;

	static const FName NoiseTag;

private:
	void ReportNoise();

	FTimerHandle Timer;
};
