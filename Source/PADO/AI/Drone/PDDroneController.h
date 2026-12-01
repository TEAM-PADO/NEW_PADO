// 포함 기능
// - 감지·표적·조준·피격 반응·StateTree 시작은 총 AI 공용 컨트롤러(APDGunAIController)를 쓴다
// - 순찰: 배치한 Spline 경로를 차례로 돌거나 시작 위치 주변 NavMesh 지점을 고른다. 발견(연속 목격)·피격 시 교전, 소음 시 수색
// - 교전: 보이는 표적 주위에서 거리 유지·선회·드론 간 간격·예측 회피 성분을 더해 직접 비행한다.
//   표적이 멀거나 가려지면 경로 이동으로 다가간다. 사격 능력을 켜고, 조준 부위·퍼짐을 GetPlayerViewPoint로 공용 사격 판정에 넘긴다
// - 시야 상실 유예 뒤 다른 보이는 표적이 없으면 마지막 목격 위치를 수색한다(공용 SearchSweep). 수색 시간이 끝나면 순찰로 돌아간다
// - 복귀 비행: 교전 중 직접 비행으로 내비메시 밖에 나가 경로를 못 찾으면, 마지막으로 내비메시 위에 있던 자리
//   (모르면 가장 가까운 내비메시)로 직접 날아 돌아온 뒤 하던 순찰·수색·접근을 다시 요청한다
// - 상태별 StateTree 태스크(Drone Patrol/Combat/Search)가 진입·갱신을 부르고, 다음 상태는 Drone Transition Signal 조건이 고른다
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/GunAI/PDGunAIController.h"
#include "PDDroneController.generated.h"

class APDDrone;
class UPDAISearchSweepComponent;

/** 컨트롤러 내부 행동. StateTree의 마지막 진입 상태를 따른다. */
UENUM(BlueprintType)
enum class EPDDroneBehavior : uint8
{
	Patrol,
	Combat,
	Search,
	Stopped
};

/** StateTree 전환 조건이 읽는 값. C++이 판단마다 세우고, 상태 태스크가 진입할 때 지운다. */
UENUM()
enum class EPDDroneTransitionSignal : uint8
{
	/** 순찰·수색: 발견(순찰은 연속 목격) 또는 유효 피격. */
	CombatRequested UMETA(DisplayName="Combat Requested"),
	/** 교전: 표적이 시야 상실 유예보다 오래 가려졌고 보이는 다른 표적도 없다. */
	TargetLost UMETA(DisplayName="Target Lost"),
	/** 순찰: 적대 소음을 들었다. */
	InvestigateRequested UMETA(DisplayName="Investigate Requested"),
	/** 수색: 단서 위치 접근을 마친 뒤 수색 시간을 채웠다. */
	SearchFinished UMETA(DisplayName="Search Finished"),
};

/** 교전 비행 방향을 정하는 값. 계산만 하는 함수에 넘긴다. */
struct FPDDroneSteeringInput
{
	FVector DroneLocation = FVector::ZeroVector;
	FVector TargetLocation = FVector::ZeroVector;
	/** 이 수평 거리 범위 안이면 다가가거나 물러나지 않고 선회만 한다. */
	float MinDistance = 0.0f;
	float MaxDistance = 0.0f;
	/** +1이면 위에서 보아 반시계, -1이면 시계 방향으로 선회한다. */
	float OrbitSign = 1.0f;
	float RadialWeight = 1.0f;
	float OrbitWeight = 0.0f;
	/** 다른 드론에게서 멀어지는 방향(크기 0~1). */
	FVector Separation = FVector::ZeroVector;
	float SeparationWeight = 0.0f;
	/** 앞을 막는 벽에서 멀어지는 방향(크기 0~1). */
	FVector Avoidance = FVector::ZeroVector;
	float AvoidanceWeight = 0.0f;
};

UCLASS()
class PADO_API APDDroneController : public APDGunAIController
{
	GENERATED_BODY()

public:
	APDDroneController();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

	EPDDroneBehavior GetBehavior() const { return Behavior; }
	/** 전환 조건 평가용. 값만 읽는다. */
	bool HasTransitionSignal(EPDDroneTransitionSignal Signal) const;

