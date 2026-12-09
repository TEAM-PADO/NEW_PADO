// 포함 기능
// - 공용 감지 컴포넌트로 시야 표적 수집(머리만 노출된 플레이어 포함)
// - 공원 안 30m 이내 0.5초 연속 목격 또는 플레이어의 유효 선제 피해로 전투 시작
// - 교전 표적: 0.5초마다 보이는 유효 플레이어를 점수(거리·최근 공격·근접 위협·현재 표적 유지)로 재평가.
//   실제로 바뀐 뒤 2초는 유지하고, 점수 차이가 임계값 이상일 때만 바꾼다. 무효화 시 즉시, 현재 표적이 가려지면 유예 뒤 재선정.
//   우선순위: 무효화 정리 → 진행 중 고정 사격 → 덫 반응 요청 → 점수 선정
// - 교전 중 시야는 발견 거리와 분리. 사격 거리까지 추격(공원 밖 포함), 시야 상실 시 마지막 목격 위치 이동·수색
// - 이동 실패·중단 시 수색은 그 자리에서 진행, 추격·귀환은 대기 후 재요청
// - 수색 실패 시 공원 귀환, 귀환 중 재발견·유효 피격 시 재교전, 귀환 완료 시 대기
// - 대기 중 공원 안 순찰: 공원 밖을 지나지 않는 NavMesh 지점으로 걷고, 도착 후 잠시 멈췄다가 다음 지점을 고른다
// - 상태별 StateTree 태스크(Hunter Idle/Combat/Search/Return)가 진입 동작과 갱신을 맡는다.
//   C++은 전환 신호만 내고, 다음 상태는 StateTree 전환(Hunter Transition Signal 조건)이 고른다.
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDHunterAIController.generated.h"

class APDHunter;
class APDBossCharacterBase;
class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UPDAIThreatMemoryComponent;
class UPDAISearchSweepComponent;
class UStateTreeAIComponent;
class UNavigationPath;
struct FPDDamageEvent;
struct FPDHunterStateTaskBase;

/**
 * 컨트롤러 내부 행동. 보스 공통 교전 단계는 대기=Dormant, 교전·수색=Engaged, 귀환=Returning이다.
 * StateTree의 Combat 상태는 Chase로 관찰한다(사거리 밖 추격과 사거리 안 교전을 함께 맡는다).
 */
UENUM(BlueprintType)
enum class EPDHunterBehavior : uint8
{
	Idle,
	Chase UMETA(DisplayName="Combat"),
	Search,
	Return,
	Stopped
};

/**
 * StateTree 전환 조건이 읽는 값. C++이 감지·교전 규칙으로 갱신하고, 상태별 태스크가 진입할 때 지운다.
 * 조건 평가는 값만 읽는다. 표적 선정·이동·시간 누적은 상태 태스크의 갱신과 피격 처리에서 한다.
 */
UENUM()
enum class EPDHunterTransitionSignal : uint8
{
	/**
	 * 대기·귀환: 발견(대기는 공원 안) 또는 유효 피격. 수색: 표적 재발견, 표적이 없을 때 유효 피격, 우선 표적.
	 * 수색에서는 요청만 남고 표적 적용·추격·공격은 Hunter Combat 진입 뒤에 한다.
	 */
	CombatRequested UMETA(DisplayName="Combat Requested"),
	/**
	 * 교전: 표적 무효화 후 대체 표적 없음, 또는 추적 조준이 아닐 때 시야 상실이고 보이는 다른 플레이어도 없음.
	 * 고정 사격 중 엄폐는 해당하지 않는다. 다른 플레이어가 보이면 시야 상실 유예 뒤 그중에서 다시 고른다.
	 */
	TargetLost UMETA(DisplayName="Target Lost"),
	/** 수색: 마지막 목격 위치에 도착(또는 이동 종료)한 뒤 수색 시간을 채움. */
	SearchFinished UMETA(DisplayName="Search Finished"),
	/** 귀환: 같은 층의 실제 시작 위치에 도착. 재발견과 같은 판단에서 정하고, 재발견이 있으면 세우지 않는다. */
	ArrivedHome UMETA(DisplayName="Arrived Home")
};

UCLASS()
class PADO_API APDHunterAIController : public AAIController
{
	GENERATED_BODY()

public:
	APDHunterAIController();

