// 포함 기능
// - 같은 위협 쪽으로 동료가 다가가거나(엄폐를 끼고 다가가기·확인하러 가기) 측면으로 도는 동안, 보이지 않는 위협의 추정 위치(또는 그 앞 엄폐물)에 짧게 끊어 쏴서
//   위협이 고개를 내밀지 못하게 한다(사격 지시 Suppress, 사격 능력의 제압 리듬)
// - 쏠 곳은 내가 최근에 직접 본 자리(그 사람이 숨은 곳)다. 직접 본 적이 없으면 오차가 작은 추정 위치일 때만 쏜다
//   (추정 위치는 오차 원 안의 무작위 점이라, 오차가 크면 엉뚱한 방향을 쏜다)
// - 그 자리까지 총알이 닿거나, 맞는 곳이 그 자리 가까이(그 앞 엄폐물)일 때만 쏜다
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

private:
	/** 쏠 곳: 최근에 직접 본 자리, 없으면 오차가 작은 추정 위치. 둘 다 아니면 false. */
	bool GetSuppressPoint(const FPDRangedSituation& S, FVector& OutPoint) const;
	/** 지금 자리에서 Point 쪽으로 쏘면 그 자리나 그 앞 엄폐물에 닿는가. */
	bool CanSuppress(const APDRangedEnemy& Body, const FPDRangedSituation& S, const FVector& Point) const;
	void AimAt(APDRangedEnemyController& AI, const FVector& Point);

	FVector AimPoint = FVector::ZeroVector;
	float Remaining = 0.0f;
	float NoAllySeconds = 0.0f;
};
