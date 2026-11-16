// 포함 기능
// - 서버 StateTree 실행과 사망 시 정지(StateTree는 BP 컨트롤러에서 지정)
// - 시야(머리 노출 포함)·청각으로 표적·소리·마지막 목격 위치를 공용 감지 컴포넌트에 기록
// - 판단 정보(공격 가능·표적 보임·최근 단서의 소리/목격·복귀 필요) 계산과 변경 시 OnDecisionChanged
// - 이동 요청 ID별 경로 이동 실패 기록
// - 군중 회피 경로 이동(Detour Crowd), 주변에 플레이어가 없고 할 일이 없으면 판단 간격을 늘림
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDZombieController.generated.h"

class APDZombie;
class UAIPerceptionComponent;
class UAISenseConfig_Hearing;
class UAISenseConfig_Sight;
class UPDAITargetSensingComponent;
class UStateTreeAIComponent;
struct FAIStimulus;

DECLARE_MULTICAST_DELEGATE(FPDZombieDecisionChanged);

UCLASS()
class PADO_API APDZombieController : public AAIController
{
	GENERATED_BODY()

public:
	explicit APDZombieController(const FObjectInitializer& ObjectInitializer);

	APDZombie* GetZombie() const { return Zombie.Get(); }
	AActor* GetTarget() const { return CurrentTarget.Get(); }
	/** 지금 표적에게 공격을 시작할 수 있거나 공격 중이다. 공격 중 다시 고르기에서 공격 상태가 끊기지 않게 공격 중에도 참이다. */
	bool CanAttack() const { return Decision.bCanAttack; }
	/** 활동 가능한 표적이 보인다. 빈사자는 표적으로 삼지 않는다. */
	bool IsTargetVisible() const { return Decision.bTargetVisible; }
	/** 조사할 소리가 있다. 마지막 목격 위치가 더 최근이면 거짓이고, 그 수색이 끝나면 다시 참이 된다. */
	bool HasNoise() const { return Decision.bHasNoise; }
	FVector GetNoiseLocation() const;
	/** 마지막으로 들은 소리가 총성보다 큰 소리(폭발 등)다. 조사 태스크가 더 넓게·오래 돌아본다. */
	bool IsLoudNoise() const { return bLoudNoise; }
	/** StateTree 수색 상태에 전달하는 목격 또는 피격 단서다. */
	bool HasLastSeen() const { return Decision.SearchClue != ESearchClue::None; }
	FVector GetLastSeenLocation() const;
	FVector GetSearchLocation() const;
	/** 단서를 처리한 뒤 원래 자리에서 떨어져 있거나, 원래 자리에서 이탈 거리보다 멀다. */
	bool ShouldReturnHome() const { return Decision.bShouldReturnHome; }

	/** 표적·단서를 다시 읽어 판단 정보를 갱신한다. 바뀌면 OnDecisionChanged를 보낸다. */
	void RefreshDecision();
	/** 피격 순간 공격자 위치를 수색 단서로 기억한다. */
	void NoticeDamageSource(const AActor& Attacker);
	/** 소리 위치를 조사 단서로 기억하고 바로 판단한다(소음으로 생성된 좀비가 먼저 소음 위치를 조사할 때). */
	void InvestigateNoise(const FVector& Location, FName NoiseTag = NAME_None);
	/** 소리 위치 조사를 마쳤다. 단서를 지우고 바로 판단 정보를 갱신한다. */
	void FinishInvestigation();
	/** 마지막 목격 위치 수색을 마쳤다. */
	void FinishSearch();
	void FinishBlockedChase(AActor& Target);
	enum class ESearchMovement { None, Approach, Sweep };
	/** 수색 태스크가 마지막 목격 위치로 이동하는 단계와 도착 후 주변을 살피는 단계를 구분한다. 소리 조사도 도착 후 Sweep을 쓴다. */
	void SetSearchMovement(ESearchMovement Movement);
	/** 원래 자리에 도착했다. */
	void NotifyReturnedHome();