	/** 현재 행동 관찰용. 마지막으로 진입한 StateTree 상태다. */
	EPDHunterBehavior GetBehavior() const { return Behavior; }
	AActor* GetCurrentTarget() const { return CurrentTarget.Get(); }
	bool IsTargetVisible() const { return bTargetVisible; }
	/** 일반 표적 전환 뒤 최소 유지시간이 남았다. 이 동안 점수 차이로는 바꾸지 않는다(무효화·덫·시야 상실 유예 뒤는 예외). */
	bool IsTargetLocked() const { return BehaviorTime < TargetHoldEndTime; }

	/**
	 * 덫 반응 우선 표적 전환. 유효한 플레이어면 일반 점수·최소 유지시간보다 우선한다. 일반 유지시간은 새로 세지 않는다
	 * (덫 처리가 끝나면 다음 재평가가 현재 상황으로 다시 고른다).
	 * 교전 중이면 바로 바꾼다. 단, 진행 중인 고정 사격은 끊지 않는다. 덫 요청은 공격 컴포넌트 대기열에 남고 고정 사격이 끝난 뒤 적용된다.
	 * 대기·수색·귀환 중이면 교전 요청만 남기고, 다음 StateTree 갱신에서 교전 상태로 들어간다
	 * (그때까지 GetCurrentTarget은 바뀌지 않는다). 반환값은 요청이 받아들여졌는지다.
	 */
	bool SetPriorityTarget(AActor* NewTarget);

