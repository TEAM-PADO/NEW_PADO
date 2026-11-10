// 포함 기능
// - 공용 감지 컴포넌트로 시야 표적 수집(머리만 노출된 플레이어 포함)
// - 공원 안 30m 이내 0.5초 연속 목격 또는 플레이어의 유효 선제 피해로 전투 시작
// - 가장 가까운 유효 플레이어를 10초 유지, 표적 무효화 시 즉시 재선정, 유지 종료 후 재선정
// - 교전 중 시야는 발견 거리와 분리. 사격 거리까지 추격(공원 밖 포함), 시야 상실 시 마지막 목격 위치 이동·수색
// - 이동 실패·중단 시 수색은 그 자리에서 진행, 추격·귀환은 대기 후 재요청
// - 수색 실패 시 공원 귀환, 귀환 중 재발견·유효 피격 시 재교전, 귀환 완료 시 대기
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDHunterAIController.generated.h"

class APDHunter;
class APDBossCharacterBase;
class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UPDAITargetSensingComponent;
class UStateTreeAIComponent;
struct FPDDamageEvent;
struct FPDHunterBehaviorTask;

/** 컨트롤러 내부 행동. 보스 공통 교전 단계는 대기=Dormant, 추격·수색=Engaged, 귀환=Returning이다. */
UENUM(BlueprintType)
enum class EPDHunterBehavior : uint8
{
	Idle,
	Chase,
	Search,
	Return,
	Stopped
};

UCLASS()
class PADO_API APDHunterAIController : public AAIController
{
	GENERATED_BODY()

public:
	APDHunterAIController();

	EPDHunterBehavior GetBehavior() const { return Behavior; }
	AActor* GetCurrentTarget() const { return CurrentTarget.Get(); }
	bool IsTargetVisible() const { return bTargetVisible; }
	/** 현재 표적 유지시간이 남았다. 끝나면 다음 갱신에서 가장 가까운 유효 플레이어를 다시 고른다. */
	bool IsTargetLocked() const { return BehaviorTime < TargetLockEndTime; }

	/**
	 * 덫 반응 등 우선 표적 전환. 유효한 플레이어면 즉시 표적으로 삼고 유지시간을 처음부터 센다.
	 * 대기·귀환 중이면 교전을 시작한다.
	 */
	bool SetPriorityTarget(AActor* NewTarget);

	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;
	virtual void GetPlayerViewPoint(FVector& Location, FRotator& Rotation) const override;

protected:
	friend struct FPDHunterBehaviorTask;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDHunterBehaviorTest;
	friend class FPDHunterSightBoundaryTest;
	friend class FPDHunterMoveRecoveryTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UPDAITargetSensingComponent> TargetSensing;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;

	/** 전투 전·귀환 중 발견 거리. 교전 중 시야 한계와 별개다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="cm"))
	float DetectionRange = 3000.0f;
	/**
	 * 교전 중 시야 한계. 이 거리 안에서 가려지지 않은 표적은 공원 밖으로 달아나도 계속 보고 추격한다.
	 * 실제로 가려지거나 이 거리를 넘으면 마지막 목격 위치를 수색한다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="cm"))
	float CombatSightRange = 10000.0f;
	/** 발견에 필요한 연속 목격 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="s"))
	float DetectionSeconds = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="s"))
	float TargetLockSeconds = 10.0f;
	/** 보이는 표적과 이 거리 안이면 멈춰서 조준 위치를 유지한다. 스나이퍼 사거리 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Chase", meta=(ClampMin="0.0", Units="cm"))
	float AttackRange = 3000.0f;
	/** 마지막 목격 위치에 도착한 뒤 주변을 살피는 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Chase", meta=(ClampMin="0.0", Units="s"))
	float SearchSeconds = 4.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Chase", meta=(ClampMin="10.0", Units="cm"))
	float SearchAcceptanceRadius = 150.0f;
	/** 표적 추격 이동이 실패·중단된 뒤 다시 요청하기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Chase", meta=(ClampMin="0.1", Units="s"))
	float ChaseRetrySeconds = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Return", meta=(ClampMin="10.0", Units="cm"))
	float HomeAcceptanceRadius = 100.0f;
	/** 귀환 경로 이동이 실패한 뒤 다시 요청하기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Return", meta=(ClampMin="0.1", Units="s"))
	float ReturnRetrySeconds = 2.0f;

private:
	/** 감지 컴포넌트로 현재 보이는 적대 대상을 모아 한 번 판단한다. */
	void RefreshBehavior(float DeltaSeconds);
	/** 보이는 대상과 경과 시간으로 한 단계 진행한다. 지각 시스템과 분리해 시험할 수 있다. */
	void UpdateBehavior(const TArray<AActor*>& VisibleActors, float DeltaSeconds);
	void UpdateCombat(const TArray<AActor*>& EligibleVisible, float DeltaSeconds);
	void UpdateReturn();

