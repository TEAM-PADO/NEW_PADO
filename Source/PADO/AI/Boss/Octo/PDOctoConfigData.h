// 포함 기능
// - 옥토 전용 조절 수치(DA_OctoConfig). 옥토 BP가 참조하고, 판단·이동이 같은 값을 읽는다.
// - 인원별 HP·귀환 회복·헤드샷·낙하 피해 등 기존 보스 설정은 여기에 두지 않는다(기존 BP 속성).
// - 1단계: 판단 주기·발견·추격·수색·귀환. 2단계: 근접(전조·고정·연타·회복·범위·피해·넉백·동작·FX). 3단계: 돌진·연계 근접. 4단계: 도약. 5단계: 돌 투척. 6단계: 다인전 표적·패턴 선택. 페이즈는 해당 단계에서 추가한다.
// - 공유 설정만 담는다. 현재 표적·쿨타임 같은 개체별 상태는 저장하지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDOctoAttackTypes.h"
#include "PDOctoConfigData.generated.h"

class UFXSystemAsset;
class APDOctoRock;
class APDZombie;
class UAnimSequence;
class USoundAttenuation;
class USoundClass;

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

	// ---- 다인전 표적(D10): 공격 사이에 보이는 유효 플레이어 중 점수가 가장 높은 대상. 점수 = 최근 피해 + 근접 위협 + 거리. ----
	/** 표적을 고른 뒤 이 시간 동안은 점수가 더 높은 대상이 생겨도 바꾸지 않는다. 표적이 무효·가려지면 바로 바꾼다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.0", Units="s"))
	float TargetHoldSeconds = 4.0f;
	/** 최근 피해로 셀 시간. 이 시간 안에 옥토에게 준 누적 피해량을 본다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.1", Units="s"))
	float RecentDamageWindowSeconds = 5.0f;
	/** 최근 피해 점수의 최대치. 후보 중 최근 피해가 가장 많은 대상이 이 점수를 받고, 나머지는 피해량 비율만큼 받는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.0"))
	float TargetRecentDamageScore = 3.0f;
	/** 근접 위협 점수. 표면 거리가 근접 시작 거리(MeleeStartRange) 안이면 받는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.0"))
	float TargetMeleeThreatScore = 2.0f;
	/** 거리 점수의 최대치. 붙어 있으면 이 점수, 교전 시야 한계(CombatSightRange)에서 0이다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Target", meta=(ClampMin="0.0"))
	float TargetDistanceScore = 1.0f;

	// ---- 패턴 선택(D10): 근접 가능하면 근접, 아니면 시작 가능한 돌진·도약·투척 중 가중치 무작위(직전 패턴 제외, 그것뿐이면 허용). ----
	/** 공격이 끝난 뒤 다음 공격을 고르기 전 쉬는 시간(추격만 한다). 돌진 뒤 연계 근접에는 적용하지 않는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Selection", meta=(ClampMin="0.0", Units="s"))
	float AttackRestSeconds = 0.2f;
	/** 돌진 선택 가중치. 0이면 고르지 않는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Selection", meta=(ClampMin="0.0"))
	float ChargeWeight = 1.0f;
	/** 도약 선택 가중치. 0이면 고르지 않는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Selection", meta=(ClampMin="0.0"))
	float LeapWeight = 1.0f;
	/** 돌 투척 선택 가중치(공격 시간이 길어 낮게 둔다). 0이면 고르지 않는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Selection", meta=(ClampMin="0.0"))
	float ThrowWeight = 0.7f;

	/**
	 * 보이는 표적과 캡슐 표면 사이 수평 거리가 이 안이면 추격을 멈추고 주시한다. 추격 이동의 도착 거리도 같은 값이다.
	 * 근접 시작 거리(MeleeStartRange)보다 크면 멈춘 자리에서 근접을 시작하지 못하므로 그보다 작게 둔다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Chase", meta=(ClampMin="0.0", Units="cm"))
	float ChaseStopDistance = 150.0f;
	/** 추격 이동이 실패·중단된 뒤 다시 요청하기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Chase", meta=(ClampMin="0.1", Units="s"))
	float ChaseRetrySeconds = 1.0f;

	// ---- 대기(교전 전): 보스 구역 안을 돌아다니고, 멈출 때마다 대기 동작 하나를 무작위로 끝까지 재생한다. ----
	/** 대기 중 돌아다니는 보행 속도. 블렌드스페이스의 느린 걸음 샘플과 맞춘다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Idle", meta=(ClampMin="1.0", Units="cm/s"))
	float IdleWanderSpeed = 315.0f;
	/** 다음 돌아다닐 지점은 지금 위치에서 이 거리 이상 떨어진 곳만 고른다(제자리 이동 방지). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Idle", meta=(ClampMin="0.0", Units="cm"))
	float IdleWanderMinDistance = 600.0f;
	/** 돌아다닐 지점 도착 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Idle", meta=(ClampMin="10.0", Units="cm"))
	float IdleWanderAcceptanceRadius = 150.0f;
	/** 지점을 찾지 못했거나 이동이 막힌 뒤 다시 시도하기까지의 시간(그동안 대기 동작을 한다). */
	UPROPERTY(EditDefaultsOnly, Category="Idle", meta=(ClampMin="0.1", Units="s"))
	float IdleWanderRetrySeconds = 2.0f;
	/** 멈출 때마다 이 중 하나를 무작위로 골라 원래 속도로 끝까지 재생한다. 비우면 기본 대기 자세로 서 있다가 바로 다음 지점으로 간다. */
	UPROPERTY(EditDefaultsOnly, Category="Idle")
	TArray<FPDOctoAnimClip> IdleMotions;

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
	float MeleeStartRange = 250.0f;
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
	float MeleeRecoverySeconds = 0.8f;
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

	/** 1·2타 동작 후보(AM_Octo_Melee의 Melee_A·Melee_B 섹션). 공격마다 직전과 다른 동작을 랜덤으로 고른다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Animation")
	TArray<FPDOctoMeleeAnim> MeleeNormalAnims;
	/** 마무리 동작(AM_Octo_Melee의 Finisher_Smash 섹션). */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Animation")
	FPDOctoMeleeAnim MeleeFinisherAnim;

	// ---- 근접 FX(연출 전용, 판정과 무관). 데디케이티드 서버는 띄우지 않는다. FX 항목은 나이아가라·Cascade(파티클 시스템) 둘 다 넣을 수 있다. ----

	/** 1·2타 휘두르는 순간 손(동작의 StrikeBone) 위치에 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX")
	TObjectPtr<UFXSystemAsset> MeleeStrikeFX;
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="0.01"))
	float MeleeStrikeFXScale = 1.0f;
	/** 마무리 판정 순간 원 중심 바닥에 띄운다(균열·눌린 자국). 방향은 고정 방향이다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX")
	TObjectPtr<UFXSystemAsset> MeleeFinisherCenterFX;
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="0.01"))
	float MeleeFinisherCenterFXScale = 1.0f;
	/** 마무리 판정 순간 원 테두리 바닥에 같은 간격으로 여러 개 띄운다(흙먼지). 각 FX는 원 바깥쪽을 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX")
	TObjectPtr<UFXSystemAsset> MeleeFinisherEdgeFX;
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="0.01"))
	float MeleeFinisherEdgeFXScale = 1.0f;
	/** 테두리 FX 개수. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(ClampMin="1", ClampMax="16"))
	int32 MeleeFinisherEdgeFXCount = 6;
	/** 테두리 FX를 원 반경에서 바깥쪽으로 더 미는 거리. 음수면 안쪽이다. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX", meta=(Units="cm"))
	float MeleeFinisherEdgeFXOffset = 0.0f;
	/** 마무리(내려찍기) 판정 순간 근처 플레이어 카메라 흔들림. 중심은 마무리 원 중심. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|FX")
	FPDOctoCameraShake MeleeFinisherShake;

	// ---- 연계 근접: 돌진 정상 종료 뒤 다음 공격으로 시작하는 근접(같은 연타, 짧은 전조). 일반 근접 재사용 대기를 무시하고 시작한다. ----

	/** 연계 근접 전조 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Combo", meta=(ClampMin="0.05", Units="s"))
	float MeleeComboWindupSeconds = 0.5f;
	/** 연계 근접 방향 고정 시각(시작 후). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Combo", meta=(ClampMin="0.0", Units="s"))
	float MeleeComboLockSeconds = 0.3f;
	/** 돌진 종료 지점에서 몸 정면 기준 이 각도(전체) 안, 근접 시작 거리 안의 활동 가능한 플레이어 중 가장 가까운 대상에게 연계한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Melee|Combo", meta=(ClampMin="1.0", ClampMax="360.0", Units="deg"))
	float MeleeComboAngleDegrees = 120.0f;

	// ---- 돌진: 전조(표적 쪽 회전 → 고정) → 고정 방향으로 ChargeDistance만큼 구르기(코드 이동, 루트 이동 미적용) → 끝난 방식별 회복 ----

	/** 표적과 캡슐 표면 사이 수평 거리가 이 구간 안이면 돌진을 시작할 수 있다(근접 거리 밖, 경로 유효, 재사용 대기 끝). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="cm"))
	float ChargeMinRange = 500.0f;
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="cm"))
	float ChargeMaxRange = 2000.0f;
	/** 시작 시점 표적까지의 직선 경로 검사 간격(조건이 매 프레임 비싼 검사를 하지 않게). */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.05", Units="s"))
	float ChargePathCheckIntervalSeconds = 0.5f;
	/** 전조 시간(표적 쪽으로 돈다). 이어서 제자리 회전 가속(ChargeSpinUpSeconds) 뒤 돌진한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.05", Units="s"))
	float ChargeWindupSeconds = 0.4f;
	/** 방향 고정 시각(시작 후). 전조 시간 이상이면 전조가 끝나 회전 가속을 시작할 때 고정한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeLockSeconds = 0.4f;
	/**
	 * 전조 뒤 제자리 회전 가속 시간. 이동·피해 없이 구르기 동작의 재생 속도가 ChargeSpinUpStartRate에서 ChargeRollRate까지 점점 빨라지고,
	 * 최고 속도에 이르면 고정 방향으로 돌진한다(예고 구간). 0이면 전조 뒤 바로 돌진한다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeSpinUpSeconds = 0.8f;
	/** 회전 가속을 시작할 때 구르기 동작의 재생 배율. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.05"))
	float ChargeSpinUpStartRate = 0.3f;
	/** 회전 가속 끝·돌진 중 동작의 재생 배율. 달리기 동작이면 돌진 속도 ÷ (동작 발 속도 × 메시 크기)로 맞춘다. 2페이즈는 실행 속도 ÷ 커지는 배율을 곱한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.05"))
	float ChargeRollRate = 1.5f;
	/** 전조·돌진 중 몸 회전 속도. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="deg/s"))
	float ChargeTurnRateDegrees = 270.0f;
	/** 고정 방향으로 가는 거리(출발 지점 기준). 표적을 지나쳐 계속 간다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="100.0", Units="cm"))
	float ChargeDistance = 1500.0f;
	/** 돌진 속도(회전 가속 뒤 바로 이 속도로 튀어 나간다). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="1.0", Units="cm/s"))
	float ChargeSpeed = 2100.0f;
	/** 돌진 출발 가속도(cm/s²). 크면 회전 가속 끝에 바로 최고 속도로 튀어 나간다(옥토의 걷기 가속도보다 작으면 걷기 가속도를 쓴다). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="1.0"))
	float ChargeAcceleration = 20000.0f;
	/** 지나간 구간에 닿은 플레이어에게 돌진당 1회. 넉백은 첫 버전 없음(D06). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	FPDOctoStrikeEffect ChargeEffect = MakeDefaultChargeEffect();
	/**
	 * 정상 종료 직전 감속 시간. 종료점까지 남은 거리가 (돌진 속도 × 이 시간 ÷ 2) 안에 들어오면 정지 동작을 시작하고,
	 * 이 시간 동안 일정하게 감속하며 미끄러져 종료점에 멈춘다(종료점·돌진 거리는 그대로). 멈출 때까지 피해 판정이 이어진다.
	 * 0이면 종료점에서 바로 멈춘다. 벽 충돌·경계 도달은 감속 없이 멈춘다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeBrakeSeconds = 0.35f;
	/** 정상 종료 뒤 회복(감속으로 멈춘 뒤부터). 이어서 연계 근접을 시도한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeArrivedRecoverySeconds = 0.3f;
	/** 벽·지형 충돌 뒤 긴 회복(반격 기회). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeWallRecoverySeconds = 3.0f;
	/** 아레나 경계 도달·정지 뒤 일반 회복. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeHaltedRecoverySeconds = 1.0f;
	/** 돌진이 끝난 뒤 다음 돌진까지의 대기. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeCooldownSeconds = 5.0f;
	/** 고정 직선에서 옆으로 이만큼 밀리면 벽을 타고 미끄러진 것으로 보고 벽 충돌로 끝낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="1.0", Units="cm"))
	float ChargeMaxLateralDeviation = 50.0f;
	/** 예상 시간(거리 ÷ 속도)을 이만큼 넘겨도 끝나지 않으면 정지로 끝낸다(막힌 것 없이 못 움직이는 경우). */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeTimeoutPaddingSeconds = 1.0f;

	/**
	 * 돌진 동작은 구간 목록으로 지정한다(순서대로 이어 재생, 마지막 구간의 반복 표시를 켜면 단계가 끝날 때까지 반복).
	 * 전조: 목록 전체를 전조 시간에 맞춰 늘이거나 줄여 재생한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Animation")
	TArray<FPDOctoAnimClip> ChargeWindupClips;
	/** 구르기: 원래 속도. 들어가는 구간 뒤 반복 구간을 돌진이 끝날 때까지 반복한다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Animation")
	TArray<FPDOctoAnimClip> ChargeRollClips;
	/** 정상 종료·경계 도달·정지 회복: 원래 속도. 회복이 먼저 끝나면 다음 동작으로 넘어간다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Animation")
	TArray<FPDOctoAnimClip> ChargeStopClips;
	/** 벽 충돌 회복: 원래 속도(예: 쓰러짐 → 기절 반복). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|Animation")
	TArray<FPDOctoAnimClip> ChargeWallClips;

	/** 벽 충돌 순간 옥토 정면 바닥(캡슐 앞)에 띄운다(연출 전용, 데디케이티드 서버 제외). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	TObjectPtr<UFXSystemAsset> ChargeWallFX;
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX", meta=(ClampMin="0.01"))
	float ChargeWallFXScale = 1.0f;
	/** 돌진 출발 순간 옥토 발밑 바닥(흙먼지 등). 방향은 고정 방향. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	FPDOctoFX ChargeStartFX;
	/** 돌진하는 동안 일정 간격으로 손발 아래 바닥에 띄운다(발자국·파편). 간격마다 ChargeFootstepBones를 차례로 돈다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	FPDOctoFX ChargeFootstepFX;
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX", meta=(ClampMin="0.03", Units="s"))
	float ChargeFootstepIntervalSeconds = 0.12f;
	/** 발자국을 띄울 옥토 메시 뼈(차례로). 비우거나 없는 뼈면 옥토 발밑 중앙에 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	TArray<FName> ChargeFootstepBones = { TEXT("hand_l"), TEXT("foot_r"), TEXT("hand_r"), TEXT("foot_l") };
	/** 돌진 전조 동안 몸에 붙는 FX(힘을 모으는 불씨 등). 전조가 끝나면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	FPDOctoFX ChargeWindupFX;
	/** 돌진 전조 FX를 붙일 옥토 메시 소켓·뼈. 없으면 메시 기준점. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	FName ChargeWindupFXSocket = TEXT("spine_03");
	/** 벽 충돌 순간 근처 플레이어 카메라 흔들림. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	FPDOctoCameraShake ChargeWallShake;
	/** 돌진 출발 순간 근처 플레이어 카메라 흔들림. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	FPDOctoCameraShake ChargeStartShake;
	/** 돌진하는 동안 ChargeRunShakeIntervalSeconds마다 옥토 위치 기준으로 흔든다(지나가는 진동). 짧은 흔들림 에셋을 쓴다(겹쳐 쌓이지 않게 간격보다 짧게). */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	FPDOctoCameraShake ChargeRunShake;
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX", meta=(ClampMin="0.05", Units="s"))
	float ChargeRunShakeIntervalSeconds = 0.25f;

	// ---- 도약: 전조(표적 쪽 회전, 착지점 추적 → 고정) → 포물선 비행(코드 이동, 루트 이동 미적용) → 착지 범위 피해·넉백 → 회복 ----
	// 착지점은 표적 발밑 바닥이다(구역 안·NavMesh 근처·옥토 캡슐이 들어감·포물선이 막히지 않음).

	/** 표적과 캡슐 표면 사이 수평 거리가 이 구간 안이면 도약을 시작할 수 있다. 돌진 구간과 겹치지 않게 둔다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="cm"))
	float LeapMinRange = 2000.0f;
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="cm"))
	float LeapMaxRange = 3500.0f;
	/** 켜면 돌진 거리 구간에서도 돌진 직선 경로가 막혀 있으면 도약을 시작할 수 있다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap")
	bool bLeapWhenChargePathBlocked = true;
	/** 착지점 검사 간격(시작 조건과 전조 중 착지점 추적). 매 프레임 비싼 검사를 하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.05", Units="s"))
	float LeapGoalCheckIntervalSeconds = 0.5f;
	/** 전조 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.05", Units="s"))
	float LeapWindupSeconds = 1.2f;
	/**
	 * 착지점 고정 시각(시작 후). 고정 전에는 표적 발밑을 따라가며 유효한 지점일 때만 착지점을 바꾸고,
	 * 고정 순간에는 마지막으로 유효했던 지점을 쓴다(취소하지 않는다). 전조보다 크면 도약 직전에 고정한다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="s"))
	float LeapLockSeconds = 0.9f;
	/** 전조·비행 중 몸 회전 속도. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="deg/s"))
	float LeapTurnRateDegrees = 270.0f;
	/** 이륙부터 착지까지 시간(거리와 무관하게 고정). 공중 동작 길이에 맞춘다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.1", Units="s"))
	float LeapFlightSeconds = 0.9f;
	/** 출발·착지 높이를 잇는 직선 위로 포물선 꼭대기가 올라가는 높이. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="cm"))
	float LeapArcHeight = 400.0f;
	/** 도약 체공 강도. 1이면 일정한 속도(멈춤 없는 포물선), 클수록 빠르게 솟아 꼭대기에서 오래 멈칫하고 빠르게 내려찍는다(비행 시간·경로는 그대로). */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="1.0", ClampMax="5.0"))
	float LeapHangStrength = 1.0f;
	/** 꼭대기에 닿는 시점(비행 시간 비율). 0.5보다 크면 오르는 데 더 걸리고 내려찍기가 짧고 빠르다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.1", ClampMax="0.9"))
	float LeapApexTimeRatio = 0.5f;
	/**
	 * 도움닫기: 전조가 끝나면 고정한 착지점 쪽으로 이 거리만큼 달린 뒤 그 자리에서 뛰어오른다(착지점은 그대로).
	 * 착지점까지 거리의 절반을 넘지 않는다. 벽·경계 앞에서는 그 자리에서 뛰어오른다. 0이면 제자리에서 뛴다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="cm"))
	float LeapRunUpDistance = 600.0f;
	/** 도움닫기 속도. 2페이즈는 실행 속도 배율을 곱한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="1.0", Units="cm/s"))
	float LeapRunUpSpeed = 1400.0f;
	/**
	 * 비행 동작 목록에서 자세를 풀기 시작하는 구간 번호(0부터). 그 앞 구간(뛰어오르기·구르기)은 비행 시작부터 LeapUnfurlProgress까지,
	 * 그 구간부터(마지막 반복 구간 제외)는 거기서 착지까지에 맞춰 늘이거나 줄여 재생한다. 0 이하이거나 목록 밖이면 목록 전체를 비행 시간에 맞춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	int32 LeapUnfurlClipIndex = -1;
	/** 자세를 풀기 시작하는 시점(포물선 진행 비율, 0.5 = 꼭대기). 착지 직전으로 둘수록 자세 풀기가 빨라진다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation", meta=(ClampMin="0.05", ClampMax="0.95"))
	float LeapUnfurlProgress = 0.8f;
	/** 착지 범위·피해·넉백. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap")
	FPDOctoLeapStrike LeapStrike = MakeDefaultLeapStrike();
	/** 착지 성공 뒤 회복. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="s"))
	float LeapRecoverySeconds = 1.0f;
	/** 공중에서 막히거나 착지에 실패해 떨어진 뒤, 바닥에 닿고 나서의 회복. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="s"))
	float LeapFailedRecoverySeconds = 1.0f;
	/** 도약이 끝난 뒤 다음 도약까지의 대기. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="s"))
	float LeapCooldownSeconds = 7.0f;

	/** 전조: 목록 전체를 전조 시간에 맞춰 늘이거나 줄여 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	TArray<FPDOctoAnimClip> LeapWindupClips;
	/**
	 * 도움닫기: 원래 속도(발 속도는 몽타주 구간 재생 속도로 맞춘다). 마지막 구간의 반복을 켜면 뛰어오를 때까지 반복한다.
	 * 비우면 이동 블렌드 스페이스의 달리기가 보인다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	TArray<FPDOctoAnimClip> LeapRunUpClips;
	/** 비행: 비행 시간에 맞춰 늘이거나 줄여 재생한다(LeapUnfurlClipIndex 참고). 마지막 구간의 반복을 켜면 착지까지 반복한다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	TArray<FPDOctoAnimClip> LeapFlightClips;
	/** 착지 성공 회복: 원래 속도, 착지 순간부터 재생한다(내려찍기). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	TArray<FPDOctoAnimClip> LeapLandClips;
	/** 실패 낙하(공중에서 막힘·착지 실패 뒤 바닥에 닿기까지): 원래 속도. 비우면 비행 동작을 이어 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	TArray<FPDOctoAnimClip> LeapFallClips;
	/** 실패 회복(바닥에 닿은 뒤): 원래 속도. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	TArray<FPDOctoAnimClip> LeapFailClips;

	/** 착지 성공 순간 옥토 발밑 바닥에 띄운다(연출 전용, 데디케이티드 서버 제외). 착지점 예고는 추후 추가. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX")
	TObjectPtr<UFXSystemAsset> LeapLandFX;
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX", meta=(ClampMin="0.01"))
	float LeapLandFXScale = 1.0f;
	/** 이륙 순간 출발 지점 바닥(흙먼지·파편). 방향은 고정 방향. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX")
	FPDOctoFX LeapTakeoffFX;
	/** 내려찍기 FX(궤적 등). 비행 중 LeapSlamFXTimeRatio 시점에 옥토 몸(캡슐)에 붙여 띄운다(정면 = 옥토 정면). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX")
	FPDOctoFX LeapSlamFX;
	/** 내려찍기 FX를 띄우는 비행 시간 비율(0 이륙, 1 착지). */
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX", meta=(ClampMin="0.0", ClampMax="1.0"))
	float LeapSlamFXTimeRatio = 0.75f;
	/** 도약 전조 중 발밑 바닥 FX(웅크리며 땅을 박차는 먼지 등). 전조 시작 후 LeapWindupFXSeconds에 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX")
	FPDOctoFX LeapWindupFX;
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX", meta=(ClampMin="0.0", Units="s"))
	float LeapWindupFXSeconds = 0.0f;
	/** 착지 성공 순간 근처 플레이어 카메라 흔들림. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX")
	FPDOctoCameraShake LeapLandShake;

	// ---- 돌 투척: 내려찍기(전조) → 옥토 둘레에 돌 N개가 솟음 → 돌마다 집기 → 조준(표적 추적 → 고정) → 던짐 → 다 던지면 회복 ----
	// 던질 때마다 표적을 다시 고른다(첫 돌은 현재 표적, 이후 보이는 유효 플레이어를 돌아가며). 돌은 처음 막힌 곳에 꽂혀 범위 피해·넉백을 주고
	// 일정 시간 엄폐물로 남는다. 바닥·손·비행·꽂힌 돌은 사망·레이드 종료·상태 이탈에서 모두 사라진다.

	/** 표적과 캡슐 표면 사이 수평 거리가 이 구간 안이면 투척을 시작할 수 있다. 근접·돌진·도약이 안 될 때 고른다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="cm"))
	float ThrowMinRange = 800.0f;
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="cm"))
	float ThrowMaxRange = 3500.0f;
	/** 시작 조건의 투척 궤적 검사 간격. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.05", Units="s"))
	float ThrowPathCheckIntervalSeconds = 0.5f;
	/** 레이드 시작 인원(1~4인)별 솟는 돌 개수. 범위 밖 인원은 가장 가까운 칸을 쓴다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw")
	TArray<int32> RockCountByStartingPlayerCount = {2, 2, 2, 2};
	/** 내려찍기 전조(시작 → 내려찍는 순간). 이 순간 돌이 솟기 시작한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.05", Units="s"))
	float ThrowSlamSeconds = 1.0f;
	/** 돌이 다 솟을 때까지(내려찍은 뒤 첫 집기 전). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.05", Units="s"))
	float RockRiseSeconds = 1.0f;
	/** 솟기 시작할 때 바닥 아래 깊이. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="cm"))
	float RockRiseDepth = 150.0f;
	/** 돌을 놓는 고리 반경(옥토 캡슐 표면에서). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="cm"))
	float RockRingDistance = 200.0f;
	/** 돌 크기 기준 반경. 놓을 자리 검사와 비행 충돌 검사에 쓴다. 돌 메시 크기에 맞춘다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="1.0", Units="cm"))
	float RockRadius = 50.0f;
	/** 돌 하나: 집기(돌 쪽으로 돌아 집음) 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.05", Units="s"))
	float RockGrabSeconds = 0.6f;
	/** 집기 시작 뒤 손이 돌을 잡는 시각(집기 동작에서 손이 바닥에서 올라오기 시작하는 순간). 집기 시간 이상이면 집기 끝에 잡는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float RockGrabAttachSeconds = 0.55f;
	/** 잡는 순간 바닥의 돌이 손까지 끌려오는 시간. 0이면 바로 손에 붙는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float RockGrabBlendSeconds = 0.25f;
	/** 돌 하나: 조준(표적 추적 → 고정 → 던지는 순간) 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.05", Units="s"))
	float RockAimSeconds = 0.9f;
	/** 조준 시작 후 목표를 고정하는 시각. 조준 시간보다 크면 던지기 직전에 고정한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float RockAimLockSeconds = 0.6f;
	/**
	 * 예측 조준 반영 비율. 조준 고정 때 표적 발밑에서 (수평 속도 × 고정부터 착지까지 시간 × 이 값)만큼 앞으로 당겨 던진다.
	 * 고정부터 착지까지 = 고정 뒤 던지기까지 남은 조준 시간 + 비행 시간. 1이면 그대로 직진할 때 정확히 맞고, 낮을수록 피할 여지가 크다. 0이면 예측하지 않는다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0"))
	float ThrowLeadRatio = 0.6f;
	/** 예측 조준으로 앞당기는 최대 수평 거리. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="cm"))
	float ThrowLeadMaxDistance = 400.0f;
	/**
	 * 돌 집기·조준 중 상체를 돌·표적 쪽으로 비트는 최대 각도. 이보다 벗어날 때만 몸 전체가 따라 돈다(그 각도 안으로 들어올 만큼만).
	 * 비트는 각도는 APDOcto::GetUpperBodyAimYaw로 ABP_Octo가 척추에 나눠 적용한다. 0이면 몸 전체가 표적을 따라 돈다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", ClampMax="120.0", Units="deg"))
	float ThrowAimTwistLimitDegrees = 60.0f;
	/** 던진 뒤 다음 돌을 집기 전까지(팔로스루). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float RockFollowSeconds = 0.3f;
	/**
	 * 돌 사이 도발(딜 타임): 던진 뒤 다음 돌이 남아 있으면 이 시간 동안 도발 동작(ThrowTauntClips)을 하고 다음 돌을 집는다.
	 * 마지막 돌 뒤에는 하지 않는다. 0이면 도발 없이 바로 다음 돌을 집는다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float RockTauntSeconds = 0.6f;
	/** 마지막 돌을 던진 뒤 회복. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float ThrowRecoverySeconds = 0.5f;
	/** 투척이 끝난 뒤 다음 투척까지의 대기. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float ThrowCooldownSeconds = 10.0f;

	// ---- 천장 좀비 낙하(O3~O5): 돌 투척 내려찍는 순간 맵에 배치한 낙하 지점(APDOctoZombieDropPoint)에 예고 FX → 예고 시간 뒤 좀비가 래그돌로 떨어진다. ----
	/** 떨어뜨릴 좀비 클래스. 비우면 낙하하지 않는다. 가장 가까운 플레이어를 쫓는다(방해 역할). */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop")
	TSubclassOf<APDZombie> ZombieDropClass;
	/**
	 * 떨어뜨린 좀비만 수치 에셋 최대 체력에 곱하는 배율. 같은 좀비 BP(방해 좀비)를 쓰는 빅원 파견 등 다른 곳은 그대로다.
	 * 0.6 = 방해 좀비 80 → 48: 샷건(산탄 12 x 8) 한 발에 산탄 절반(4개)만 맞아도 죽는다(2026-12-09 사용자 요청).
	 */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop", meta=(ClampMin="0.01"))
	float ZombieDropHealthScale = 0.6f;
	/** 레이드 시작 인원(1~4인)별 한 번에 떨어뜨리는 좀비 수. 범위 밖 인원은 가장 가까운 칸을 쓴다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop")
	TArray<int32> ZombieDropCountByStartingPlayerCount = {4, 6, 8, 10};
	/** 살아 있는 낙하 좀비(예고 중 포함) 동시 상한. 넘는 만큼은 떨어뜨리지 않는다. 0이면 상한 없음. */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop", meta=(ClampMin="0"))
	int32 ZombieDropAliveCap = 0;
	/** 예고 FX(천장 먼지·돌 부스러기)를 띄운 뒤 좀비가 떨어지기까지. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop", meta=(ClampMin="0.0", Units="s"))
	float ZombieDropWarningSeconds = 0.7f;
	/** 낙하 지점에서 띄우는 예고 FX. */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop")
	FPDOctoFX ZombieDropWarningFX;
	/** 착지 뒤 일어서기 동작(엘리트 좀비가 던진 좀비와 같은 것). 비우면 정해진 시간 뒤 바로 선다. */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop")
	TObjectPtr<UAnimSequence> ZombieDropGetUpAnimation;
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop", meta=(ClampMin="0.1"))
	float ZombieDropGetUpPlayRate = 1.2f;
	/** 떨어지는 동안 동작(선택). 엘리트 좀비의 던져진 비행 동작과 같은 것을 쓸 수 있다. */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop")
	TObjectPtr<UAnimSequence> ZombieDropFlightAnimation;
	/**
	 * 낙하 지점 고르기: 지점마다 가장 가까운 플레이어까지 거리로 줄 세워 가까운 쪽 이 비율(최소 떨어뜨릴 수만큼) 안에서 무작위로 고른다.
	 * 1이면 모든 지점에서 무작위. 떨어뜨릴 수가 지점 수보다 많으면 같은 지점에 둘레로 나눠 떨어뜨린다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="ZombieDrop", meta=(ClampMin="0.0", ClampMax="1.0"))
	float ZombieDropNearPointRatio = 0.5f;
	/** 전조·집기·조준 중 몸 회전 속도. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="deg/s"))
	float ThrowTurnRateDegrees = 240.0f;
	/**
	 * 포물선 꼭대기 높이(던지는 위치와 고정 지점 중 높은 쪽 위로). 높을수록 오래 날고 수평 속도는 느려진다.
	 * 고정 지점에 닿을 때까지 막히지 않으면 같은 포물선을 따라 계속 내려간다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="cm"))
	float RockArcHeight = 300.0f;
	/** 돌에 거는 중력 가속도(포물선 모양). 단위 cm/s². 클수록 빠르고 날카로운 궤적이다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="1.0"))
	float RockGravity = 1960.0f;
	/** 이 시간 안에 아무 데도 막히지 않으면 그 자리에서 꽂힌 것으로 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.1", Units="s"))
	float RockMaxFlightSeconds = 3.0f;
	/** 날아가는 동안 돌 외형(메시)이 도는 속도. 축은 던질 때 기기마다 무작위(연출, 복제 없음). 0이면 돌지 않는다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="deg"))
	float RockSpinDegreesPerSecond = 360.0f;
	/** 꽂힌 지점 범위·피해·넉백(돌마다 1회). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw")
	FPDOctoLeapStrike RockImpact = MakeDefaultRockImpact();
	/** 꽂힌 돌이 엄폐물로 남는 시간. 끝나면 FX와 함께 사라진다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Throw", meta=(ClampMin="0.0", Units="s"))
	float RockEmbedSeconds = 6.0f;
	/** 돌 액터(BP에서 메시·머티리얼·충돌 지정). 비우면 C++ 기본 돌(메시 없음)을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Throw")
	TSubclassOf<APDOctoRock> RockClass;
	/** 돌을 드는 옥토 메시 소켓. 없으면 옥토 정면 캡슐 위쪽에 든다. */
	UPROPERTY(EditDefaultsOnly, Category="Throw")
	FName RockHandSocket = TEXT("RockAttachPoint");
	/** 돌을 쥐는 손 뼈. 손 소켓은 원본 크기 돌의 중심이라, 돌 메시를 작게 쓰면 손과 소켓 사이를 그 비율만큼 좁혀 돌이 손에 붙어 보이게 한다. 없으면 보정하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Throw")
	FName RockGripBone = TEXT("hand_r");

	/** 각 구간 동작. 내려찍기·솟음·집기·조준·던진 뒤는 그 구간 시간에 맞춰 늘이거나 줄여 재생하고, 회복은 원래 속도다. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|Animation")
	TArray<FPDOctoAnimClip> ThrowSlamClips;
	UPROPERTY(EditDefaultsOnly, Category="Throw|Animation")
	TArray<FPDOctoAnimClip> ThrowRiseClips;
	UPROPERTY(EditDefaultsOnly, Category="Throw|Animation")
	TArray<FPDOctoAnimClip> ThrowGrabClips;
	UPROPERTY(EditDefaultsOnly, Category="Throw|Animation")
	TArray<FPDOctoAnimClip> ThrowAimClips;
	UPROPERTY(EditDefaultsOnly, Category="Throw|Animation")
	TArray<FPDOctoAnimClip> ThrowFollowClips;
	/** 돌 사이 도발: 도발 시간(RockTauntSeconds)에 맞춰 늘이거나 줄여 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|Animation")
	TArray<FPDOctoAnimClip> ThrowTauntClips;
	UPROPERTY(EditDefaultsOnly, Category="Throw|Animation")
	TArray<FPDOctoAnimClip> ThrowRecoveryClips;

	/** 내려찍는 순간 옥토 발밑(모래바람 등). */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX ThrowSlamFX;
	/** 내려찍는 순간 근처 플레이어 카메라 흔들림. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoCameraShake ThrowSlamShake;
	/** 손이 돌을 잡는 순간(RockGrabAttachSeconds) 그 손 아래 바닥(땅을 짚어 뽑는 충격). */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockGrabFX;
	/** 돌마다 솟기 시작할 때 그 자리 바닥. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockRiseFX;
	/** 바닥에 선 돌에 붙는 FX(집으면 끈다). */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockIdleFX;
	/** 던지는 순간 돌 위치. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockThrowFX;
	/** 날아가는 돌에 붙는 자취(꽂히면 끈다). */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockTrailFX;
	/** 꽂히는 순간 꽂힌 지점. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockImpactFX;
	/** 꽂힘 범위 피해를 받은 플레이어마다 그 몸 위치에 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockHitCharacterFX;
	/** 돌이 꽂히는 순간 꽂힌 지점 기준 근처 플레이어 카메라 흔들림. */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoCameraShake RockImpactShake;
	/** 돌이 사라질 때(유지 시간 끝·정리). */
	UPROPERTY(EditDefaultsOnly, Category="Throw|FX")
	FPDOctoFX RockDespawnFX;

	// ---- 2페이즈(D11~D14): HP 임계 → 예약 → 현재 공격 마무리 → 돌 정리 → 변신(무적·성장) → 재개 대기 → 2페이즈. ----
	/** 현재 HP / 최대 HP가 이 값 이하가 되면 변신을 예약한다(한 번만). 같은 피해로 0이 되면 사망이 먼저다. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.0", ClampMax="1.0"))
	float Phase2HealthRatio = 0.5f;
	/** 변신 시간(무적 구간). 이 동안 몸(메시·캡슐)이 부드럽게 커진다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.1", Units="s"))
	float TransformSeconds = 3.0f;
	/** 변신이 끝난 뒤 공격을 시작하지 않고 기다리는 시간(무적 아님). */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.0", Units="s"))
	float TransformResumeSeconds = 1.0f;
	/**
	 * 2페이즈 몸 크기 배율. BP의 메시 상대 크기와 캡슐 크기(1페이즈)에 곱한다(발 높이 고정).
	 * 변신 자리에서 커진 캡슐이 벽에 걸리고 가까운 빈자리도 없으면 캡슐은 그대로 두고 메시만 키운다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="1.0"))
	float Phase2GrowthScale = 1.5f;
	/** 2페이즈 실행 속도 배율. 근접 연타 간격·돌진 속도·도약 비행 시간·돌 집기/던진 뒤 시간·돌 비행 속도에 적용한다. 전조·조준·회복은 그대로. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="1.0"))
	float Phase2ExecutionSpeedScale = 1.2f;
	/** 2페이즈 근접 범위 배율(시작 거리·부채꼴 거리·마무리 원·높이 허용·타격 FX). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.1"))
	float Phase2MeleeRangeScale = 1.5f;
	/** 2페이즈 근접 피해 배율. 넉백 세기는 그대로. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.0"))
	float Phase2MeleeDamageScale = 1.5f;
	/** 2페이즈 돌진 피해 배율. 돌진 판정 폭은 커진 캡슐을 따른다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.0"))
	float Phase2ChargeDamageScale = 1.5f;
	/** 2페이즈 도약 착지 범위 배율(반경·높이 허용·착지 FX). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.1"))
	float Phase2LeapRangeScale = 1.5f;
	/** 2페이즈 도약 착지 피해 배율. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.0"))
	float Phase2LeapDamageScale = 1.5f;
	/** 2페이즈 돌 꽂힘 범위 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.1"))
	float Phase2RockRangeScale = 1.0f;
	/** 2페이즈 돌 꽂힘 피해 배율. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.0"))
	float Phase2RockDamageScale = 1.5f;
	/** 2페이즈 추격 이동 속도 배율. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(ClampMin="0.1"))
	float Phase2MoveSpeedScale = 1.0f;
	/** 2페이즈 감지 시야 눈 높이(SightEyeHeightOffset 대신). 커진 몸 기준. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Phase", meta=(Units="cm"))
	float Phase2SightEyeHeightOffset = 105.0f;
	/** 변신 동작. 변신 시간에 맞춰 늘이거나 줄여 재생한다. 비우면 동작 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|Animation")
	TArray<FPDOctoAnimClip> TransformClips;
	/** 변신 시작 순간 옥토 발밑 FX. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FPDOctoFX TransformFX;
	/** 변신 시작 순간 함께 띄우는 두 번째 FX(포효 충격파 등). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FPDOctoFX TransformRoarFX;
	/** 변신 시작 순간 근처 플레이어 카메라 흔들림. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FPDOctoCameraShake TransformShake;
	/** 변신이 끝나 2페이즈가 되는 순간 발밑 FX. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FPDOctoFX TransformEndFX;
	/** 2페이즈 동안 몸에 붙는 FX(오라). 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FPDOctoFX Phase2AuraFX;
	/** 오라를 붙일 옥토 메시 뼈·소켓(상체 spine_03 등). 비우거나 없는 이름이면 메시 원점(발밑). */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FName Phase2AuraSocket = TEXT("spine_03");
	/**
	 * 2페이즈 몸 표현에 쓸 메시 머티리얼 스칼라 파라미터 이름(Rampage 몸 머티리얼의 분노 상태 Enrage 등). 비우면 바꾸지 않는다.
	 * 변신 동안 0 → Phase2ScalarValue로 커지고 2페이즈 동안 유지, 귀환 초기화에서 0.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FName Phase2ScalarParameter;
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	float Phase2ScalarValue = 1.0f;
	/** 2페이즈 몸 색 강조에 쓸 메시 머티리얼 벡터 파라미터 이름(기본값이 0인 발광 색 등). 비우면 바꾸지 않는다. 변신 동안 0 → Phase2Color로 커진다. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FName Phase2ColorParameter;
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	FLinearColor Phase2Color = FLinearColor(1.0f, 0.05f, 0.0f, 1.0f);
	/** 2페이즈 공격 FX 교체(분노 버전 등). 비운 항목은 1페이즈 FX를 그대로 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	TObjectPtr<UFXSystemAsset> Phase2MeleeStrikeFX;
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	TObjectPtr<UFXSystemAsset> Phase2MeleeFinisherCenterFX;
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	TObjectPtr<UFXSystemAsset> Phase2MeleeFinisherEdgeFX;
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	TObjectPtr<UFXSystemAsset> Phase2ChargeWallFX;
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	TObjectPtr<UFXSystemAsset> Phase2LeapLandFX;
	UPROPERTY(EditDefaultsOnly, Category="Phase|FX")
	TObjectPtr<UFXSystemAsset> Phase2LeapSlamFX;

	// ---- 효과음(연출 전용, 데디케이티드 서버 제외). 순간마다 여러 소리를 겹쳐 재생한다(목소리 + 효과음 등). ----
	/** 모든 옥토 소리에 적용하는 3D 감쇠(거리에 따라 줄어듦). 비우면 소리 에셋 설정을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Sound")
	TObjectPtr<USoundAttenuation> SoundAttenuation;
	/** 모든 옥토 소리에 적용하는 사운드 클래스(플레이어 효과음 볼륨 설정). 비우면 소리 에셋 설정을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Sound")
	TObjectPtr<USoundClass> SoundClass;
	/** 근접 1·2타 휘두르는 순간(타격 판정 순간). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Melee")
	TArray<FPDOctoSound> MeleeSwingSounds;
	/** 근접 3타 내려찍기 판정 순간(마무리 원 중심). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Melee")
	TArray<FPDOctoSound> MeleeFinisherSounds;
	/** 돌진 전조 시작. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Charge")
	TArray<FPDOctoSound> ChargeWindupSounds;
	/** 돌진 출발 순간(몸에 붙어 따라간다. 거친 숨소리 등). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Charge")
	TArray<FPDOctoSound> ChargeStartSounds;
	/** 돌진 발자국 FX마다(ChargeFootstepIntervalSeconds 간격). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Charge")
	TArray<FPDOctoSound> ChargeFootstepSounds;
	/** 돌진 벽 충돌 순간. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Charge")
	TArray<FPDOctoSound> ChargeWallSounds;
	/** 도약 전조 시작. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Leap")
	TArray<FPDOctoSound> LeapWindupSounds;
	/** 도약 이륙 순간. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Leap")
	TArray<FPDOctoSound> LeapTakeoffSounds;
	/** 도약 착지 성공 순간. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Leap")
	TArray<FPDOctoSound> LeapLandSounds;
	/** 투척 바닥 내려찍는 순간. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Throw")
	TArray<FPDOctoSound> ThrowSlamSounds;
	/** 돌마다 솟기 시작할 때(돌 위치). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Throw")
	TArray<FPDOctoSound> RockRiseSounds;
	/** 돌이 솟는 동안 옥토가 포효하는 순간(몸을 따라감). 솟음 단계 시작 후 ThrowRoarSoundSeconds에 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Throw")
	TArray<FPDOctoSound> ThrowRoarSounds;
	/** 포효 소리 시각(솟음 단계 시작 후). 솟음 동작의 입이 벌어지는 순간에 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Throw", meta=(ClampMin="0.0", Units="s"))
	float ThrowRoarSoundSeconds = 0.97f;
	/** 손이 돌을 잡는 순간(손 아래). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Throw")
	TArray<FPDOctoSound> RockGrabSounds;
	/** 던지는 순간(돌 위치). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Throw")
	TArray<FPDOctoSound> RockThrowSounds;
	/** 돌이 꽂히는 순간(꽂힌 지점). */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Throw")
	TArray<FPDOctoSound> RockImpactSounds;
	/** 2페이즈 변신 시작 순간. */
	UPROPERTY(EditDefaultsOnly, Category="Sound|Phase")
	TArray<FPDOctoSound> TransformSounds;

	/** Base를 복제해 2페이즈 배율(실행 속도·패턴별 범위/피해·시야 높이)을 적용한 설정을 만든다. 2페이즈 동안 옥토가 이 설정을 쓴다. */
	static UPDOctoConfigData* MakePhase2Config(const UPDOctoConfigData& Base, UObject* Outer);

