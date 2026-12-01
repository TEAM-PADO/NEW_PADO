// 포함 기능
// - 아는 위협이 없을 때: 배치된 스플라인 순찰로를 왕복(닫힌 경로는 순환)하거나, 경로가 없으면 배치 위치 주변을 배회한다
// - 끝점·배회 대기 중에는 고개를 돌려 살핀다
// - 경계가 남아 있으면(수색을 포기한 뒤 등) 총을 든 채 걷고, 더 자주 멈춰 마지막 경보 쪽을 돌아본다
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Patrol.generated.h"

class USplineComponent;

UCLASS(meta=(DisplayName="Patrol"))
class PADO_API UPDRangedTactic_Patrol : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Patrol();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 경계 수준이 이 값 이상이면 총을 든 채 순찰한다(교전 직후 등). */
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(ClampMin="0", ClampMax="1"))
	float CautiousAlertLevel = 0.3f;
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(ClampMin="1", Units="cm"))
	float AcceptanceRadius = 100.0f;
	/** 끝점에서 멈추는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(Units="s"))
	FVector2D EndpointWaitSeconds = FVector2D(1.0, 3.0);
	/** 지나가는 점마다 잠깐 멈출 확률. */
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(ClampMin="0", ClampMax="1"))
	float MidpointPauseChance = 0.2f;
	/** 경계가 남아 있을 때(CautiousAlertLevel 이상) 지나가는 점마다 멈출 확률. 멈추면 마지막 경보 쪽을 돌아본다. */
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(ClampMin="0", ClampMax="1"))
	float CautiousPauseChance = 0.5f;
	/** 마지막 경보 뒤 이 시간 안이면, 경계 중 멈출 때 그쪽을 돌아본다. */
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(ClampMin="0", Units="s"))
	float LookBackSeconds = 90.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="100", Units="cm"))
	float WanderRadius = 900.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="0", Units="cm"))
	float MinWanderDistance = 250.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(Units="s"))
	FVector2D WanderWaitSeconds = FVector2D(2.0, 5.0);

private:
	void AdvancePoint(int32 PointCount);
	bool RequestPointMove(APDRangedEnemyController& AI);
	bool RequestWanderMove(APDRangedEnemyController& AI, const APDRangedEnemy& Body);
	void StartWait(APDRangedEnemyController& AI, float Seconds);
	bool IsCautious(const APDRangedEnemyController& AI) const;

	TWeakObjectPtr<USplineComponent> Spline;
	bool bWandering = false;
	int32 PointIndex = 0;
	int32 Direction = 1;
	int32 ConsecutiveFailures = 0;
	float WaitRemaining = 0.0f;
	FVector GoalLocation = FVector::ZeroVector;
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
};
