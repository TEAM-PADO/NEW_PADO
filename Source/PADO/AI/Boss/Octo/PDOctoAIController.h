// 포함 기능
// - 옥토 AIController. 상태별 진행(대기·추격·수색·귀환)은 StateTree 태스크(PDOctoStateTreeTasks)가 맡고,
//   이 컨트롤러는 태스크들이 함께 쓰는 서비스만 제공한다.
//   - 시야 수집(공용 감지 컴포넌트, 판단당 한 번)과 표적 자격(조작 가능한 플레이어·기절 제외·보스 구역 안)
//   - 교전 시작 단서: 구역 안 시야 발견, 구역 안 플레이어의 유효 피격
//   - 현재 표적·마지막 목격 위치, 이동 요청과 완료 추적, 수색 이동(공용 SearchSweep)
//   - 다인전 표적(D10): 최근 피해·근접 위협·거리 점수, 최소 유지시간. 패턴 선택(D10): 근접 우선, 돌진·도약·투척 가중치 무작위
//   - 사망·레이드 종료·빙의 해제 시 정지
// - 사냥꾼 AIController의 구조를 참고했다. 사냥꾼 코드는 변경·상속하지 않는다.
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDOctoAttackTypes.h"
#include "PDOctoAIController.generated.h"

class APDBossCharacterBase;
class APDOcto;
class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UPDAISearchSweepComponent;
class UPDAITargetSensingComponent;
class UPDOctoConfigData;
class UStateTreeAIComponent;
struct FPDDamageEvent;

UCLASS()
class PADO_API APDOctoAIController : public AAIController
{
	GENERATED_BODY()

public:
	APDOctoAIController();

	APDOcto* GetOcto() const { return Octo.Get(); }
	/** 빙의한 옥토의 설정. 빙의 전이면 C++ 기본값이다. */
	const UPDOctoConfigData& GetConfig() const;
	UPDAITargetSensingComponent* GetTargetSensing() const { return TargetSensing; }
	UPDAISearchSweepComponent* GetSearchSweep() const { return SearchSweep; }

	/** 사망·레이드 종료·빙의 해제로 판단을 멈췄다. 태스크는 아무것도 하지 않는다. */
	bool IsStopped() const { return bStopped; }
	/**
	 * 태스크 판단 전에 부른다. 사망·레이드 종료 단계면 정지하고 false다.
	 * 기반 클래스의 레이드 종료는 행동 정리만 부르므로(귀환 초기화도 같은 정리를 부른다) 단계로 판단한다.
	 */
	bool CanAct();
	/** 레이드 초기화 후 살아 있고 교전 단계로 바꿀 수 있다. */
	bool CanEngage() const;

	// ---- 감지 ----
	/** 조작 가능한(기절·사망·탈출·접속 종료가 아닌) 플레이어 몸이고 보스 구역 안이다. */
	bool IsEligibleTarget(const AActor* Candidate) const;
	/** 지금 보이는 유효 표적. 같은 프레임에서는 한 번만 수집한다. */
	const TArray<AActor*>& GetVisibleTargets();
	/**
	 * 교전 시작 단서(대기·수색·귀환 공용). 발견 거리 안에서 DetectionSeconds 동안 연속으로 본 가장 가까운 플레이어,
	 * 없으면 마지막 유효 피격의 공격자. 피격 단서는 돌려주면 소비한다. 보이지 않는 공격자의 현재 위치는 읽지 않는다.
	 */
	AActor* FindEngageTarget(float DeltaSeconds);
	/** 지금 보이는 유효 표적 중 가장 가까운 플레이어(교전 중 재발견·대체용, 발견 거리·시간 조건 없음). */
	AActor* SelectNearestVisible();
	/**
	 * 마지막 유효 피격의 공격자를 꺼낸다(한 번만). 지금도 유효한 표적이고 피격 직후(PendingAttackerMaxAge 이내)일 때만 돌려준다.
	 * 오래된 단서로 보이지 않는 공격자의 현재 위치를 읽지 않게 한다.
	 */
	AActor* ConsumePendingAttacker();
	/** 피격 단서가 유효한 시간. 판단 주기 두 번보다 짧지 않다. */
	float GetPendingAttackerMaxAge() const;
	/** 발견·피격 단서를 지운다(교전 시작·귀환 완료·정지). */
	void ClearEngageClues();

