// 포함 기능
// - 좀비 종류별 밸런스 수치(체력·이동·공격·투척·시야·청각·배회·소리 조사·수색·못 닿는 표적·복귀)를 담는 데이터 에셋
// - 좀비 BP는 이 에셋만 참조한다(일반 `DA_ZombieStats_Normal`, 방해 `DA_ZombieStats_Disruptor`)
// - 에디터에서 값을 고치면 PIE 중인 좀비에도 바로 반영된다(체력·속도·시야는 다시 적용, 나머지는 쓸 때마다 읽음)
// - 연출 값(공격 몽타주 타이밍·사망 밀림·목소리)은 해당 에셋과 함께 좀비 BP에 있다
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDZombieStatsData.generated.h"

class UPDZombieStatsData;

#if WITH_EDITOR
DECLARE_MULTICAST_DELEGATE_OneParam(FPDZombieStatsEdited, const UPDZombieStatsData&);
#endif

/** 좀비 한 종류의 수치. 기본값은 일반 좀비 값이다. */
UCLASS(BlueprintType, meta=(DisplayName="좀비 종류별 수치 (Zombie Stats Data)"))
class PADO_API UPDZombieStatsData : public UDataAsset
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	/** 에디터에서 어떤 수치 에셋의 값이 바뀌었다. PIE 중인 좀비가 받아 다시 적용한다. */
	static FPDZombieStatsEdited OnEdited;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 놓친 플레이어를 다시 볼 때까지 쓰는 거리(시야 거리보다 작으면 시야 거리). */
	float GetLoseSightRadius() const { return FMath::Max(LoseSightRadius, SightRadius); }

	// ── 체력 ──

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="체력", meta=(DisplayName="최대 체력", ClampMin="1.0"))
	float MaxHealth = 200.0f;

	// ── 이동 ──

	/** 대기·배회·복귀 중 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="보행 속도", ClampMin="1.0", Units="cm/s"))
	float WalkSpeed = 70.0f;
	/** 마지막 목격 위치·소리 위치에 도착해 주변을 둘러볼 때 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="수색 속도", ClampMin="1.0", Units="cm/s"))
	float SearchSpeed = 150.0f;
	/** 소리를 듣고 그 위치로 갈 때 속도. 큰 소리(폭발)나 소음으로 생긴 좀비는 추적 속도로 간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="소리 조사 속도", ClampMin="1.0", Units="cm/s"))
	float InvestigateSpeed = 280.0f;
	/** 보이는 플레이어를 쫓거나 공격할 때 속도. 플레이어 달리기 350·질주 500과 비교해 정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="추적 속도", ClampMin="1.0", Units="cm/s"))
	float ChaseSpeed = 400.0f;
	/** 배회 출발 전 제자리에서 돌아서는 속도. 제자리 회전 동작이 없어 너무 빠르면 미끄러져 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="제자리 회전 속도(도/초)", ClampMin="1.0"))
	float TurnInPlaceDegreesPerSecond = 200.0f;
	/** 걷기 전에 먼저 돌아설 최소 각도. 이보다 작으면 걸으면서 돈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="제자리 회전 시작 각도", ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float TurnInPlaceMinAngle = 30.0f;
	/** 제자리에서 돌다가 갈 방향과 이 각도 안으로 들어오면 다 돈 것으로 본다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="제자리 회전 완료 각도", ClampMin="0.1", ClampMax="45.0", Units="deg"))
	float TurnInPlaceFacingTolerance = 3.0f;
	/** 걷거나 뛰는 중 가는 방향으로 몸이 도는 속도(쫓아가다 방향을 바꿀 때 등). 느리면 크게 돌 때 옆으로 미끄러지며 돈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="이동", meta=(DisplayName="이동 중 회전 속도(도/초)", ClampMin="1.0"))
	float MoveTurnRateDegrees = 540.0f;

	// ── 공격 ──

	/** 서 있을 때 캡슐 표면끼리 이 수평 거리 안이면 공격을 시작한다. 다가오는 중이면 준비 동안 걸어갈 거리만큼 늘어난다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="공격 시작 거리", ClampMin="0.0", Units="cm"))
	float AttackStartRange = 80.0f;
	/** 타격 순간 판정 거리(캡슐 표면 기준). 시작 거리보다 약간 길게 두어 제자리 회피만으로는 못 피하게 한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="타격 거리", ClampMin="0.0", Units="cm"))
	float AttackReach = 120.0f;
	/** 타격 순간 바라보는 방향 기준 전체 각도. 옆으로 빠져 피할 수 있는 폭이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="타격 각도", ClampMin="1.0", ClampMax="360.0", Units="deg"))
	float AttackAngleDegrees = 90.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="피해", ClampMin="0.0"))
	float AttackDamage = 15.0f;
	/** 플레이어 조끼 등급에서 이 값을 뺀 단계마다 피해가 절반(2면 조끼 3등급만 절반). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="관통력", ClampMin="0.0"))
	float AttackPenetration = 2.0f;
	/** 준비 동작 시작부터 타격까지. 짧을수록 피하기 어렵다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="준비 시간", ClampMin="0.05", Units="s"))
	float WindupSeconds = 0.8f;
	/** 타격 뒤 다음 행동까지(멈춰 있는 시간). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="후딜 시간", ClampMin="0.0", Units="s"))
	float RecoverySeconds = 1.0f;
	/** 대상과 높이 차이가 이보다 크면 공격하지 않고 맞지도 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="공격 가능 높이 차", ClampMin="0.0", Units="cm"))
	float MaxAttackHeightDifference = 120.0f;
	/** 준비 동작 동안 따라가는 속도 배율(지금 이동 속도 기준). 1이면 추적 속도 그대로 따라붙는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="준비 중 이동 배율", ClampMin="0.0", ClampMax="1.0"))
	float AttackMoveSpeedScale = 1.0f;
	/** 공격 동안 감속(cm/s²). 후딜에 관성처럼 밀리며 멈출 때 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="공격 중 감속", ClampMin="1.0"))
	float AttackBrakingDeceleration = 800.0f;
	/** 준비 동작 동안 플레이어 쪽으로 도는 속도. 느릴수록 가까이에서 옆으로 빠지기 쉽다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="준비 중 회전 속도(도/초)", ClampMin="1.0"))
	float AttackTurnRateDegrees = 180.0f;
	/** 반복 공격 동작을 한 번 휘두른 뒤 평소 자세로 섞어 돌아가는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="공격", meta=(DisplayName="공격 동작 끝 섞기 시간", ClampMin="0.0", Units="s"))
	float AttackEndBlendSeconds = 0.3f;

	// ── 투척 ──

	/** 켜면 돌을 던진다(투척 좀비). 보이는 플레이어가 최대 거리 안에 있고, 못 닿는 높이에 있거나 최소 거리보다 멀 때 멈춰서 던진다. 가까우면 근접 공격. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="돌 던지기"))
	bool bCanThrow = false;
	/** 같은 높이의 플레이어는 이보다 가까우면 던지지 않고 쫓아가 근접 공격한다(캡슐 표면 수평 거리). 못 닿는 높이의 플레이어에게는 적용하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="최소 거리", ClampMin="0.0", Units="cm", EditCondition="bCanThrow"))
	float ThrowMinRange = 600.0f;
	/** 이보다 멀면 던지지 않는다. 시야 거리보다 길면 시야 거리까지만 쓰인다(보여야 던짐). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="최대 거리", ClampMin="0.0", Units="cm", EditCondition="bCanThrow"))
	float ThrowMaxRange = 2000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="피해", ClampMin="0.0", EditCondition="bCanThrow"))
	float ThrowDamage = 12.0f;
	/** 플레이어 조끼 등급에서 이 값을 뺀 단계마다 피해가 절반. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="관통력", ClampMin="0.0", EditCondition="bCanThrow"))
	float ThrowPenetration = 2.0f;
	/** 던지기 준비 시작부터 돌이 손을 떠날 때까지. 그동안 서서 표적 쪽으로 돈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="준비 시간", ClampMin="0.05", Units="s", EditCondition="bCanThrow"))
	float ThrowWindupSeconds = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="후딜 시간", ClampMin="0.0", Units="s", EditCondition="bCanThrow"))
	float ThrowRecoverySeconds = 1.0f;
	/** 돌이 손을 떠난 뒤 다음 던지기를 시작할 수 있을 때까지. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="재사용 대기", ClampMin="0.0", Units="s", EditCondition="bCanThrow"))
	float ThrowCooldownSeconds = 4.0f;
	/** 돌의 처음 속도. 던지는 순간의 플레이어 위치를 겨눈다(예측 없음) — 느릴수록 움직여서 피하기 쉽다. 너무 느리면 최대 거리까지 닿지 않아 던지지 못한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="돌 속도", ClampMin="1.0", Units="cm/s", EditCondition="bCanThrow"))
	float ThrowSpeed = 1800.0f;
	/** 켜면 걷던 중에는 멈추지 않고 걸으며 던지고, 던진 뒤 제자리에서 돌지 않고 이어 걷는다. 서 있을 때는 서서 던진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="걸으며 던지기", EditCondition="bCanThrow"))
	bool bThrowWhileMoving = true;
	/** 걸으며 던지는 동안의 이동 속도 배율(지금 이동 속도 기준). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="걸으며 던질 때 속도 배율", ClampMin="0.0", ClampMax="1.0", EditCondition="bCanThrow && bThrowWhileMoving"))
	float ThrowMoveSpeedScale = 0.7f;
	/** 이보다 느리게 움직이고 있으면 걸으며 던지지 않고 서서 던진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="걸으며 던지기 최소 속도", ClampMin="0.0", Units="cm/s", EditCondition="bCanThrow && bThrowWhileMoving"))
	float ThrowWhileMovingMinSpeed = 40.0f;
	/** 걸으며 던질 때 몸이 가는 방향에서 표적 쪽으로 돌 수 있는 최대 각도. 남은 각도는 가슴을 돌려 던진다. 클수록 표적을 바로 보지만 옆걸음처럼 발이 미끄러진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="걸으며 던질 때 몸 돌림 최대", ClampMin="0.0", ClampMax="180.0", Units="deg", EditCondition="bCanThrow && bThrowWhileMoving"))
	float ThrowMaxStrafeDegrees = 35.0f;
	/** 던지기 준비 초반에 회전 동작으로 돌아서는 시간의 하한(동작을 너무 빨리 돌리지 않게). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="던지기 전 회전 최소 시간", ClampMin="0.0", Units="s", EditCondition="bCanThrow"))
	float ThrowTurnMinSeconds = 0.3f;
	/** 못 닿는 높은 표적 둘레를 돌 때 한 번에 걸어가는 원호 길이. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="표적 둘레 돌기 한 걸음", ClampMin="10.0", Units="cm", EditCondition="bCanThrow"))
	float ThrowOrbitStep = 200.0f;
	/** 표적 둘레를 도는 최소 반경(표적 바로 밑에서 제자리 맴돌지 않게). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="표적 둘레 돌기 최소 반경", ClampMin="0.0", Units="cm", EditCondition="bCanThrow"))
	float ThrowOrbitMinRadius = 300.0f;
	/** 둘레를 돌다 방향을 바꿀 때 제자리에서 돌아서다가 갈 방향과 이 각도 안으로 들어오면 걷기 시작한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="표적 둘레 돌기 출발 각도", ClampMin="0.0", ClampMax="90.0", Units="deg", EditCondition="bCanThrow"))
	float ThrowOrbitStartAngle = 10.0f;
	/** 던질 거리 안이지만 지금 자리에서 조준선이 막히고(지붕 난간 뒤 등) 옆으로 옮길 던질 자리도 못 찾은 채 이 시간이 지나면 던지기를 잠시 접고 평소처럼 쫓는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="던질 자리 없을 때 포기 시간", ClampMin="0.1", Units="s", EditCondition="bCanThrow"))
	float ThrowPositionGiveUpSeconds = 1.5f;
	/** 던지기를 접은 뒤 던질 자리를 찾지 않고 평소처럼 쫓는(다가가기·길 찾기·위협) 시간. 끝나면 다시 던질 자리를 찾는다. 그동안에도 던질 수 있게 되면 바로 던진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="투척", meta=(DisplayName="던지기 포기 뒤 쫓는 시간", ClampMin="0.0", Units="s", EditCondition="bCanThrow"))
	float ThrowPositionRetrySeconds = 4.0f;

	// ── 시야 ──

	/** 플레이어를 새로 발견하는 거리. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="시야", meta=(DisplayName="시야 거리", ClampMin="0.0", Units="cm"))
	float SightRadius = 1500.0f;
	/** 이미 본 플레이어를 놓치는 거리. 시야 거리보다 작으면 시야 거리를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="시야", meta=(DisplayName="놓치는 거리", ClampMin="0.0", Units="cm"))
	float LoseSightRadius = 1800.0f;
	/**
	 * 플레이어에게 맞으면 이 시간 동안 그 플레이어를 시야 거리·가림과 관계없이 보고 있는 것처럼 쫓는다(맞을 때마다 다시 잰다).
	 * 시야 밖 먼 거리에서 맞아도 쏜 자리로 수색하러 가는 대신 쏜 사람에게 곧장 온다. 0이면 끔(맞은 자리만 수색).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="시야", meta=(DisplayName="맞으면 쏜 사람을 아는 시간", ClampMin="0.0", Units="s"))
	float HitAwarenessSeconds = 6.0f;
	/** 정면 기준 좌우 각각 이 각도 안이 시야(70이면 전체 140°). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="시야", meta=(DisplayName="시야 반각", ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float PeripheralVisionAngleDegrees = 70.0f;
	/** 이미 쫓던 플레이어가 이 거리(캡슐 표면) 안에 가려지지 않고 있으면 등 뒤여도 놓치지 않는다. 새 발견에는 안 쓴다. 0이면 끔. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="시야", meta=(DisplayName="근접 감각 거리", ClampMin="0.0", Units="cm"))
	float CloseAwarenessRange = 350.0f;

	// ── 청각 ──

	/** 플레이어 총성을 듣는 거리(벽 무시). 0이면 못 듣는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="총성 거리", ClampMin="0.0", Units="cm"))
	float GunshotHearingRange = 3500.0f;
	/** 플레이어가 일으킨 폭발을 듣는 거리(벽 무시). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="폭발 거리", ClampMin="0.0", Units="cm"))
	float ExplosionHearingRange = 5000.0f;
	/** 플레이어가 쏜 탄이 이 거리 안을 지나가거나 근처에 맞으면 쏜 쪽을 경계해 수색한다. 0이면 끔. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="근처 탄 거리", ClampMin="0.0", Units="cm"))
	float NearMissRange = 300.0f;
	/** 총성·폭발·발소리 외 소리(문 등)를 듣는 최대 거리. 실제 거리는 소리 쪽 거리와 짧은 쪽. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="기타 소리 거리", ClampMin="0.0", Units="cm"))
	float HearingRange = 3000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="발소리 거리 - 질주", ClampMin="0.0", Units="cm"))
	float SprintFootstepHearingRange = 1000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="발소리 거리 - 달리기", ClampMin="0.0", Units="cm"))
	float RunFootstepHearingRange = 500.0f;
	/** 천천히 걷기(걷기·조준 이동). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="발소리 거리 - 천천히 걷기", ClampMin="0.0", Units="cm"))
	float WalkFootstepHearingRange = 200.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="발소리 거리 - 앉기", ClampMin="0.0", Units="cm"))
	float CrouchFootstepHearingRange = 0.0f;
	/** 발소리를 한 번 들으면 이 시간 동안 새 위치를 받지 않는다. 길수록 시야를 끊고 도망치기 쉽다. 0이면 0.5초마다 갱신. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="발소리 다시 듣기 대기", ClampMin="0.0", Units="s"))
	float FootstepRehearSeconds = 3.0f;
	/** 벽·바닥이 막으면 발소리 거리에 곱한다. 1이면 벽 무시, 0이면 벽 너머는 못 듣는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="청각", meta=(DisplayName="벽 너머 발소리 배율", ClampMin="0.0", ClampMax="1.0"))
	float FootstepOccludedRangeScale = 0.5f;

	// ── 배회 ──

	/** 대기 중 원래 자리에서 무작위로 걸어갈 반경. 복귀 거리보다 작게 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="배회", meta=(DisplayName="배회 반경", ClampMin="0.0", Units="cm"))
	float WanderRadius = 300.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="배회", meta=(DisplayName="배회 대기 최소", ClampMin="0.0", Units="s"))
	float MinWanderWaitSeconds = 3.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="배회", meta=(DisplayName="배회 대기 최대", ClampMin="0.0", Units="s"))
	float MaxWanderWaitSeconds = 6.0f;

	// ── 소리 조사 ──

	/** 소리 위치에 도착한 뒤 주변을 둘러보는 시간(총성 기준). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소리 조사", meta=(DisplayName="둘러보는 시간", ClampMin="0.0", Units="s"))
	float InvestigateLookSeconds = 4.0f;
	/** 도착 후 돌아볼 무작위 지점 반경(총성 기준). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소리 조사", meta=(DisplayName="둘러보는 반경", ClampMin="0.0", Units="cm"))
	float InvestigateSweepRadius = 400.0f;
	/** 폭발처럼 큰 소리일 때 둘러보는 시간·반경 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="소리 조사", meta=(DisplayName="큰 소리 배율", ClampMin="1.0"))
	float LoudNoiseScale = 1.5f;

	// ── 수색 ──

	/** 놓친 플레이어의 마지막 위치(또는 맞은 방향)에 도착한 뒤 수색하는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="수색", meta=(DisplayName="수색 시간", ClampMin="0.0", Units="s"))
	float SearchSeconds = 4.0f;
	/** 수색할 무작위 지점 반경. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="수색", meta=(DisplayName="수색 반경", ClampMin="0.0", Units="cm"))
	float SearchRadius = 600.0f;

	// ── 못 닿는 표적 ──

	/** 길이 없어 닿지 못하는 플레이어(지붕 위 등) 아래에 서 있지 않고, 그 플레이어에게서 안 보이는 가까운 자리로 가서 숨어 기다린다. 길이 생기면 바로 쫓는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="숨어 기다리기"))
	bool bHideWhenUnreachable = true;
	/** 숨을 자리를 찾는 반경(좀비 기준). 이 안에 안 보이는 자리가 없으면 아래 '위협 시간'대로 서서 올려다본다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="숨을 자리 찾는 반경", ClampMin="0.0", Units="cm", EditCondition="bHideWhenUnreachable"))
	float HideSearchRadius = 1500.0f;
	/** 숨어 기다리는 시간. 끝나면 흥미를 잃는다(무시 시간 시작). 방해 좀비는 시간 제한 없이 기다린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="숨어 기다리는 시간", ClampMin="0.0", Units="s", EditCondition="bHideWhenUnreachable"))
	float HideWaitSeconds = 20.0f;
	/** 숨을 자리가 없을 때(또는 숨기를 껐을 때) 가장 가까운 곳에서 올려다보며 위협하는 시간. 끝나면 흥미를 잃는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="위협 시간", ClampMin="0.0", Units="s"))
	float UnreachableTauntSeconds = 5.0f;
	/** 흥미를 잃은 뒤 다시 쫓지 않는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="무시 시간", ClampMin="0.0", Units="s"))
	float UnreachableIgnoreSeconds = 30.0f;
	/** 무시 중이라도 그 플레이어가 이 거리 넘게 움직이면 다시 쫓는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="무시 해제 이동 거리", ClampMin="0.0", Units="cm"))
	float UnreachableResumeDistance = 200.0f;
	/** 숨어 기다리다 길이 생겨 뛰쳐나갈 때, 표적이 다시 보이기 전까지 표적을 놓지 않는 최대 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="뛰쳐나간 뒤 표적 유지 시간", ClampMin="0.0", Units="s"))
	float PounceHoldSeconds = 6.0f;
	/** 숨을 자리를 다시 고르는 최소 간격(계속 옮겨 다니지 않게). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="숨을 자리 다시 고르는 간격", ClampMin="0.1", Units="s"))
	float HideRepickSeconds = 2.0f;
	/** 숨어 기다리는 동안 표적까지 길이 생겼는지 다시 보는 간격. 짧을수록 빨리 뛰쳐나온다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="길 생겼는지 확인 간격", ClampMin="0.1", Units="s"))
	float HidePathCheckSeconds = 1.0f;
	/** 숨은 자리가 아직 표적 눈에 안 보이는지 다시 보는 간격. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="숨은 자리 가림 확인 간격", ClampMin="0.1", Units="s"))
	float HideCoverCheckSeconds = 0.5f;
	/**
	 * 못 닿는 플레이어를 숨어 기다리거나(포위) 던질 자리에서 노리는 동안, 다른 플레이어가 이 시간 안에 때리면(근처를 지난 탄 포함) 그 플레이어로 표적을 바꾼다.
	 * 다른 플레이어가 근접 감각 거리 안에서 공격할 수 있게 다가와도 바꾼다. 0이면 맞아도 바꾸지 않는다(다가오면 바꿈).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="못 닿는 표적", meta=(DisplayName="다른 플레이어에게 맞으면 바꾸는 시간", ClampMin="0.0", Units="s"))
	float RetargetOnHitSeconds = 3.0f;

	// ── 사망 ──

	/** 죽은 뒤 몸이 사라지기까지 시간. 좀비 시체는 열 수 없다(아이템 없음). 0이면 사라지지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="사망", meta=(DisplayName="시체 사라지는 시간", ClampMin="0.0", Units="s"))
	float CorpseLifeSeconds = 10.0f;

	// ── 복귀 ──

	/** 원래 자리에 도착한 것으로 보는 거리. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="복귀", meta=(DisplayName="도착 거리", ClampMin="10.0", Units="cm"))
	float HomeAcceptanceRadius = 150.0f;
	/** 대기 중 원래 자리에서 이보다 멀어지면 돌아간다. 배회 반경보다 크게 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="복귀", meta=(DisplayName="복귀 거리", ClampMin="10.0", Units="cm"))
	float LeashRadius = 450.0f;
	/** 원래 자리로 가는 길이 연달아 막혔을 때 다시 시도하기까지 기다리는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="복귀", meta=(DisplayName="복귀 실패 뒤 다시 시도", ClampMin="0.0", Units="s"))
	float ReturnRetrySeconds = 5.0f;
};
