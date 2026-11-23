// 포함 기능
// - 옥토 전용 조절 수치(DA_OctoConfig). 옥토 BP가 참조하고, 판단·이동이 같은 값을 읽는다.
// - 인원별 HP·귀환 회복·헤드샷·낙하 피해 등 기존 보스 설정은 여기에 두지 않는다(기존 BP 속성).
// - 1단계: 판단 주기·발견·추격·수색·귀환. 2단계: 근접(전조·고정·연타·회복·범위·피해·넉백·동작·FX). 3단계: 돌진·연계 근접. 4단계: 도약. 나머지 패턴·페이즈는 해당 단계에서 추가한다.
// - 공유 설정만 담는다. 현재 표적·쿨타임 같은 개체별 상태는 저장하지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDOctoAttackTypes.h"
#include "PDOctoConfigData.generated.h"

class UAnimSequenceBase;
class UFXSystemAsset;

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
	/** 전조 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.05", Units="s"))
	float ChargeWindupSeconds = 1.2f;
	/** 방향 고정 시각(시작 후). 전조보다 크면 출발 직전에 고정한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="s"))
	float ChargeLockSeconds = 0.9f;
	/** 전조·돌진 중 몸 회전 속도. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="0.0", Units="deg/s"))
	float ChargeTurnRateDegrees = 270.0f;
	/** 고정 방향으로 가는 거리(출발 지점 기준). 표적을 지나쳐 계속 간다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="100.0", Units="cm"))
	float ChargeDistance = 1500.0f;
	/** 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge", meta=(ClampMin="1.0", Units="cm/s"))
	float ChargeSpeed = 1400.0f;
	/** 지나간 구간에 닿은 플레이어에게 돌진당 1회. 넉백은 첫 버전 없음(D06). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Charge")
	FPDOctoStrikeEffect ChargeEffect = MakeDefaultChargeEffect();
	/** 정상 종료 뒤 회복. 이어서 연계 근접을 시도한다. 시험값. */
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
	float ChargeCooldownSeconds = 8.0f;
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

	/** 벽 충돌 순간 옥토 정면 바닥(캡슐 앞)에 띄운다(연출 전용, 데디케이티드 서버 제외). 전조·구르기·멈춤 FX는 추후 추가. */
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX")
	TObjectPtr<UFXSystemAsset> ChargeWallFX;
	UPROPERTY(EditDefaultsOnly, Category="Charge|FX", meta=(ClampMin="0.01"))
	float ChargeWallFXScale = 1.0f;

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
	/** 착지 범위·피해·넉백. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap")
	FPDOctoLeapStrike LeapStrike = MakeDefaultLeapStrike();
	/** 착지 성공 뒤 회복. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="s"))
	float LeapRecoverySeconds = 1.5f;
	/** 공중에서 막히거나 착지에 실패해 떨어진 뒤, 바닥에 닿고 나서의 회복. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="s"))
	float LeapFailedRecoverySeconds = 1.0f;
	/** 도약이 끝난 뒤 다음 도약까지의 대기. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Leap", meta=(ClampMin="0.0", Units="s"))
	float LeapCooldownSeconds = 10.0f;

	/** 전조: 목록 전체를 전조 시간에 맞춰 늘이거나 줄여 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|Animation")
	TArray<FPDOctoAnimClip> LeapWindupClips;
	/** 비행: 원래 속도. 마지막 구간의 반복을 켜면 착지까지 반복한다. */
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

	/** 착지 성공 순간 옥토 발밑 바닥에 띄운다(연출 전용, 데디케이티드 서버 제외). 이륙·비행 FX와 착지점 예고는 추후 추가. */
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX")
	TObjectPtr<UFXSystemAsset> LeapLandFX;
	UPROPERTY(EditDefaultsOnly, Category="Leap|FX", meta=(ClampMin="0.01"))
	float LeapLandFXScale = 1.0f;

private:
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