	/** 전환 조건 평가용. 값만 읽는다. */
	bool HasTransitionSignal(EPDHunterTransitionSignal Signal) const;

#if WITH_DEV_AUTOMATION_TESTS
	/**
	 * 시험 전용. 빙의할 때 ST_Hunter를 시작하지 않는다. ST_Hunter의 문맥은 BP_PDHunter이므로 C++ 사냥꾼으로는 시작할 수 없다.
	 * 판단 시험은 에셋 없이 진입·갱신 API를 직접 부른다. Possess 전에 설정한다.
	 */
	void SetSkipStateTreeStartForTests(const bool bSkip) { bSkipStateTreeStartForTests = bSkip; }
#endif

	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;
	virtual void GetPlayerViewPoint(FVector& Location, FRotator& Rotation) const override;

protected:
	friend struct FPDHunterStateTaskBase;
#if WITH_DEV_AUTOMATION_TESTS
	friend struct FPDHunterTestDriver;
	friend class FPDHunterBehaviorTest;
	friend class FPDHunterSightBoundaryTest;
	friend class FPDHunterMoveRecoveryTest;
	friend class FPDHunterStateTreeTransitionTest;
	friend class FPDHunterTargetPriorityTest;
	friend class FPDHunterSearchSweepTest;
	friend class FPDHunterChargeTest;
	friend class FPDHunterShotgunStrafeTest;
	friend class FPDHunterHitAwarenessTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UPDAIThreatMemoryComponent> ThreatMemory;
	/** 수색 단계 주변 이동. 반경·속도 등 수색 이동 설정은 이 컴포넌트에서 조절한다. */
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter")
	TObjectPtr<UPDAISearchSweepComponent> SearchSweep;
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
	/**
	 * 교전 표적 점수. 각 항목은 0~가중치 범위의 점수(무단위)이고 총점은 그 합이다(기본 최대 110).
	 * - 거리: 사냥꾼과의 거리가 0이면 가중치 전부, AttackRange(스나이퍼 사거리) 이상이면 0. 선형.
	 * - 최근 공격: 마지막 실제 피해 직후 가중치 전부, RecentAttackSeconds에 걸쳐 0까지 선형 감소. 피해량·횟수는 세지 않는다.
	 * - 근접 위협: CloseThreatRange 안에서 거리 0이면 가중치 전부, 경계에서 0. 선형.
	 * - 현재 표적 유지: 현재 표적에만 더한다.
	 * 새 후보 총점 ≥ 현재 표적 총점(유지 가산 포함) + TargetSwitchScoreMargin 이고 최소 유지시간이 지났을 때만 바꾼다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0"))
	float DistanceScoreWeight = 30.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0"))
	float RecentAttackScoreWeight = 40.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0"))
	float CloseThreatScoreWeight = 30.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0"))
	float CurrentTargetScoreBonus = 10.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0"))
	float TargetSwitchScoreMargin = 10.0f;
	/** 최근 공격 가산점이 유지되는 시간. 이 시간 동안 선형으로 줄어 0이 된다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="s"))
	float RecentAttackSeconds = 5.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="cm"))
	float CloseThreatRange = 1000.0f;
	/** 일반 표적 재평가 간격. 무효화·덫 요청·표적 없음은 기다리지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.1", Units="s"))
	float TargetEvaluationSeconds = 0.5f;
	/** 일반 표적이 실제로 바뀐 뒤 점수 차이로 다시 바꾸지 않는 최소 시간. 같은 표적을 다시 골라도 새로 세지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="s"))
	float MinTargetHoldSeconds = 2.0f;
	/**
	 * 현재 표적이 가려진 뒤 다른 보이는 플레이어로 재선정하기까지의 유예. 가려진 표적은 위치를 모르므로 점수로 비교하지 않고,
	 * 유예가 지나면 보이는 후보 중 최고 점수로 바꾼다(최소 유지시간과 점수 차이는 보지 않는다). 진행 중인 고정 사격에는 쓰지 않는다.
	 * 보이는 다른 플레이어가 없으면 기존처럼 바로 마지막 목격 위치를 수색한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Target", meta=(ClampMin="0.0", Units="s"))
	float LostSightGraceSeconds = 1.0f;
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
	/** 순찰 목적지를 찾는 반경. 현재 위치 기준이며 목적지와 경로는 공원 안이어야 한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Patrol", meta=(ClampMin="0.0", Units="cm"))
	float PatrolRadius = 1000.0f;
	/** 순찰 속도. 이동 속도 효과의 배율은 별도로 적용한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Patrol", meta=(ClampMin="1.0", Units="cm/s"))
	float PatrolSpeed = 150.0f;
	/** 이보다 가까운 순찰 목적지는 고르지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Patrol", meta=(ClampMin="0.0", Units="cm"))
	float PatrolMinDistance = 300.0f;
	/** 순찰 도착·대기 진입 후 다음 목적지까지 멈추는 시간(최소~최대 사이 임의값). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Patrol", meta=(ClampMin="0.0", Units="s"))
	float PatrolWaitMinSeconds = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Patrol", meta=(ClampMin="0.0", Units="s"))
	float PatrolWaitMaxSeconds = 4.0f;
	/** 목적지를 찾지 못했거나 이동이 실패·중단된 뒤 다시 고르기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Patrol", meta=(ClampMin="0.1", Units="s"))
	float PatrolRetrySeconds = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Patrol", meta=(ClampMin="10.0", Units="cm"))
	float PatrolAcceptanceRadius = 100.0f;

private:
	/**
	 * 상태별 태스크 진입. 이 상태의 시작 동작(교전 시작, 수색 이동, 귀환 이동, 귀환 마무리)을 실행하고
	 * 남은 전환 신호를 지운다.
	 */
	bool EnterStateTreeBehavior(EPDHunterBehavior State);
	/**
	 * 상태별 태스크 갱신. 현재 상태의 태스크만 0.1초마다 감지·행동·공격을 한 번 실행한다.
	 * 같은 프레임의 두 번째 호출과 다른 상태(부모 상태 등)의 태스크 호출은 무시한다.
	 */
	void TickStateTreeBehavior(EPDHunterBehavior State, float DeltaSeconds);
	/** TickStateTreeBehavior 본체. 중복 판단 방지에 쓸 프레임 번호를 받는다(실행 중에는 GFrameCounter, 시험은 자체 번호). */
	void TickStateTreeBehaviorAtFrame(EPDHunterBehavior State, float DeltaSeconds, uint64 Frame);

	/** 감지 컴포넌트로 현재 보이는 적대 대상을 모아 한 번 판단한다. */
	void RefreshBehavior(float DeltaSeconds);
	/** 보이는 대상과 경과 시간으로 한 단계 진행한다. 지각 시스템과 분리해 시험할 수 있다. */
	void UpdateBehavior(const TArray<AActor*>& VisibleActors, float DeltaSeconds);
	void UpdateCombat(const TArray<AActor*>& EligibleVisible, float DeltaSeconds);
	void UpdateReturn();
	/** 대기 중 순찰. 교전할 수 있고 교전 요청이 없을 때만 이동을 시작한다. 진행 중인 이동은 다시 요청하지 않는다. */
	void UpdatePatrol();
	/** 현재 위치에서 도달 가능한 지점 중 너무 가깝지 않고, 목적지와 경로 전체가 공원 안인 곳을 고른다. 시도 횟수는 제한한다. */
	bool FindPatrolGoal(FVector& OutGoal) const;
	/** 순찰 이동을 끝낸 것으로 보고 다음 목적지 선정까지 기다린다. bAfterArrival: 도착·대기 진입이면 임의 대기, 실패면 재시도 간격. */
	void WaitBeforePatrol(bool bAfterArrival);
	void SetPatrolSpeed(bool bEnabled);
	TOptional<float> SavedWalkSpeed;