	// ---- 표적 ----
	AActor* GetCurrentTarget() const { return CurrentTarget.Get(); }
	/** 현재 표적이 있고 유효하다. 대기·수색·귀환에서 추격으로 가는 StateTree 조건이 읽는다. */
	bool HasCombatTarget() const { return IsEligibleTarget(CurrentTarget.Get()); }
	/** 대기·귀환에서 교전 단계로 바꾸고 표적을 정한다. 레이드 초기화 전이면 실패한다. */
	bool Engage(AActor* Target);
	/** 표적만 바꾼다(수색 중 재발견, 추격 중 대체). 보이는 표적이므로 마지막 목격 위치를 갱신한다. */
	void SetCurrentTarget(AActor* Target);
	void ClearTarget();
	/**
	 * 공격 사이의 표적 갱신(추격이 판단마다 부른다). 현재 표적이 유효하고 보이면 유지시간(TargetHoldSeconds) 동안 그대로 두고,
	 * 유지시간이 지났거나 표적이 무효·가려졌으면 보이는 유효 플레이어 중 점수가 가장 높은 대상으로 바꾼다.
	 * 보이는 유효 플레이어가 없으면 nullptr(표적은 그대로 둔다).
	 */
	AActor* UpdateCombatTarget();
	/** 보이는 유효 플레이어 중 점수(최근 피해 + 근접 위협 + 거리)가 가장 높은 대상. 같으면 현재 표적, 그다음 가까운 대상. */
	AActor* SelectBestTarget();
	/** 표적 점수. MaxRecentDamage는 후보 중 가장 많은 최근 피해량(0이면 최근 피해 점수 없음). */
	float ScoreTarget(const AActor& Candidate, float MaxRecentDamage) const;
	/** Attacker가 최근 RecentDamageWindowSeconds 안에 옥토에게 준 누적 피해량(서버). */
	float GetRecentDamage(const AActor* Attacker) const;
	/** 현재 표적을 고른 뒤 유지시간이 지났다. */
	bool IsTargetHoldOver() const;

	// ---- 패턴 선택(D10) ----
	/**
	 * 지금 현재 표적에게 시작할 공격. 공격 중·공격 사이 휴식(AttackRestSeconds) 중이면 None.
	 * 근접할 수 있으면 근접, 아니면 시작 가능한 돌진·도약·투척 중 가중치로 고른다. 직전 공격은 다른 후보가 있으면 뺀다.
	 * Roll은 [0, 1) 추첨 값이다. 쓸 공격이 없으면 None(추격 계속, 다음 판단에 다시 고른다).
	 */
	EPDOctoAttackType ChooseAttack(float Roll) const;
	/** 추격이 판단마다 부른다. 고른 공격을 Octo Selected Attack 조건이 읽어 그 공격 상태로 보낸다. */
	void UpdateSelectedAttack();
	EPDOctoAttackType GetSelectedAttack() const { return SelectedAttack; }
	/** 추격 진입·공격 상태 시작 때 지운다(지난 선택으로 다시 전환하지 않게). */
	void ClearSelectedAttack() { SelectedAttack = EPDOctoAttackType::None; }

