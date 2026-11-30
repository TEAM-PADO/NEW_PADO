// 포함 기능
// - 위협이 있다는 건 알지만 지금 할 만한 다른 행동이 없을 때(다른 후보가 쿨다운 중이거나 조건이 안 맞을 때)의 기본 행동
// - 그 자리에서 추정 위치를 보며 총을 들고 지킨다. 나타나면 사격 능력이 짧은 반응으로 쏜다
// 점수가 낮아 다른 후보가 하나라도 맞으면 그쪽을 고른다. 판단이 아무것도 하지 않는 공백을 막는다.
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "PDRangedTactic_Guard.generated.h"

UCLASS(meta=(DisplayName="Guard"))
class PADO_API UPDRangedTactic_Guard : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Guard();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	UPROPERTY(EditAnywhere, Category="Guard", meta=(ClampMin="0", ClampMax="1"))
	float BaseScore = 0.15f;

private:
	FVector LookPoint = FVector::ZeroVector;
};