	/**
	 * 마지막 목격 위치 접근을 마친 판단(도착·이동 종료)을 내렸다. 이후 주변 이동(SearchSweep)을 시작하고 도착 조건을 다시 보지 않는다.
	 * 수색 시간(SearchElapsed)은 이 판단부터 주변 이동 상태와 관계없이 흐른다.
	 */
	bool bSearchApproachDone = false;

	/** 수평 반경 안이고 높이 차가 보스 캡슐 반 높이 이내다. 위아래로 겹친 다른 층은 도착으로 보지 않는다. */
	bool IsSameFloorNear(const FVector& Location, const FVector& Goal, float Radius) const;
	/** 조작 가능한(기절·사망·탈출·접속 종료가 아닌) 플레이어 몸이다. */
	bool IsEligibleTarget(const AActor* Candidate) const;
	/** 발견 조건을 만족한 연속 목격 시간을 갱신하고, 0.5초를 채운 가장 가까운 플레이어를 돌려준다. */
	AActor* UpdateDiscovery(const TArray<AActor*>& EligibleVisible, float DeltaSeconds, bool bRequirePark);

	// 전환 신호. C++은 신호만 남기고, 진입 동작은 상태 태스크가 실행한다.
	/** 교전 요청의 출처. 시야 요청은 판단마다 다시 확인하고, 피격·우선 표적 요청은 교전 진입이 소비할 때까지 유지한다. */
	enum class ECombatRequestSource : uint8 { Sight, Damage, Priority };
	/**
	 * 교전 요청. 요청 표적은 Combat Requested 조건과 교전 진입이 같은 규칙(IsCombatRequestValid)으로 쓴다.
	 * bEngage: 진입 시 교전 단계 전환(대기·귀환). 진입 시 표적이 실제로 바뀌면 일반 최소 유지시간을 센다(우선 표적 제외).
	 * 먼저 들어온 유효 요청을 유지하고, 우선 표적은 덮어쓴다.
	 */
	bool RequestCombat(AActor* Target, bool bEngage, ECombatRequestSource Source);
	/** 대기·귀환에서 교전 요청. bFromSight: 발견(시야)인지, 피격인지. */
	bool RequestEngage(AActor* Target, bool bFromSight);
	/** 수색 중 교전할 표적을 찾음. 표적 적용·추격·공격은 Hunter Combat 진입 뒤에 한다. */
	void RequestResumeFromSearch(AActor& Target);
	/** 요청 표적이 유효하고, 교전 단계 전환이 필요하면 가능하다. */
	bool IsCombatRequestValid() const;
	void ClearTransitionSignals();
	/** 레이드 초기화(시작 인원 확정) 후 살아 있고 사망·레이드 종료 단계가 아니다. Engage가 성공할 수 있다. */
	bool CanEngage() const;
	bool HasArrivedHome() const;
	/** 이번 판단에서 공격·재배치가 따를 행동. 표적 상실·수색 완료 신호를 반영한다. */
	EPDHunterBehavior GetStepBehavior() const;

	bool Engage(AActor* Target, bool bStartHold);