	/** 수평 반경 안이고 높이 차가 보스 캡슐 반 높이 이내다. 위아래로 겹친 다른 층은 도착으로 보지 않는다. */
	bool IsSameFloorNear(const FVector& Location, const FVector& Goal, float Radius) const;
	/** 조작 가능한(기절·사망·탈출·접속 종료가 아닌) 플레이어 몸이다. */
	bool IsEligibleTarget(const AActor* Candidate) const;
	/** 발견 조건을 만족한 연속 목격 시간을 갱신하고, 0.5초를 채운 가장 가까운 플레이어를 돌려준다. */
	AActor* UpdateDiscovery(const TArray<AActor*>& EligibleVisible, float DeltaSeconds, bool bRequirePark);
	bool Engage(AActor* Target);
	void LockTarget(AActor* Target);
	void ApproachTarget(AActor& Target);
	void UpdateRecoveryReposition();
	void BeginSearch();
	void BeginReturn();
	void FinishReturn();
	/** GoalActor가 있으면 그 액터를, 없으면 Goal 위치를 향해 이동을 요청한다. */
	void MoveToGoal(const FVector& Goal, float AcceptanceRadius, AActor* GoalActor = nullptr, bool bAllowPartialPath = true);
	void ClearTarget();

	void HandleDamaged(const FPDDamageEvent& Event);
	UFUNCTION()
	void HandleBossDied(APDBossCharacterBase* DeadBoss);
	void StopBehavior();

	TWeakObjectPtr<APDHunter> Hunter;
	TWeakObjectPtr<AActor> CurrentTarget;
	EPDHunterBehavior Behavior = EPDHunterBehavior::Idle;
	bool bTargetVisible = false;
	/** 판단에 쓰는 누적 시간. 갱신 주기마다 같은 간격으로 늘어난다. */
	float BehaviorTime = 0.0f;
	float TargetLockEndTime = 0.0f;
	float SearchElapsed = 0.0f;
	float NextReturnMoveTime = 0.0f;
	float NextChaseMoveTime = 0.0f;
	/**
	 * 현재 이동 요청이 도착·실패·중단으로 끝났다. 수색은 그 자리에서 살피기로 넘어가고,
	 * 추격은 bMoveReachedGoal이 거짓이면, 귀환은 시작 위치에서 멀면 재요청 대기 시간을 둔다.
	 */
	bool bMoveEnded = false;
	/** 목적지에 도착했다. 완료 시점의 UPathFollowingComponent::DidMoveReachGoal(부분 경로 끝 제외)을 따른다. */
	bool bMoveReachedGoal = false;
	FAIRequestID ActiveMoveRequestID;
	FAIRequestID RecoveryMoveRequestID = FAIRequestID::InvalidRequest;
	bool bRecoveryRepositionAttempted = false;
	TWeakObjectPtr<AActor> MoveGoalActor;
	/** 플레이어별 연속 목격 시간. 보이지 않거나 조작할 수 없게 되면 지운다. */
	TMap<TWeakObjectPtr<AActor>, float> SightSeconds;
	FDelegateHandle DamagedHandle;
};
