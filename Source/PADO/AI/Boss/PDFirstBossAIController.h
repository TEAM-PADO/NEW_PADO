// 포함 기능
// - 시야 기반 플레이어 선택과 활동 가능 대상 우선순위
// - 마지막 목격 위치의 5초 기억과 활동 구역 내 생존자 확인
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDFirstBossAIController.generated.h"

class APDFirstBoss;
class UAIPerceptionComponent;
class UAISenseConfig_Sight;

UCLASS()
class PADO_API APDFirstBossAIController : public AAIController
{
	GENERATED_BODY()

public:
	APDFirstBossAIController();

	/** 보스의 판단 시점에 한 번 호출한다. */
	void RefreshTarget();
	AActor* GetTarget() const { return CurrentTarget.Get(); }
	bool IsTargetVisible() const { return bTargetVisible; }
	bool HasRecentLastSeen(float MaxAgeSeconds) const;
	float GetSecondsSinceLastSeen() const;
	FVector GetLastSeenLocation() const { return LastSeenLocation; }
	bool HasActivePlayerInArena() const;

protected:
	virtual void OnPossess(APawn* InPawn) override;

private:
	bool IsEligiblePlayer(const AActor* Candidate, bool& bOutDowned) const;

	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Sight")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Sight")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;
	TWeakObjectPtr<APDFirstBoss> Boss;
	TWeakObjectPtr<AActor> CurrentTarget;
	FVector LastSeenLocation = FVector::ZeroVector;
	float LastSeenTime = -1.0f;
	bool bTargetVisible = false;
};
