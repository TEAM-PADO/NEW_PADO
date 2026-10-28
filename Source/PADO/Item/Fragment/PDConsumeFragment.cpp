#include "PADO/Item/Fragment/PDConsumeFragment.h"

#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Rules/PDCampRules.h"

bool UPDConsumeFragment::Execute(const FPDActionExecutionContext& Context) const
{
	// 면제여도 실행은 성공이다. 실패로 돌려주면 필수 Fragment라 뒤의 발사·투척까지 멈춘다.
	if (PDCampRules::WaivesConsumption(Context.SourceActor))
	{
		return true;
	}

	return Consume(Context);
}
