#pragma once

#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PDConsumeFragment.generated.h"

/**
 * 사용 비용(탄약·물품)을 치르는 Fragment의 부모다.
 *
 * 확인(CanActivateWithPredictedState, CanExecute)은 언제나 그대로 하고, 비용을 면제받는
 * 사용자(캠프)이면 차감만 건너뛴다. 비용을 치르는 Fragment는 이 부모를 쓰고 Consume을 구현한다.
 */
UCLASS(Abstract)
class PADO_API UPDConsumeFragment : public UPDActionFragment
{
	GENERATED_BODY()

public:
	virtual bool Execute(const FPDActionExecutionContext& Context) const override final;

protected:
	/** 비용을 실제로 치른다. 면제가 아닐 때만 불린다. */
	virtual bool Consume(const FPDActionExecutionContext& Context) const
		PURE_VIRTUAL(UPDConsumeFragment::Consume, return false;);
};
