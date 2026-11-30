// 포함 기능
// - 보이던 위협이 방금 사라졌을 때: 쫓아가지 않고 사라진 자리를 겨눈 채 기다린다
// - 그 자리로 다시 나오면 사격 능력이 짧은 반응으로 바로 쏜다(피킹 대응)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "PDRangedTactic_HoldAngle.generated.h"

UCLASS(meta=(DisplayName="Hold Angle"))
class PADO_API UPDRangedTactic_HoldAngle : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_HoldAngle();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 방금 사라졌을 때의 점수. MaxSinceSeen까지 줄어든다. */
	UPROPERTY(EditAnywhere, Category="Hold Angle", meta=(ClampMin="0", ClampMax="1"))
	float FreshScore = 0.72f;
	UPROPERTY(EditAnywhere, Category="Hold Angle", meta=(ClampMin="0.5", Units="s"))
	float MaxSinceSeen = 10.0f;
	/** 겨누고 기다리는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Hold Angle", meta=(Units="s"))
	FVector2D HoldSeconds = FVector2D(2.5, 6.0);
	UPROPERTY(EditAnywhere, Category="Hold Angle", meta=(ClampMin="0", ClampMax="1"))
	float CrouchChance = 0.4f;

private:
	float Remaining = 0.0f;
};