	/** 표적 점수 항목. 모두 0~해당 가중치 범위다. */
	struct FTargetScore
	{
		float Distance = 0.0f;
		float RecentAttack = 0.0f;
		float CloseThreat = 0.0f;
		float Current = 0.0f;
		float Total() const { return Distance + RecentAttack + CloseThreat + Current; }
	};
	FTargetScore ScoreTarget(AActor& Candidate) const;
	/**
	 * 후보 중 최고 점수. 같으면 현재 표적, 그다음 가까운 쪽, 그다음 객체 고유 번호 순이라 배열 순서와 무관하다.
	 * 후보는 호출자가 거른 유효 플레이어다.
	 */
	AActor* SelectBestTarget(const TArray<AActor*>& Candidates) const;
	/** 교전 중(고정 사격 아님) 표적 결정. 덫 반응 요청이 먼저이고, 없으면 재평가 간격마다 점수로 고른다. */
	void UpdateTargetChoice(const TArray<AActor*>& EligibleVisible);
	/**
	 * 표적을 쓰는 유일한 경로(지우기는 ClearTarget). 같은 표적이면 아무것도 갱신하지 않는다.
	 * bStartHold: 일반 전환이면 최소 유지시간을 센다. 공격·이동 정리는 기존 경로(공격 컴포넌트의 표적 변경 정리, 추격 재요청)가 한다.
	 */
	void SwitchTarget(AActor* Target, bool bStartHold, const TCHAR* Reason);
	/** 전환 보류 이유가 바뀔 때만 로그를 남긴다. nullptr이면 보류 없음. */
	void NoteTargetHold(const TCHAR* Reason);
	void ApproachTarget(AActor& Target);
	/**
	 * 덫 반응 대상이 가려졌을 때 수색 대신 사격 위치로 옮긴다. 사거리 밖이면 기존 추격으로 거리만 좁힌다.
	 * 사거리 안에서는 진행 중인 이동을 유지하고 ChaseRetrySeconds 간격으로 다시 찾으며, 자리가 없으면 표적 쪽으로 걷지 않고 멈춘다.
	 */
	void SecureTrapShotPosition(AActor& Target);
	/**
	 * 사냥꾼 주변 고정 후보 7곳(옆 3m·6m, 앞으로 비켜선 자리)을 순서대로 보고,
	 * 사거리 안이고 눈높이에서 표적 머리까지 사선이 열리며 완전한 경로로 갈 수 있는 첫 자리.
	 */
	bool FindFiringPosition(const AActor& Target, FVector& OutGoal) const;
	/** 현재 발 위치에서 Goal까지 이동 요청과 같은 필터의 완전한 경로. 없거나 부분 경로면 nullptr. */
	const UNavigationPath* FindCompletePath(const FVector& Goal) const;
	/** Eye에서 표적 머리까지 총알 추적(Weapon 채널)이 표적 외에 막히지 않는다. */
	bool HasFiringLine(const FVector& Eye, const AActor& Target) const;
	/** 스나이퍼 발사 후 후딜부터 다음 추적 조준까지 재배치한다. 고정·덫 동작은 정지한다. */
	void UpdateRecoveryReposition();
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat", meta=(ClampMin="0.0", Units="cm"))
	float PreferredSniperDistance = 2000.0f;
	/** 저격 사이 재배치 한 걸음 거리(최소~최대에서 무작위). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Reposition", meta=(ClampMin="150.0", Units="cm"))
	float RepositionStepMin = 500.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Reposition", meta=(ClampMin="150.0", Units="cm"))
	float RepositionStepMax = 900.0f;
	/** 재배치 방향: 표적 쪽에서 벌어지는 각도(0 = 표적 쪽, 90 = 바로 옆). 클수록 옆으로 크게 움직이고 다가가는 양은 준다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Reposition", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float RepositionAngleMin = 60.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Reposition", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float RepositionAngleMax = 90.0f;
	/** 샷건 사격 중 원형 횡이동: 표적과의 거리를 이 범위로 맞추며 원을 따라 돈다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Strafe", meta=(ClampMin="100.0", Units="cm"))
	float StrafeMinRadius = 500.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Strafe", meta=(ClampMin="100.0", Units="cm"))
	float StrafeMaxRadius = 800.0f;
	/** 원을 따라 한 번에 가는 호 길이. 도착하면 같은 방향으로 다음 걸음을 간다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Strafe", meta=(ClampMin="100.0", Units="cm"))
	float StrafeStepDistance = 300.0f;
	/** 이 간격마다 도는 방향(좌우)을 무작위로 다시 고른다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Strafe", meta=(ClampMin="0.1", Units="s"))
	float StrafeTurnSeconds = 1.5f;
	/** 샷건 단계 동안 표적 주위를 돈다. 샷건 단계가 끝나거나 이탈·돌진·덫 반응·투척이면 자기 이동만 멈춘다. */
	void UpdateShotgunStrafe();
	/** Feet에서 Center 둘레로 Sign(+1과 -1은 서로 반대 방향) 방향으로 한 걸음 뒤의 원 위 점(높이는 Feet). */
	FVector GetStrafePoint(const FVector& Feet, const FVector& Center, float Sign) const;
	/** 원형 횡이동 이동을 멈추고 상태를 비운다. */
	void EndShotgunStrafe();
	/**
	 * 피격 시 이 시간 동안 시야각을 전방위(180°)로 넓힌다(약탈자 보스와 같은 방식). 뒤·옆의 탁 트인 곳에서 쏜 공격자를
	 * 돌아보지 않고 바로 발견하고, 표적을 바꿀지는 기존 점수 규칙이 정한다. 공격자를 발견하면 바로 되돌린다. 0이면 끔. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Sight", meta=(ClampMin="0.0", Units="s"))
	float HitAllAroundSightSeconds = 3.0f;
	/** 수색 중 피격으로 수색 위치를 다시 잡을 때, 같은 표적의 새 위치가 기존 수색 위치와 이 거리 안이면 다시 잡지 않는다(펠릿·연사 중복 방지). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Sight", meta=(ClampMin="0.0", Units="cm"))
	float HitSearchRedirectDistance = 300.0f;
	/** 시간이 지났거나 공격자를 발견했으면 전방위 시야를 되돌린다. */
	void UpdateAllAroundSight(const TArray<AActor*>& VisibleActors);
	/** 시야 설정의 시야각을 전방위로 바꾸거나 되돌린다. 감지(ThreatMemory)는 이 설정을 판단마다 읽는다. */
	void SetAllAroundSight(bool bEnabled);
	/** 수색 중 피격: 공격자를 표적으로 삼고 피격 순간 위치부터 수색을 다시 시작한다. */
	void RedirectSearchToAttacker(AActor& Attacker);
	bool bAllAroundSight = false;
	float AllAroundSightEndTime = 0.0f;
	float SavedPeripheralVisionAngle = 75.0f;
	TWeakObjectPtr<AActor> AllAroundAttacker;
	FAIRequestID StrafeMoveRequestID = FAIRequestID::InvalidRequest;
	float StrafeDirection = 1.0f;
	float NextStrafeTurnTime = 0.0f;
	float NextStrafeMoveTime = 0.0f;
	/** 샷건 교전이 끝나면 대상에게서 PreferredSniperDistance 떨어진 자리로 이탈한다. 그 이동 속도 배율. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat", meta=(ClampMin="0.1"))
	float DisengageSpeedMultiplier = 1.3f;
	/** 이탈 이동이 이 시간을 넘으면 도착하지 못해도 끝내고 기존 추격·사격 규칙으로 돌아온다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat", meta=(ClampMin="0.1", Units="s"))
	float DisengageMaxSeconds = 4.0f;
	/** 이탈 중이면 끝 조건을 보고, 아니면 샷건 교전 종료 신호를 받아 이탈을 시작한다. */
	void UpdateDisengage();
	/** 이탈 자리를 찾아 이동을 시작한다. 자리가 없으면 이탈하지 않는다. */
	bool BeginDisengage(const AActor& Target);
	/** 이탈을 끝내고 속도를 돌린다. 남은 이탈 이동은 멈춘다. 이탈 중이 아니면 아무것도 하지 않는다. */
	void EndDisengage();
	/** 대상 반대쪽(좌우 90°까지)으로 대상에게서 PreferredSniperDistance 떨어진 자리 중 NavMesh 위이고 완전한 경로가 있는 첫 자리. */
	bool FindDisengageGoal(const AActor& Target, FVector& OutGoal) const;
	/** 걷기 속도에 이탈 배율을 곱하거나 되돌린다. 이동 속도 효과와 같은 비율 방식이라 그 효과를 지우지 않는다. */
	void SetDisengageSpeed(bool bEnabled);
	bool bDisengaging = false;
	bool bDisengageSpeedApplied = false;
	float DisengageEndTime = 0.0f;
	FAIRequestID DisengageMoveRequestID = FAIRequestID::InvalidRequest;
	/** 저격 뒤 돌진: 표적이 이 거리 안이고 보이며 완전한 경로가 있으면 후딜 재배치 대신 표적에게 달려간다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Charge", meta=(ClampMin="0.0", Units="cm"))
	float ChargeMaxDistance = 2500.0f;
	/** 돌진 이동 속도 배율. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Charge", meta=(ClampMin="0.1"))
	float ChargeSpeedMultiplier = 1.6f;
	/** 돌진이 이 시간을 넘으면 끝낸다. 표적이 샷건 꺼내는 거리(ShotgunEquipRange) 안에 들어와도 끝낸다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Combat|Charge", meta=(ClampMin="0.1", Units="s"))
	float ChargeMaxSeconds = 3.0f;
	/** 돌진 중이면 끝 조건을 보고, 아니면 실제 저격 발사 신호를 받아 돌진을 시작한다. */
	void UpdateCharge();
	/** 경로 외의 돌진 시작 조건: 교전 중, 이탈·투척·덫 반응 아님, 현재 표적이 보이고 ShotgunEquipRange 밖 ChargeMaxDistance 안. */
	bool CanCharge(const AActor& Target) const;
	/** 표적까지 완전한 경로가 있으면 돌진 이동을 시작한다. */
	bool BeginCharge(AActor& Target);
	/** 경로 외의 돌진 끝 조건(이동 요청 교체는 UpdateCharge가 본다). */
	bool ShouldEndCharge() const;
	/** 돌진을 끝내고 속도를 돌린다. 남은 돌진 이동은 멈춘다. 돌진 중이 아니면 아무것도 하지 않는다. */
	void EndCharge();
	/** 걷기 속도에 돌진 배율을 곱하거나 되돌린다(이탈 속도와 같은 비율 방식). */
	void SetChargeSpeed(bool bEnabled);
	bool bCharging = false;
	bool bChargeSpeedApplied = false;
	float ChargeEndTime = 0.0f;
	TWeakObjectPtr<AActor> ChargeTarget;
	FAIRequestID ChargeMoveRequestID = FAIRequestID::InvalidRequest;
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
	/** 일반 전환 최소 유지가 끝나는 판단 시간. */
	float TargetHoldEndTime = 0.0f;
	/** 다음 일반 점수 재평가 판단 시간. */
	float NextTargetEvaluationTime = 0.0f;
	/** 현재 표적을 마지막으로 본(또는 표적으로 삼은) 판단 시간. 시야 상실 유예에 쓴다. */
	float CurrentTargetSeenTime = 0.0f;
	/**
	 * 플레이어별 마지막 실제 피해 판단 시간. 피해량·횟수는 쌓지 않으므로 펠릿·같은 프레임 피해는 같은 값으로 덮어쓴다.
	 * 위치는 저장하지 않는다(보이는 후보에만 점수로 쓴다). 귀환 완료·정지 시 지운다.
	 */
	TMap<TWeakObjectPtr<AActor>, float> LastAttackTimes;
	/** 마지막으로 로그에 남긴 전환 보류 이유. 같은 이유는 다시 남기지 않는다. */
	const TCHAR* LastTargetHoldReason = nullptr;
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
	bool bSniperRepositionActive = false;
	float NextRepositionTime = 0.0f;
	TWeakObjectPtr<AActor> MoveGoalActor;
	/** 순찰 이동 요청을 보냈고 아직 끝을 처리하지 않았다. 대기를 벗어날 때 이 이동을 멈춘다. */
	bool bPatrolMoving = false;
	/** 이 판단 시간 전에는 다음 순찰 목적지를 고르지 않는다. */
	float NextPatrolTime = 0.0f;
	/** 플레이어별 연속 목격 시간. 보이지 않거나 조작할 수 없게 되면 지운다. */
	TMap<TWeakObjectPtr<AActor>, float> SightSeconds;
	FDelegateHandle DamagedHandle;

	bool bCombatRequested = false;
	/** 대기·귀환에서 온 요청이라 교전 진입 시 Engage(교전 단계 전환 + 표적 유지)를 한다. */
	bool bCombatRequestEngages = false;
	/** 우선 표적(덫) 요청이다. 진입 시 표적이 바뀌어도 일반 최소 유지시간을 세지 않는다. */
	bool bCombatRequestPriority = false;
	/** 시야로 생긴 요청이다. 판단 시작에 지우고, 그 판단에서 여전히 보이면 다시 세운다. */
	bool bCombatRequestFromSight = false;
	TWeakObjectPtr<AActor> CombatRequestTarget;
	// 아래 신호는 판단(0.1초)마다 다시 계산한다. 재발견과 같은 판단에서 정해지므로 함께 평가된다.
	bool bTargetLostSignal = false;
	bool bSearchFinishedSignal = false;
	bool bArrivedHomeSignal = false;
	float StateTreeStepElapsed = 0.0f;
	uint64 LastStateTreeStepFrame = 0;
#if WITH_DEV_AUTOMATION_TESTS
	bool bSkipStateTreeStartForTests = false;
#endif
};
