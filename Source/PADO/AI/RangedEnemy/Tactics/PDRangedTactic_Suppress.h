// 포함 기능
// - 같은 위협 쪽으로 동료가 다가가거나(엄폐를 끼고 다가가기·확인하러 가기) 측면으로 도는 동안, 보이지 않는 위협의 추정 위치(또는 그 앞 엄폐물)에 짧게 끊어 쏴서
//   위협이 고개를 내밀지 못하게 한다(사격 지시 Suppress, 사격 능력의 제압 리듬)
// - 쏠 곳은 내가 최근에 직접 본 자리(그 사람이 숨은 곳)다. 직접 본 적이 없으면 오차가 작은 추정 위치일 때만 쏜다
//   (추정 위치는 오차 원 안의 무작위 점이라, 오차가 크면 엉뚱한 방향을 쏜다)
// - 그 자리까지 총알이 닿거나, 맞는 곳이 그 자리 가까이(그 앞 엄폐물)일 때만 쏜다
// - 사선 가까이 아군이 있으면 쏘지 않는다(사격 능력이 방아쇠 직전에도 본다). 잠깐 지나가는 아군은 기다리고, 계속 막히면
//   총알이 그 자리에 닿고 사선에 아군이 없는 가까운 자리로 옮겨 이어서 쏜다. 그런 자리가 없으면 그만둔다
// - 동료의 이동이 끝나거나 정한 시간이 지나면 끝낸다. 위협이 보이면 교전이 이어받는다
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "PDRangedTactic_Suppress.generated.h"

UCLASS(meta=(DisplayName="Suppress"))
class PADO_API UPDRangedTactic_Suppress : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Suppress();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 경계(0.75)·사라진 자리 겨누기보다 높고, 맞고 있을 때의 사선에서 벗어나기(0.85~1.0)·엄폐 사격(0.9 안팎)보다는 낮다. */
	UPROPERTY(EditAnywhere, Category="Suppress", meta=(ClampMin="0", ClampMax="1"))
	float BaseScore = 0.8f;
	/** 내가 직접 본 지(또는 정보를 받은 지) 이보다 오래됐으면 쏘지 않는다. */
	UPROPERTY(EditAnywhere, Category="Suppress", meta=(ClampMin="0", Units="s"))
	float FreshInfoSeconds = 10.0f;
	/** 직접 본 적이 없을 때, 추정 위치의 오차가 이보다 크면 쏘지 않는다. */
	UPROPERTY(EditAnywhere, Category="Suppress", meta=(ClampMin="0", Units="cm"))
	float MaxEstimateError = 500.0f;
	/** 총알이 추정 위치까지 닿지 않아도, 맞는 곳이 추정 위치에서 이 거리 안이면(그 앞 엄폐물) 쏜다. */
	UPROPERTY(EditAnywhere, Category="Suppress", meta=(ClampMin="0", Units="cm"))
	float CoverHitRadius = 300.0f;
	/** 한 번에 쏘는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Suppress", meta=(Units="s"))
	FVector2D SuppressSeconds = FVector2D(2.5, 5.0);
	/** 동료가 이 시간 넘게 다가가지 않으면 끝낸다. */
	UPROPERTY(EditAnywhere, Category="Suppress", meta=(ClampMin="0", Units="s"))
	float NoAllyToleranceSeconds = 0.6f;
	/** 사선이 이 시간 넘게 아군에 막히면 자리를 옮긴다(잠깐 지나가는 아군은 기다린다). */
	UPROPERTY(EditAnywhere, Category="Suppress|Ally Line", meta=(ClampMin="0", Units="s"))
	float AllyBlockWaitSeconds = 0.3f;
	/** 각이 나오는 자리를 찾는 거리(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Suppress|Ally Line", meta=(Units="cm"))
	FVector2D RepositionDistance = FVector2D(150.0, 700.0);
	/** 한 번 제압 사격하는 동안 자리를 옮기는 최대 횟수. */
	UPROPERTY(EditAnywhere, Category="Suppress|Ally Line", meta=(ClampMin="0"))
	int32 MaxRepositions = 2;
	/** 자리를 옮기는 데 이 시간이 넘으면 그 자리에서 다시 본다. */
	UPROPERTY(EditAnywhere, Category="Suppress|Ally Line", meta=(ClampMin="0", Units="s"))
	float RepositionTimeoutSeconds = 4.0f;

private:
	/** 지금 자리에서 쏠 곳으로의 사선. */
	enum class ELine : uint8
	{
		/** 총알이 그 자리(또는 그 앞 엄폐물)에 닿고 사선에 아군이 없다. */
		Clear,
		/** 총알은 닿지만 사선 가까이 아군이 있다. 각이 나오는 자리로 옮기면 쏠 수 있다. */
		AllyInLine,
		/** 벽 등에 막혀 그 자리에 닿지 않는다. */
		Blocked,
	};

	/** 쏠 곳: 최근에 직접 본 자리, 없으면 오차가 작은 추정 위치. 둘 다 아니면 false. */
	bool GetSuppressPoint(const FPDRangedSituation& S, FVector& OutPoint) const;
	ELine CheckLine(const APDRangedEnemy& Body, const FPDRangedSituation& S, const FVector& Point) const;
	void AimAt(APDRangedEnemyController& AI, const FVector& Point);
	/** 총알이 AimPoint에 닿고 사선에 아군이 없는 가까운 자리로 옮긴다. 그런 자리가 없으면 false. */
	bool StartReposition(APDRangedEnemyController& AI, APDRangedEnemy& Body, const FPDRangedSituation& S);

	FVector AimPoint = FVector::ZeroVector;
	float Remaining = 0.0f;
	float NoAllySeconds = 0.0f;
	float AllyBlockedSeconds = 0.0f;
	float MoveSeconds = 0.0f;
	int32 Repositions = 0;
	bool bMoving = false;
	bool bGiveUp = false;
	FAIRequestID MoveId;
};