	/** 빅원이 파견한 개체(역할 Disruptor)다. 시야와 관계없이 유효 참가자를 계속 쫓고, 수색·복귀를 하지 않는다. */
	bool IsDispatched() const;
	/** 파견 시 배정한 표적. 유효한 동안 유지하고, 무효가 되면 가장 가까운 유효 참가자로 바꾼다. */
	void AssignDispatchTarget(AActor* Target) { CurrentTarget = Target; }
	/** 파견 개체가 표적에게 가기 전에 먼저 지날 동굴 출구. */
	void SetDispatchExit(const FVector& Location) { DispatchExit = Location; }
	bool GetDispatchExit(FVector& OutLocation) const;
	/** 출구를 지났거나 출구로 갈 길이 없다. */
	void ClearDispatchExit() { DispatchExit.Reset(); }

	/** 해당 이동 요청이 경로 이동 중 실패했으면 실패 시각을 돌려준다. 중단·새 요청 교체는 실패로 보지 않는다. */
	bool GetMoveFailureTime(FAIRequestID RequestID, float& OutFailureTime) const;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

	UFUNCTION(BlueprintNativeEvent, Category="PADO|Zombie")
	bool IsHostile(AActor* Candidate) const;
	virtual bool IsHostile_Implementation(AActor* Candidate) const;

	/** 판단 정보가 바뀌면 서버에서 발신한다. */
	FPDZombieDecisionChanged OnDecisionChanged;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDZombieDecisionTest;
	friend class FPDZombieHearingTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|AI")
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;
	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Sense")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Sense")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;
	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Sense")
	TObjectPtr<UAISenseConfig_Hearing> HearingConfig;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Sense")
	TObjectPtr<UPDAITargetSensingComponent> TargetSensing;

private:
	enum class ESearchClue { None, Sight, Damage };

	struct FDecision
	{
		bool bCanAttack = false;
		bool bTargetVisible = false;
		bool bHasNoise = false;
		ESearchClue SearchClue = ESearchClue::None;
		bool bShouldReturnHome = false;
		bool operator==(const FDecision& Other) const = default;
	};

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);
	UFUNCTION()
	void HandleZombieDied(APDZombie* DeadZombie);
	void RefreshTarget();
	FDecision BuildDecision() const;
	void ApplyMovementPace(APDZombie& Body, const FDecision& CurrentDecision) const;
	void ApplyLookTarget(APDZombie& Body, const FDecision& CurrentDecision) const;
	static bool IsLoudNoiseTag(FName NoiseTag);
	/** 단서 처리 뒤 원래 자리에서 멀면 복귀를 예약한다. */
	void RequestReturnIfAway();
	void StopBehavior();
	/** 다음 판단 갱신을 예약한다. 할 일이 없고 근처에 플레이어가 없으면 간격을 늘린다. */
	void ScheduleRefresh(const FDecision& Current);
	float GetNearestPlayerDistance() const;
	/** 할 일(표적·단서·복귀)이 있거나 플레이어가 가까우면 기본 간격, 아니면 긴 간격. */
	static float ChooseRefreshInterval(bool bBusy, float NearestPlayerDistance);

	TWeakObjectPtr<APDZombie> Zombie;
	TWeakObjectPtr<AActor> CurrentTarget;
	TWeakObjectPtr<AActor> BlockedTarget;
	TOptional<FVector> DispatchExit;
	FVector BlockedTargetLocation = FVector::ZeroVector;
	float BlockedTargetUntil = 0.0f;
	FDecision Decision;
	/** 최근 단서를 고르기 위한 시각. 둘 다 있으면 더 늦게 생긴 쪽만 판단 정보에 낸다. */
	float NoiseTime = -1.0f;
	bool bLoudNoise = false;
	float LostSightTime = -1.0f;
	TOptional<FVector> DamageClue;
	float DamageTime = -1.0f;
	bool bReturnPending = false;
	bool bBehaviorStopped = false;
	ESearchMovement SearchMovement = ESearchMovement::None;
	FAIRequestID LastFailedMoveRequestID;
	float LastMoveFailureTime = -1.0f;
	FTimerHandle RefreshTimer;
};
