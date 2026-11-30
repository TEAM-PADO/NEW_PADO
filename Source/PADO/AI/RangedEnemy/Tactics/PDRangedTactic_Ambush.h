// 포함 기능
// - 보이지 않는 위협(소리·동료 정보·놓친 자리)이 있는 곳을 확인하러 걸어 들어가는 대신, 그 자리가 보이는 가까운 자리로 옮겨
//   그쪽을 겨누고 기다린다. 나타나면 사격 능력이 짧은 반응으로 쏜다(사격 지시 Ambush)
// - 자리는 가능하면 엄폐에서 내민 자리(벽 모서리 옆, 낮은 엄폐 위로 선 자리), 없으면 그 자리가 보이는 곳, 그것도 없으면 지금 자리
// - 한참 안 나오면 끝낸다. 그 뒤 확인하러 가기 등을 판단이 고른다(이 행동은 한동안 다시 고르지 않는다)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Ambush.generated.h"

UCLASS(meta=(DisplayName="Ambush"))
class PADO_API UPDRangedTactic_Ambush : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Ambush();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="0", ClampMax="1"))
	float BaseScore = 0.5f;
	/** 총성이거나 같은 쪽에서 소리가 반복될 때 더한다. */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="0", ClampMax="1"))
	float StrongCueBonus = 0.05f;
	/** 신뢰도가 이보다 낮은 단서로는 기다리지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="0", ClampMax="1"))
	float MinConfidence = 0.3f;
	/** 정보가 이보다 오래됐으면 기다리지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="0", Units="s"))
	float FreshInfoSeconds = 15.0f;
	/** 위협 추정 위치까지 이 거리(최소~최대) 안일 때만 기다린다. 너무 가까우면 확인하고, 너무 멀면 기다릴 까닭이 없다. */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(Units="cm"))
	FVector2D ThreatDistanceRange = FVector2D(500.0, 4000.0);
	/** 교전 중 이 시간 안에 사라진 위협이면 점수에 곱한다(그 자리 겨누기가 먼저다). */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="0", Units="s"))
	float RecentlySeenSeconds = 6.0f;
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="0", ClampMax="1"))
	float RecentlySeenScale = 0.6f;
	/** 기다릴 자리를 찾는 거리. */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="100", Units="cm"))
	float MaxMoveDistance = 800.0f;
	/** 기다리는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(Units="s"))
	FVector2D WaitSeconds = FVector2D(6.0, 14.0);
	/** 기다릴 때 웅크릴 확률. 웅크려도 그 자리가 보일 때만 웅크린다. */
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="0", ClampMax="1"))
	float CrouchChance = 0.35f;
	UPROPERTY(EditAnywhere, Category="Ambush", meta=(ClampMin="1", Units="s"))
	float MoveTimeoutSeconds = 6.0f;

private:
	/** 그 자리가 보이는 기다릴 자리를 고른다. */
	bool PickWatchPoint(const APDRangedEnemy& Body, const FPDRangedSituation& S, FVector& OutPoint) const;
	void AimAt(APDRangedEnemyController& AI, const FVector& Point);

	bool bWaiting = false;
	bool bHasSpot = false;
	float Elapsed = 0.0f;
	float WaitRemaining = 0.0f;
	FVector AimPoint = FVector::ZeroVector;
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
};