	/** 교전 비행 방향. 수평이고 크기는 1 이하다. 높이는 이동 컴포넌트가 유지한다. */
	static FVector ComputeCombatSteering(const FPDDroneSteeringInput& Input);

protected:
	friend struct FPDDroneStateTaskBase;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDDroneBehaviorTest;
	friend class FPDDroneStateTreeTest;
	friend class FPDDroneAttackTest;
	friend class FPDDroneRecoveryTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void BeginInitialBehavior() override;
	virtual void UpdateBehavior(const TArray<AActor*>& EligibleVisible, float StepSeconds) override;
	virtual void OnBehaviorStopped() override;
	virtual bool IsInCombat() const override { return Behavior == EPDDroneBehavior::Combat; }
	virtual void ClearTransitionSignals() override;

	/** 수색 단계 주변 이동. 반경·대기 등은 이 컴포넌트에서 조절한다. 드론은 공용 수색 속도를 쓰지 않는다(비행 속도). */
	UPROPERTY(VisibleAnywhere, Category="PADO|AI|Drone")
	TObjectPtr<UPDAISearchSweepComponent> SearchSweep;
	/** 표적과의 수평 거리를 이 범위로 유지한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0", Units="cm"))
	float PreferredDistanceMin = 700.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0", Units="cm"))
	float PreferredDistanceMax = 1400.0f;
	/** 보이는 표적이 이보다 멀면 직접 비행 대신 경로 이동으로 다가간다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0", Units="cm"))
	float CombatPathMoveDistance = 2200.0f;
	/** 교전 비행 입력 크기(최대 비행 속도에 곱한다). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0", ClampMax="1.0"))
	float CombatMoveInputScale = 0.8f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0"))
	float RadialWeight = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0"))
	float OrbitWeight = 0.7f;
	/** 선회 방향을 바꾸는 간격(최소~최대 사이 임의값). 옆이 막히면 바로 바꾼다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.1", Units="s"))
	float OrbitFlipMinSeconds = 2.5f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.1", Units="s"))
	float OrbitFlipMaxSeconds = 5.0f;
	/** 다른 드론과 이 거리 안이면 서로 멀어진다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0", Units="cm"))
	float SeparationRadius = 300.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0"))
	float SeparationWeight = 1.0f;
	/** 지금 속도로 이 시간 뒤의 자리까지 벽을 미리 본다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0", Units="s"))
	float AvoidancePredictionSeconds = 0.6f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.0"))
	float AvoidanceWeight = 1.5f;
	/** 경로 이동으로 다가가는 중 목적지를 다시 정하는 간격. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Combat", meta=(ClampMin="0.1", Units="s"))
	float CombatRepathSeconds = 1.0f;

	/** 단서(마지막 목격·소음) 위치에 도착한 뒤 주변을 살피는 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Search", meta=(ClampMin="0.0", Units="s"))
	float SearchSeconds = 6.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Search", meta=(ClampMin="10.0", Units="cm"))
	float SearchAcceptanceRadius = 150.0f;

	/** 순찰 경로가 없을 때 시작 위치 주변에서 목적지를 고르는 반경. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Patrol", meta=(ClampMin="0.0", Units="cm"))
	float PatrolRadius = 1500.0f;
	/** 이보다 가까운 순찰 목적지는 고르지 않는다(경로 없을 때). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Patrol", meta=(ClampMin="0.0", Units="cm"))
	float PatrolMinDistance = 400.0f;
	/** 순찰 지점 도착 후 다음 목적지까지 머무는 시간(최소~최대 사이 임의값). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Patrol", meta=(ClampMin="0.0", Units="s"))
	float PatrolWaitMinSeconds = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Patrol", meta=(ClampMin="0.0", Units="s"))
	float PatrolWaitMaxSeconds = 3.0f;
	/** 목적지를 찾지 못했거나 이동이 실패한 뒤 다시 고르기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Patrol", meta=(ClampMin="0.1", Units="s"))
	float PatrolRetrySeconds = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Patrol", meta=(ClampMin="10.0", Units="cm"))
	float PatrolAcceptanceRadius = 150.0f;

	/** 내비메시 밖에서 돌아갈 자리에 이만큼 가까우면 도착으로 본다. 그래도 밖이면 가장 가까운 내비메시를 다시 찾는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Recovery", meta=(ClampMin="10.0", Units="cm"))
	float RecoveryAcceptanceRadius = 100.0f;
	/** 돌아갈 자리를 모를 때 가장 가까운 내비메시를 찾는 범위(가로·세로·높이 각각). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Recovery", meta=(ClampMin="100.0", Units="cm"))
	float RecoverySearchExtent = 3000.0f;
	/** 복귀 비행 입력 크기(최대 비행 속도에 곱한다). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Recovery", meta=(ClampMin="0.1", ClampMax="1.0"))
	float RecoveryMoveInputScale = 1.0f;

private:
	/** 상태 태스크 진입. 상태의 시작 동작을 하고 남은 전환 신호를 지운다. */
	bool EnterStateTreeBehavior(EPDDroneBehavior State);
	/** 상태 태스크 갱신. 현재 상태의 태스크만 0.1초마다 한 번 판단한다. */
	void TickStateTreeBehavior(EPDDroneBehavior State, float DeltaSeconds);
	void UpdatePatrol(const TArray<AActor*>& EligibleVisible, float StepSeconds);
	void UpdateCombat(const TArray<AActor*>& EligibleVisible);
	void UpdateSearch(const TArray<AActor*>& EligibleVisible, float StepSeconds);

