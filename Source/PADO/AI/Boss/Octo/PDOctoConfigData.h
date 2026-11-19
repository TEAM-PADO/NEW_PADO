// 포함 기능
// - 옥토 전용 조절 수치(DA_OctoConfig). 옥토 BP가 참조하고, 판단·이동이 같은 값을 읽는다.
// - 인원별 HP·귀환 회복·헤드샷·낙하 피해 등 기존 보스 설정은 여기에 두지 않는다(기존 BP 속성).
// - 1단계: 판단 주기·발견·추격·수색·귀환. 공격·패턴 선택·페이즈 항목은 해당 단계에서 추가한다.
// - 공유 설정만 담는다. 현재 표적·쿨타임 같은 개체별 상태는 저장하지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDOctoConfigData.generated.h"

UCLASS(BlueprintType)
class PADO_API UPDOctoConfigData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 상태 태스크가 감지·이동 판단을 하는 간격. 매 프레임 판단하지 않는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Decision", meta=(ClampMin="0.02", Units="s"))
	float DecisionIntervalSeconds = 0.1f;

	/** 교전 전·귀환 중 시야로 발견하는 최대 거리. 대상은 보스 구역 안이어야 한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.0", Units="cm"))
	float DetectionRange = 3000.0f;
	/** 발견에 필요한 연속 목격 시간. 0이면 보는 즉시 교전한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.0", Units="s"))
	float DetectionSeconds = 0.0f;
	/**
	 * 감지 시야의 눈 높이. 캡슐 중심에서 월드 수직(+Z)으로 올리는 거리(cm)이며 액터 스케일은 곱하지 않는다.
	 * 시야 방향은 몸의 Yaw만 쓰므로 머리 본·주시 회전·이족/사족 모션과 무관하다. 주시·조준 시점(BaseEyeHeight)과는 별개다.
	 * 시험값: 원본 Rampage 배치(캡슐 반 높이 95, 메시 높이 약 220) 기준으로 이족 대기 머리(약 +90~100)와
	 * 사족 질주 머리(약 +40~50) 사이에 둔다. 실제 BP 캡슐·자세에서 확인 후 조정한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(Units="cm"))
	float SightEyeHeightOffset = 70.0f;
	/** 교전 중 시야 한계. 지각 반경도 이 값과 발견 거리 중 큰 값으로 맞춘다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.0", Units="cm"))
	float CombatSightRange = 6000.0f;

	/** 보이는 표적과 이 거리 안이면 추격을 멈추고 주시한다(1단계에는 공격이 없다). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Chase", meta=(ClampMin="0.0", Units="cm"))
	float ChaseStopDistance = 400.0f;
	/** 추격 이동이 실패·중단된 뒤 다시 요청하기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Chase", meta=(ClampMin="0.1", Units="s"))
	float ChaseRetrySeconds = 1.0f;

	/** 마지막 목격 위치 도착 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="10.0", Units="cm"))
	float SearchAcceptanceRadius = 150.0f;
	/** 마지막 목격 위치 접근을 마친 뒤 주변을 살피는 시간. 주변 이동 반경·속도는 컨트롤러의 SearchSweep에서 조절한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="0.0", Units="s"))
	float SearchSeconds = 6.0f;

	/** 시작 위치 도착 거리(같은 층 기준). */
	UPROPERTY(EditDefaultsOnly, Category="Return", meta=(ClampMin="10.0", Units="cm"))
	float HomeAcceptanceRadius = 150.0f;
	/** 귀환 이동이 시작 위치에 닿지 못하고 끝난 뒤 다시 요청하기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Return", meta=(ClampMin="0.1", Units="s"))
	float ReturnRetrySeconds = 2.0f;
};
