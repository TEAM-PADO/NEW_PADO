// 포함 기능
// - 설치형 경계 포탑(센트리) 컨트롤러. 감지·표적·조준·피격 반응·StateTree 시작은 총 AI 공용 컨트롤러를 쓴다
// - 경계 훑기: 포탑을 배치 정면 기준 좌우 끝까지 천천히 돌리고 끝에서 잠시 멈춘다. 시야는 포탑 방향이라 등 뒤는 보지 못한다.
//   발견(연속 목격)·피격 시 교전, 적대 소음 시 경계
// - 교전: 표적의 조준 부위로 포탑을 돌리고 사격 능력을 켠다. 총알은 포탑이 실제로 향한 방향으로 나간다.
//   시야 상실 유예 뒤 다른 보이는 표적이 없으면 경계로 넘어간다
// - 경계: 마지막 목격(또는 소음·피격) 위치 쪽을 좌우로 살피다가 경계 시간이 끝나면 경계 훑기로 돌아간다. 이 동안 보이면 바로 교전한다
// - 상태별 StateTree 태스크(Sentry Idle/Combat/Alert)가 진입·갱신을 부르고, 다음 상태는 Sentry Transition Signal 조건이 고른다
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/GunAI/PDGunAIController.h"
#include "PDSentryController.generated.h"

class APDSentry;

/** 컨트롤러 내부 행동. StateTree의 마지막 진입 상태를 따른다. */
UENUM(BlueprintType)
enum class EPDSentryBehavior : uint8
{
	Idle,
	Combat,
	Alert,
	Stopped
};

/** StateTree 전환 조건이 읽는 값. C++이 판단마다 세우고, 상태 태스크가 진입할 때 지운다. */
UENUM()
enum class EPDSentryTransitionSignal : uint8
{
	/** 경계 훑기·경계: 발견(경계 훑기는 연속 목격) 또는 유효 피격. */
	CombatRequested UMETA(DisplayName="Combat Requested"),
	/** 교전: 표적이 시야 상실 유예보다 오래 가려졌고 보이는 다른 표적도 없다. */
	TargetLost UMETA(DisplayName="Target Lost"),
	/** 경계 훑기: 적대 소음을 들었다. */
	AlertRequested UMETA(DisplayName="Alert Requested"),
	/** 경계: 경계 시간이 끝났다. */
	AlertFinished UMETA(DisplayName="Alert Finished"),
};

UCLASS()
class PADO_API APDSentryController : public APDGunAIController
{
	GENERATED_BODY()

public:
	APDSentryController();

	virtual void Tick(float DeltaSeconds) override;
	/** 포탑 방향과 표적 조준점 방향 사이 각도로 잰다(높이 포함). */
	virtual bool IsFacingCurrentTarget(float MaxErrorDegrees) const override;

	EPDSentryBehavior GetBehavior() const { return Behavior; }
	/** 전환 조건 평가용. 값만 읽는다. */
	bool HasTransitionSignal(EPDSentryTransitionSignal Signal) const;
	/** 경계 중 살피는 위치. */
	FVector GetAlertLocation() const { return AlertLocation; }

protected:
	friend struct FPDSentryStateTaskBase;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDSentryBehaviorTest;
	friend class FPDSentryStateTreeTest;
	friend class FPDSentryAttackTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void BeginInitialBehavior() override;
	virtual void UpdateBehavior(const TArray<AActor*>& EligibleVisible, float StepSeconds) override;
	virtual void OnBehaviorStopped() override;
	virtual bool IsInCombat() const override { return Behavior == EPDSentryBehavior::Combat; }
	/** 총알은 포탑이 실제로 향한 방향으로 나간다(퍼짐은 공용이 더한다). */
	virtual FRotator ComputeShotRotation(const FVector& Origin, const FRotator& EyeRotation, const AActor& Target) const override;
	virtual void ClearTransitionSignals() override;

	/** 경계 훑기 폭(배치 정면 기준 한쪽 각도). 포탑 좌우 허용 폭의 절반을 넘지 않는다. 180이고 허용 폭이 360이면 한 방향으로 계속 돈다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Scan", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float ScanHalfAngle = 60.0f;
	/** 경계 훑기 높이(수평 0도 기준, 음수면 아래). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Scan", meta=(ClampMin="-89.0", ClampMax="89.0", Units="deg"))
	float ScanPitch = -10.0f;
	/** 경계 훑기 속도. 포탑 회전 속도에 곱한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Scan", meta=(ClampMin="0.05", ClampMax="1.0"))
	float ScanSpeedScale = 0.35f;
	/** 훑기 끝에서 멈추는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Scan", meta=(ClampMin="0.0", Units="s"))
	float ScanPauseSeconds = 1.0f;

	/** 교전이 끝난 뒤(또는 소음을 들은 뒤) 그 위치를 살피는 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Alert", meta=(ClampMin="0.0", Units="s"))
	float AlertSeconds = 6.0f;
	/** 경계 중 살피는 위치 기준 좌우로 흔드는 폭(한쪽 각도)과 빠르기(초당 왕복 횟수). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Alert", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float AlertSweepYaw = 25.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Alert", meta=(ClampMin="0.0", Units="Hz"))
	float AlertSweepFrequency = 0.15f;

private:
	/** 상태 태스크 진입. 상태의 시작 동작을 하고 남은 전환 신호를 지운다. */
	bool EnterStateTreeBehavior(EPDSentryBehavior State);
	/** 상태 태스크 갱신. 현재 상태의 태스크만 0.1초마다 한 번 판단한다. */
	void TickStateTreeBehavior(EPDSentryBehavior State, float DeltaSeconds);
	void UpdateIdle(const TArray<AActor*>& EligibleVisible, float StepSeconds);
	void UpdateCombat(const TArray<AActor*>& EligibleVisible);
	void UpdateAlert(const TArray<AActor*>& EligibleVisible, float StepSeconds);
	void BeginIdle();
	void BeginCombat(AActor* Target);
	void BeginAlert(const FVector& Clue);
	/** 상태에 맞는 포탑 목표를 매 프레임 준다. */
	void UpdateTurretGoal(float DeltaSeconds);
	void UpdateScan(float DeltaSeconds);

	TWeakObjectPtr<APDSentry> Sentry;
	EPDSentryBehavior Behavior = EPDSentryBehavior::Idle;

	// 전환 신호(교전 요청·표적 상실은 공용)
	bool bAlertSignal = false;
	bool bAlertFinishedSignal = false;

	// 경계 훑기
	TWeakObjectPtr<AActor> DiscoveryCandidate;
	float DiscoverySeconds = 0.0f;
	/** +1이면 오른쪽 끝, -1이면 왼쪽 끝으로 돈다. */
	float ScanSide = 1.0f;
	float ScanPauseRemaining = 0.0f;

	// 경계
	FVector AlertLocation = FVector::ZeroVector;
	float AlertElapsed = 0.0f;
	float AlertSweepTime = 0.0f;
};
