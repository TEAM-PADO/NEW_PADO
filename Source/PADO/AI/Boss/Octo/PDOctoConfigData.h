// 포함 기능
// - 옥토 전용 조절 수치(DA_OctoConfig). 옥토 BP가 참조하고, 판단·이동이 같은 값을 읽는다.
// - 인원별 HP·귀환 회복·헤드샷·낙하 피해 등 기존 보스 설정은 여기에 두지 않는다(기존 BP 속성).
// - 1단계: 판단 주기·발견·추격·수색·귀환. 2단계: 근접(전조·고정·연타·회복·범위·피해·넉백·동작). 나머지 패턴·페이즈는 해당 단계에서 추가한다.
// - 공유 설정만 담는다. 현재 표적·쿨타임 같은 개체별 상태는 저장하지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDOctoAttackTypes.h"
#include "PDOctoConfigData.generated.h"

class UNiagaraSystem;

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

	/**
	 * 보이는 표적과 캡슐 표면 사이 수평 거리가 이 안이면 추격을 멈추고 주시한다. 추격 이동의 도착 거리도 같은 값이다.
	 * 근접 시작 거리(MeleeStartRange)보다 크면 멈춘 자리에서 근접을 시작하지 못하므로 그보다 작게 둔다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Chase", meta=(ClampMin="0.0", Units="cm"))
	float ChaseStopDistance = 150.0f;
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

	// ---- 근접: 전조 → 고정 → 1타 → 2타 → 마무리 → 회복. 모든 시간은 서버 판정 기준이고 동작은 맞춰 재생한다. ----

	/** 표적과 캡슐 표면 사이 수평 거리가 이 안이면 근접을 시작한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.0", Units="cm"))
	float MeleeStartRange = 200.0f;
	/** 시작·판정에서 옥토와 대상 캡슐의 세로 범위가 겹쳐야 하는 여유. 0이면 실제로 겹쳐야 한다(다른 층 제외). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.0", Units="cm"))
	float MeleeHeightTolerance = 0.0f;

	/** 전조 시간(공격 시작 → 1타 판정). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.05", Units="s"))
	float MeleeWindupSeconds = 1.2f;
	/**
	 * 공격 시작 후 방향을 고정하는 시각. 전조 시간보다 크면 1타 직전에 고정한다. 시작한 공격은 취소하지 않으며,
	 * 고정 시점에 표적이 사라졌으면(기절·사망·탈출·구역 이탈) 몸이 보는 방향으로 고정한다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.0", Units="s"))
	float MeleeLockSeconds = 0.8f;
	/** 1타 판정 → 2타 판정 간격. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.05", Units="s"))
	float MeleeSecondStrikeSeconds = 0.6f;
	/** 2타 판정 → 마무리 판정 간격. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.05", Units="s"))
	float MeleeFinisherSeconds = 0.9f;
	/** 마무리 판정 뒤 회복(후딜). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.0", Units="s"))
	float MeleeRecoverySeconds = 1.2f;
	/** 근접이 끝난 뒤 다음 근접까지의 대기. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.0", Units="s"))
	float MeleeCooldownSeconds = 3.0f;
	/** 전조·실행 중 몸 회전 속도(고정 전에는 표적 쪽, 고정 후에는 고정 방향 쪽). 판정은 몸이 아닌 고정 방향을 쓴다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee", meta=(ClampMin="0.0", Units="deg/s"))
	float MeleeTurnRateDegrees = 180.0f;

	/** 1·2타. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee")
	FPDOctoMeleeStrike MeleeNormalStrike;
	/** 큰 마무리(옥토 앞 원형 범위). 넉백은 이 타격만 쓴다(D06). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee")
	FPDOctoFinisherStrike MeleeFinisherStrike = MakeDefaultFinisher();

	/** 1·2타 동작 후보(이족 Attack_Biped_Melee_A/B). 공격마다 직전과 다른 동작을 랜덤으로 고른다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Animation")
	TArray<FPDOctoMeleeAnim> MeleeNormalAnims;
	/** 마무리 동작(Ability_RMB_Smash). */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Animation")
	FPDOctoMeleeAnim MeleeFinisherAnim;
	/** 근접 동작을 재생할 ABP_Octo의 슬롯 이름. ABP 애님 그래프에 같은 이름의 Slot 노드가 있어야 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Animation")
	FName MeleeAnimSlot = TEXT("DefaultSlot");

	// ---- 근접 FX(연출 전용, 판정과 무관). 데디케이티드 서버는 띄우지 않는다. ----

	/** 1·2타 휘두르는 순간 손(동작의 StrikeBone) 위치에 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX")
	TObjectPtr<UNiagaraSystem> MeleeStrikeFX;
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="0.01"))
	float MeleeStrikeFXScale = 1.0f;
	/** 마무리 판정 순간 원 중심 바닥에 띄운다(균열·눌린 자국). 방향은 고정 방향이다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX")
	TObjectPtr<UNiagaraSystem> MeleeFinisherCenterFX;
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="0.01"))
	float MeleeFinisherCenterFXScale = 1.0f;
	/** 마무리 판정 순간 원 테두리 바닥에 같은 간격으로 여러 개 띄운다(흙먼지). 각 FX는 원 바깥쪽을 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX")
	TObjectPtr<UNiagaraSystem> MeleeFinisherEdgeFX;
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="0.01"))
	float MeleeFinisherEdgeFXScale = 1.0f;
	/** 테두리 FX 개수. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="1", ClampMax="16"))
	int32 MeleeFinisherEdgeFXCount = 6;
	/** 테두리 FX를 원 반경에서 바깥쪽으로 더 미는 거리. 음수면 안쪽이다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(Units="cm"))
	float MeleeFinisherEdgeFXOffset = 0.0f;

private:
	static FPDOctoFinisherStrike MakeDefaultFinisher()
	{
		FPDOctoFinisherStrike Strike;
		Strike.Effect.Damage = 25.0f;
		Strike.Effect.KnockbackHorizontalSpeed = 900.0f;
		Strike.Effect.KnockbackVerticalSpeed = 300.0f;
		return Strike;
	}
};
