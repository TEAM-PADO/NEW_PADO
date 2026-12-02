// 포함 기능
// - 원거리 적의 판단 후보·사격 능력·컨트롤러가 함께 읽는 상황 요약(FPDRangedSituation)
// - 행동 후보가 사격 능력에 내리는 사격 지시(FPDRangedFireOrder)와 이동 빠르기(EPDRangedMovePace)
// - 사격 사선에서 아군을 비키는 거리(FPDAllyLineClearance)
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "PDRangedTacticTypes.generated.h"

/** 이동 빠르기. 실제 속도는 적 BP의 값에 이동 속도 배율을 곱한다. */
UENUM(BlueprintType)
enum class EPDRangedMovePace : uint8
{
	Sneak,
	Walk,
	Jog,
	Sprint,
};

/** 같은 위협을 상대하는 동료에게 보이는 지금 역할. 행동 후보가 시작할 때 정하고 끝날 때 지운다. */
enum class EPDRangedSquadRole : uint8
{
	None,
	/** 엄폐를 끼고 위협 쪽으로 다가간다. */
	Advance,
	/** 위협을 다른 각도에서 보는 쪽으로 돈다. */
	Flank,
	/** 위협의 추정 위치에 끊어 쏴서 동료의 이동을 돕는다. */
	Suppress,
};

/** 사격 능력이 지금 무엇을 해도 되는가. */
UENUM(BlueprintType)
enum class EPDRangedFireMode : uint8
{
	/** 쏘지 않는다. 조준 정착은 계속한다. */
	HoldFire,
	/** 확정한 주 위협이 보이고 사선이 있으면 쏜다. */
	Engage,
	/** AimPoint를 겨누고 기다린다. 주 위협이 그 근처에 다시 보이면 짧은 반응으로 쏜다. 보이는 위협은 Engage처럼 쏜다. */
	Ambush,
	/** AimPoint에 짧게 끊어 쏜다(보이지 않는 위협 제압). */
	Suppress,
};

/**
 * 사격 사선에서 아군을 비키는 거리. 아군 몸(중심)이 사선에서 Clearance + 쏘는 곳까지 거리(m) × ClearancePerMeter 안이면 사선이 막힌 것으로 본다.
 * 사격 능력(방아쇠 직전)과 제압 사격(각이 나오는 자리 찾기)이 같은 값을 쓴다.
 */
USTRUCT(BlueprintType)
struct FPDAllyLineClearance
{
	GENERATED_BODY()
	/** 사선과 아군 몸 중심 사이의 최소 수평 거리. 몸 반지름에 여유를 더한 값이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ally Line", meta=(ClampMin="0", Units="cm")) float Clearance = 90.0f;
	/** 거리 1m마다 더하는 여유(조준 오차·연사 퍼짐). 5면 20m에서 1m를 더한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ally Line", meta=(ClampMin="0")) float ClearancePerMeter = 5.0f;
	/** 쏘는 곳 너머로 이 거리까지도 본다(빗나가거나 엄폐물을 넘는 총알). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ally Line", meta=(ClampMin="0", Units="cm")) float Overshoot = 300.0f;
};

USTRUCT(BlueprintType)
struct FPDRangedFireOrder
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Fire") EPDRangedFireMode Mode = EPDRangedFireMode::HoldFire;
	/** Ambush·Suppress의 겨눌 곳. */
	UPROPERTY(BlueprintReadOnly, Category="Fire") FVector AimPoint = FVector::ZeroVector;
	/** 움직이는 동안 쏠 수 있다(정확도는 떨어진다). */
	UPROPERTY(BlueprintReadOnly, Category="Fire") bool bAllowWhileMoving = true;

	static FPDRangedFireOrder Hold() { return FPDRangedFireOrder(); }
	static FPDRangedFireOrder Engage(const bool bWhileMoving = true)
	{
		FPDRangedFireOrder Order;
		Order.Mode = EPDRangedFireMode::Engage;
		Order.bAllowWhileMoving = bWhileMoving;
		return Order;
	}
	static FPDRangedFireOrder At(const EPDRangedFireMode Mode, const FVector& Point)
	{
		FPDRangedFireOrder Order;
		Order.Mode = Mode;
		Order.AimPoint = Point;
		return Order;
	}
};

/** 컨트롤러가 갱신하는 지금 상황. 판단 후보와 사격 능력이 읽기만 한다. */
struct FPDRangedSituation
{
	/** 해당 사건이 없었을 때의 경과 시간 값. */
	static constexpr float Never = 1.0e6f;

	double Time = 0.0;

	// 몸
	float HealthRatio = 1.0f;
	/** 최대 체력. 체력 속성이 없으면 0이다(받은 피해를 최대 체력 비율로 볼 때 쓴다). */
	float MaxHealth = 0.0f;
	bool bHasWeapon = false;
	bool bReloading = false;
	float MagazineRatio = 1.0f;
	float MoveSpeed = 0.0f;
	bool bCrouched = false;
	float AlertLevel = 0.0f;
	int32 NearbyAllies = 0;