	// ---- 이동 ----
	/** GoalActor가 있으면 그 액터를, 없으면 Goal을 향해 이동한다. 이전 요청의 늦은 완료 알림은 새 요청 상태를 바꾸지 않는다. */
	void MoveToGoal(const FVector& Goal, float AcceptanceRadius, AActor* GoalActor = nullptr);
	/** 현재 이동 요청이 도착·실패·중단으로 끝났다(요청 즉시 끝난 경우 포함). */
	bool IsMoveEnded() const { return bMoveEnded; }
	bool DidMoveReachGoal() const { return bMoveReachedGoal; }
	AActor* GetMoveGoalActor() const { return MoveGoalActor.Get(); }
	/** 자기 이동 요청을 멈춘다. */
	void StopOwnMove();
	/**
	 * 표적 없이 이동하는 상태(대기·수색·귀환)에서 true: 몸이 이동 방향을 본다(컨트롤러 회전 대신 이동 방향 회전).
	 * 표적을 주시하는 상태(추격)에서 false로 원래 설정을 되돌린다. 여러 번 불러도 한 번만 바꾼다.
	 */
	void SetFaceMoveDirection(bool bEnable);
	/** 대기 중 돌아다닐 지점: 보스 구역 안의 NavMesh로 갈 수 있는 무작위 지점(지금 위치에서 IdleWanderMinDistance 이상). 없으면 false. */
	bool FindIdleWanderPoint(FVector& OutPoint) const;
	/** 수평 반경 안이고 높이 차가 옥토 캡슐 반 높이 이내다(다른 층 제외). */
	bool IsSameFloorNear(const FVector& Location, const FVector& Goal, float Radius) const;

	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;
	/**
	 * 조준·주시 시점. 감지 시야(옥토의 GetActorEyesViewPoint, 수평)와 분리해 기존처럼 Pawn 시점 위치 + 컨트롤 회전(주시로 기운 Pitch 포함)을 준다.
	 * 공격·조준 계산이 이 시점을 쓰면 상하 조준을 유지한다.
	 */
	virtual void GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;

#if WITH_DEV_AUTOMATION_TESTS
	/** 시험 전용. 빙의할 때 StateTree를 시작하지 않는다. Possess 전에 설정한다. */
	void SetSkipStateTreeStartForTests(const bool bSkip) { bSkipStateTreeStartForTests = bSkip; }
	/** 시험 전용. 지각 대신 이 목록을 보이는 대상으로 쓴다(유효 표적 검사는 그대로). */
	void SetVisibleActorsForTests(const TArray<AActor*>& Actors) { VisibleOverrideForTests = Actors; bUseVisibleOverrideForTests = true; }
	/** 시험 전용. 패턴 선택이 공격별 시작 조건 대신 이 목록에 있는 공격만 시작할 수 있다고 본다. */
	void SetAttackAvailabilityForTests(const TArray<EPDOctoAttackType>& Types) { AttackAvailabilityForTests = Types; bUseAttackAvailabilityForTests = true; }
#endif

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDOctoLifecycleTest;
	friend class FPDOctoSelectionTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Octo")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Octo")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Octo")
	TObjectPtr<UPDAITargetSensingComponent> TargetSensing;
	/** 수색 단계 주변 이동. 반경·속도 등 수색 이동 설정은 이 컴포넌트에서 조절한다. */
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Octo")
	TObjectPtr<UPDAISearchSweepComponent> SearchSweep;
	/** 실행할 StateTree(ST_Octo)는 BP 컨트롤러의 이 컴포넌트에 지정한다. 빙의할 때 시작한다. */
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Octo")
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;

private:
	void HandleDamaged(const FPDDamageEvent& Event);
	UFUNCTION()
	void HandleBossDied(APDBossCharacterBase* DeadBoss);
	/** 판단을 멈추고 표적·이동·수색·단서를 정리한다. 여러 번 불러도 한 번만 처리한다. */
	void StopBehavior();

	TWeakObjectPtr<APDOcto> Octo;
	TWeakObjectPtr<AActor> CurrentTarget;
	bool bStopped = false;

	TArray<AActor*> VisibleTargets;
	uint64 VisibleTargetsFrame = MAX_uint64;
	/** 플레이어별 연속 목격 시간. 조건을 벗어나면 지운다. */
	TMap<TWeakObjectPtr<AActor>, float> SightSeconds;
	/** 마지막 유효 피격의 공격자. 교전 시작 단서로 한 번 소비한다. */
	TWeakObjectPtr<AActor> PendingAttacker;
	/** PendingAttacker를 기록한 월드 시각. */
	double PendingAttackerTime = 0.0;
	FDelegateHandle DamagedHandle;

	/** 유효 피격 기록(표적 점수의 최근 피해). 기록 시간 창이 지난 항목은 새 피격 때 지운다. */
	struct FRecentDamage
	{
		TWeakObjectPtr<AActor> Attacker;
		double Time = 0.0;
		float Damage = 0.0f;
	};
	TArray<FRecentDamage> RecentDamage;
	/** 현재 표적을 고른 월드 시각(최소 유지시간). */
	double TargetChosenTime = 0.0;
	EPDOctoAttackType SelectedAttack = EPDOctoAttackType::None;

	bool bFacingMoveDirection = false;
	bool bSavedUseControllerRotationYaw = true;
	bool bSavedOrientRotationToMovement = false;
	bool bSavedUseControllerDesiredRotation = false;
	FAIRequestID ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	bool bMoveEnded = true;
	bool bMoveReachedGoal = false;
	TWeakObjectPtr<AActor> MoveGoalActor;

#if WITH_DEV_AUTOMATION_TESTS
	bool bSkipStateTreeStartForTests = false;
	bool bUseVisibleOverrideForTests = false;
	TArray<AActor*> VisibleOverrideForTests;
	bool bUseAttackAvailabilityForTests = false;
	TArray<EPDOctoAttackType> AttackAvailabilityForTests;
#endif
};
