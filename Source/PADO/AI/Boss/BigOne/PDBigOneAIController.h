// 포함 기능
// - 서버 StateTree 실행과 사망·레이드 종료 시 정지
// - 시야 기반 표적 선택(활동 가능 가시자 → 최근 목격 활동 가능자 → 가시 기절자)
// - 활동 가능 플레이어별 마지막 목격 위치의 5초 기억
// - 이동 요청 ID별 경로 이동 실패 기록
// - 활동 가능 표적의 시야·마지막 목격 정보로 공격 선택 정보 구성과 공격 가능 여부
// - 활동 구역 내 활동 가능 플레이어 부재 시간과 복귀 조건
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "PADO/AI/Boss/BigOne/Struct/PDBigOneAttackContext.h"
#include "PDBigOneAIController.generated.h"

class APDBigOne;
class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UStateTreeAIComponent;

DECLARE_MULTICAST_DELEGATE(FPDBigOneDecisionChanged);

UCLASS()
class PADO_API APDBigOneAIController : public AAIController
{
	GENERATED_BODY()

public:
	APDBigOneAIController();

	APDBigOne* GetBigOne() const { return BigOne.Get(); }
	AActor* GetTarget() const { return CurrentTarget.Get(); }
	bool IsTargetVisible() const { return bTargetVisible; }
	bool HasRecentLastSeen() const;
	FVector GetLastSeenLocation() const { return LastSeenLocation; }
	bool HasActivePlayerInArena() const { return bHasActivePlayerInArena; }
	/** 교전 중 활동 구역에 활동 가능한 플레이어가 복귀 대기 시간 동안 없었다. */
	bool ShouldReturnHome() const;
	EPDBossEncounterPhase GetEncounterPhase() const;
	/** 교전 중 활동 가능 표적에게 보스가 지금 공격을 시작할 수 있다. 보이면 부채꼴·도약, 가려졌으면 돌진. */
	bool CanAttack() const { return bCanAttack; }
	/** 현재 활동 가능 표적의 시야·마지막 목격 정보를 채운다. 표적이 없거나 기절·사망·이탈이면 false. */
	bool GetAttackContext(FPDBigOneAttackContext& OutContext) const;
	/** 공격 예고부터 회복 종료까지 표적 주시를 멈추고 공격 방향을 유지한다. */
	void SetAttackFocusLocked(bool bLocked);
	/** 해당 이동 요청이 경로 이동 중 실패했으면 실패 시각을 돌려준다. 중단·새 요청 교체는 실패로 보지 않는다. */
	bool GetMoveFailureTime(FAIRequestID RequestID, float& OutFailureTime) const;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

	/** 표적·시야·기억·복귀 조건·공격 가능 여부·교전 단계가 바뀌면 서버에서 발신한다. */
	FPDBigOneDecisionChanged OnDecisionChanged;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|AI")
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Sight")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Sight")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|AI", meta=(ClampMin="0.0"))
	float LastSeenMemorySeconds = 5.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|AI", meta=(ClampMin="0.0"))
	float NoActivePlayerSecondsBeforeReturn = 10.0f;

private:
	void RefreshDecision();
	void RefreshTarget();
	void RefreshActivePlayerInArena();
	bool IsEligiblePlayer(const AActor* Candidate, bool& bOutDowned) const;
	float GetSecondsSinceLastSeen() const;
	UFUNCTION()
	void HandleBossDied(APDBossCharacterBase* DeadBoss);
	void StopBehavior();

	TWeakObjectPtr<APDBigOne> BigOne;
	TWeakObjectPtr<AActor> CurrentTarget;
	FVector LastSeenLocation = FVector::ZeroVector;
	float LastSeenTime = -1.0f;
	bool bTargetVisible = false;
	bool bAttackFocusLocked = false;
	bool bHasActivePlayerInArena = false;
	bool bCanAttack = false;
	float NoActivePlayerSeconds = 0.0f;
	/** 활동 가능 플레이어별 마지막 목격 위치와 시각. 기억 시간이 지나거나 활동 불가가 되면 제거한다. */
	struct FSeenRecord
	{
		FVector Location = FVector::ZeroVector;
		float Time = -1.0f;
	};
	TMap<TWeakObjectPtr<AActor>, FSeenRecord> SeenRecords;
	FAIRequestID LastFailedMoveRequestID;
	float LastMoveFailureTime = -1.0f;
	EPDBossEncounterPhase LastPhase = EPDBossEncounterPhase::Dormant;
	FTimerHandle RefreshTimer;
	bool bBehaviorStopped = false;
};