private:
	static FPDOctoLeapStrike MakeDefaultRockImpact()
	{
		FPDOctoLeapStrike Strike;
		Strike.Radius = 200.0f;
		Strike.Effect.Damage = 25.0f;
		Strike.Effect.KnockbackHorizontalSpeed = 700.0f;
		Strike.Effect.KnockbackVerticalSpeed = 250.0f;
		return Strike;
	}
	static FPDOctoLeapStrike MakeDefaultLeapStrike()
	{
		FPDOctoLeapStrike Strike;
		Strike.Effect.Damage = 40.0f;
		Strike.Effect.KnockbackHorizontalSpeed = 900.0f;
		Strike.Effect.KnockbackVerticalSpeed = 300.0f;
		return Strike;
	}
	static FPDOctoStrikeEffect MakeDefaultChargeEffect()
	{
		FPDOctoStrikeEffect Effect;
		Effect.Damage = 30.0f;
		return Effect;
	}
	static FPDOctoFinisherStrike MakeDefaultFinisher()
	{
		FPDOctoFinisherStrike Strike;
		Strike.Effect.Damage = 25.0f;
		Strike.Effect.KnockbackHorizontalSpeed = 900.0f;
		Strike.Effect.KnockbackVerticalSpeed = 300.0f;
		return Strike;
	}
};