	void BeginPatrol();
	void BeginCombat(AActor* Target);
	void BeginSearch(const FVector& Clue);
	/** 다음 순찰 목적지. 경로가 있으면 다음 Spline 점, 없으면 시작 위치 주변의 도달 가능한 지점이다. */
	bool FindPatrolGoal(FVector& OutGoal);
	/** 교전 비행에 쓰는 드론 간 간격·벽 회피 방향을 판단 주기마다 다시 잰다. */
	void UpdateSteeringContext();

	/** GoalActor가 있으면 그 액터를, 없으면 Goal 위치를 향해 경로 이동을 요청한다. */
	void MoveToGoal(const FVector& Goal, float AcceptanceRadius, AActor* GoalActor = nullptr);
	void StopPathMove();

	/**
	 * 드론 아래 지면이 내비메시 위인지 판단 주기마다 확인한다. 위면 그 자리를 기억하고 복귀 비행을 끝낸다.
	 * 레벨에 내비메시가 없으면 확인할 수 없으므로 위로 본다(복귀하지 않는다).
	 */
	void UpdateNavigationState();
	/** Point를 내비메시에 투영한다. 내비메시 데이터가 없으면 bOutNavigationAvailable이 거짓이다. INVALID_NAVEXTENT면 경로 탐색과 같은 범위다. */
	bool ProjectToNavigation(const FVector& Point, const FVector& Extent, FVector& OutLocation, bool& bOutNavigationAvailable) const;
	/** 내비메시 밖에서 경로가 필요한 상태가 부른다. 경로 요청 대신 돌아갈 자리로 직접 난다. */
	void ContinueRecovery();
	bool ChooseRecoveryGoal();
	/** 내비메시로 돌아왔다. 상태가 하던 이동(순찰 목적지, 수색 단서, 교전 접근)을 다시 요청한다. */
	void EndRecovery();

	TWeakObjectPtr<APDDrone> Drone;
	EPDDroneBehavior Behavior = EPDDroneBehavior::Patrol;

	// 전환 신호(교전 요청·표적 상실은 공용)
	bool bInvestigateSignal = false;
	bool bSearchFinishedSignal = false;

	// 순찰
	TWeakObjectPtr<AActor> DiscoveryCandidate;
	float DiscoverySeconds = 0.0f;
	bool bPatrolMoving = false;
	float NextPatrolTime = 0.0f;
	int32 PatrolPointIndex = INDEX_NONE;

	// 교전
	/** 직접 비행 중이다. 매 프레임 Tick이 비행 입력을 준다. 경로 이동 중에는 거짓이다. */
	bool bSteering = false;
	float OrbitSign = 1.0f;
	float NextOrbitFlipTime = 0.0f;
	FVector SeparationVector = FVector::ZeroVector;
	FVector AvoidanceVector = FVector::ZeroVector;
	float NextCombatRepathTime = 0.0f;

	// 수색
	FVector SearchClue = FVector::ZeroVector;
	bool bSearchApproachDone = false;
	float SearchElapsed = 0.0f;

	// 경로 이동
	FAIRequestID ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	// 복귀 비행
	bool bOnNavMesh = true;
	bool bHasLastNavigable = false;
	FVector LastNavigableLocation = FVector::ZeroVector;
	bool bRecovering = false;
	bool bHasRecoveryGoal = false;
	FVector RecoveryGoal = FVector::ZeroVector;
	bool bRecoveryGoalMissingLogged = false;
	bool bMoveEnded = false;
	TWeakObjectPtr<AActor> MoveGoalActor;

#if WITH_DEV_AUTOMATION_TESTS
	/** 설정하면 NavMesh 대신 이 함수가 투영한다(NavMesh 없는 시험 월드용). */
	TFunction<bool(const FVector& Point, const FVector& Extent, FVector& OutLocation)> NavProjectionForTests;
#endif
};
