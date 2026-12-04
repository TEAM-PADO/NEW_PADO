// 포함 기능
// - 주 위협이 보이지 않고 잠시 조용하면(아무도 쏘지 않음), 기억하는 다른 위협 쪽으로 몸을 돌려 확인한다(쏘지 않는 상대도)
// - 숨은 주 위협만 하염없이 바라보지 않게 한다. 보이면 교전하고(주 위협 점수가 정한다), 못 찾으면 다시 원래 위협을 경계한다
// - 조용해진 뒤 확인하기까지의 시간은 매번 무작위이고, 점수도 서서히 올라 겨누기·엄폐 사격·다가가기와 무작위로 갈린다
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTactic_LookAtThreat.h"
#include "PDRangedTactic_CheckOther.generated.h"

UCLASS(meta=(DisplayName="Check Other Threat"))
class PADO_API UPDRangedTactic_CheckOther : public UPDRangedTactic_LookAtThreat
{
	GENERATED_BODY()
public:
	UPDRangedTactic_CheckOther();

	/** 상황과 이번에 뽑은 대기 시간으로 낸 점수. */
	float EvaluateScore(const FPDRangedSituation& S, float QuietDelay) const;

	/** 주 위협이 안 보이고 조용해진 뒤 확인하기까지의 시간(최소~최대). 주 위협을 놓칠 때마다 새로 뽑는다. */
	UPROPERTY(EditAnywhere, Category="Check Other", meta=(Units="s"))
	FVector2D QuietSeconds = FVector2D(1.5, 4.0);
	/** 대기 시간이 지난 뒤 점수가 MinScore에서 MaxScore까지 오르는 시간. */
	UPROPERTY(EditAnywhere, Category="Check Other", meta=(ClampMin="0.1", Units="s"))
	float ScoreRampSeconds = 3.0f;
	UPROPERTY(EditAnywhere, Category="Check Other", meta=(ClampMin="0", ClampMax="1"))
	float MinScore = 0.6f;
	/** 사라진 자리 겨누기(0.72)·엄폐 사격(0.62~0.89)과 무작위로 갈리는 범위다. */
	UPROPERTY(EditAnywhere, Category="Check Other", meta=(ClampMin="0", ClampMax="1"))
	float MaxScore = 0.88f;
	/** 다른 위협의 신뢰도가 이보다 낮으면 확인하지 않는다. */
	UPROPERTY(EditAnywhere, Category="Check Other", meta=(ClampMin="0", ClampMax="1"))
	float MinConfidence = 0.25f;

protected:
	virtual AActor* ChooseTarget(const UPDAIUtilityBrainComponent& Brain, FVector& OutLocation, float& OutScore) const override;

private:
	/** 이번에 뽑은 대기 시간과 그 기준 위협. 주 위협이 보이거나 바뀌면 다시 뽑는다. */
	mutable TWeakObjectPtr<AActor> DelayThreat;
	mutable float QuietDelay = 0.0f;
};