	// 주 위협(가장 신경 써야 할 위협)
	TWeakObjectPtr<AActor> Threat;
	bool bHasThreat = false;
	EPDAIThreatState ThreatState = EPDAIThreatState::Unseen;
	EPDAIThreatInfoSource ThreatSource = EPDAIThreatInfoSource::Sight;
	/** 확정했고 지금 보인다. */
	bool bThreatSpotted = false;
	float ThreatAwareness = 0.0f;
	/** 추정 위치(보이면 실제 위치)와 오차·신뢰도. */
	FVector ThreatLocation = FVector::ZeroVector;
	float ThreatError = 0.0f;
	float ThreatConfidence = 0.0f;
	float ThreatDistance = 0.0f;
	FVector ThreatLastSeenLocation = FVector::ZeroVector;
	bool bThreatEverSeen = false;
	float SinceThreatSeen = Never;
	float SinceThreatInfo = Never;
	/** 최근 6초 안에 놓쳤다가 다시 확정한 횟수(피킹). */
	int32 ThreatReacquires = 0;
	/** 지금 보이는 위협까지 사선이 있다(머리·몸 중 맞힐 수 있는 곳이 있다). */
	bool bHasFireLine = false;
	FName FireLineBone = NAME_None;
	/** 주 위협이 나를 쏜 적이 있다(근접 탄·피격). 마지막으로 쏜 뒤의 시간. */
	bool bThreatHasAttacked = false;
	float SinceThreatAttacked = Never;
	/** 주 위협에게서 마지막으로 들은 소리의 종류와, 최근 10초 안에 들은 횟수(같은 쪽 소리가 반복되는지). */
	FName ThreatNoiseTag = NAME_None;
	int32 ThreatHeardCount = 0;
	bool bThreatNoiseIsGunshot = false;

	// 옆 위협: 주 위협이 아니면서 최근 나를 쏜(피격·근접 탄) 보이지 않는 위협. 여럿이면 가장 최근에 쏜 쪽이다.
	// 주 위협과 교전하는 동안 옆·뒤에서 쏘는 상대를 돌아볼지, 주 위협에게서 먼저 엄폐할지 정하는 데 쓴다.
	TWeakObjectPtr<AActor> SideShooter;
	bool bHasSideShooter = false;
	/** 추정 위치와 그 오차. */
	FVector SideShooterLocation = FVector::ZeroVector;
	float SideShooterError = 0.0f;
	float SideShooterDistance = 0.0f;
	/** 마지막으로 나를 쏜 뒤의 시간. */
	float SinceSideShooterAttacked = Never;
	/** 마지막으로 쏜 뒤에 그 위협을 본 적이 있다(어디 있는지 이미 확인했다). */
	bool bSideShooterSeenSinceAttack = false;
	/** 그 위협이 최근 준 피해량(기억이 4초 시간 상수로 줄인다). */
	float SideShooterRecentDamage = 0.0f;
	/** 추정 위치가 내 시야각 밖이다(몸을 돌려야 볼 수 있다). */
	bool bSideShooterOutOfView = false;

	// 다른 위협: 주 위협이 아니면서 아직 기억하는 보이지 않는 위협 중 신뢰도가 가장 높은 쪽.
	// 주 위협이 보이지 않고 조용할 때 그쪽을 확인하는 데 쓴다(쏘지 않아도 된다).
	TWeakObjectPtr<AActor> OtherThreat;
	bool bHasOtherThreat = false;
	FVector OtherThreatLocation = FVector::ZeroVector;
	float OtherThreatConfidence = 0.0f;
	/** 추정 위치가 내 시야각 밖이다(몸을 돌려야 볼 수 있다). */
	bool bOtherThreatOutOfView = false;

	// 마지막 경보(잊은 뒤에도 남는다). 순찰 중 그쪽을 돌아보는 데 쓴다.
	bool bHasAlarm = false;
	FVector LastAlarmLocation = FVector::ZeroVector;
	float SinceAlarm = Never;

	// 지금 자리
	/** 주 위협(보이면 실제 눈, 아니면 추정 위치) 쪽에서 지금 자리가 가려진다(시야·총알 모두). 웅크려서 가려지는 것도 포함한다. */
	bool bInCover = false;
	/** 웅크려야 가려진다(낮은 엄폐). */
	bool bCoverNeedsCrouch = false;

	// 위험
	float SinceShotAt = Never;
	float SinceDamaged = Never;
	float RecentDamage = 0.0f;

	bool IsUnderFire(const float Seconds = 1.5f) const { return SinceShotAt <= Seconds; }
	/** 옆 위협이 Seconds 안에 나를 맞히거나 탄이 스쳤다. */
	bool IsSideShooterFiring(const float Seconds = 1.5f) const { return bHasSideShooter && SinceSideShooterAttacked <= Seconds; }

	/** 엄폐 판정에서 추정 위치 좌우로 비켜 볼 거리 = 오차 × 이 비율(최대 MaxCoverSpread). */
	static constexpr float CoverSpreadRatio = 0.5f;
	static constexpr float MaxCoverSpread = 300.0f;
	/**
	 * 보이지 않는 위협의 위치는 오차가 있다. 추정 위치 한 점에서만 가려지는 자리(얇은 벽과 일직선인 자리 등)를
	 * 엄폐로 믿지 않도록, 좌우로 이만큼 비킨 두 점에서도 가려져야 엄폐로 본다. 보이는 위협은 0이다.
	 */
	float GetCoverSpread() const
	{
		return bThreatSpotted ? 0.0f : FMath::Min(ThreatError * CoverSpreadRatio, MaxCoverSpread);
	}
};
