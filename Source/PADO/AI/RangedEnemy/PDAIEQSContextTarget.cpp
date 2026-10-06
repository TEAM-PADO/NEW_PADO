#include "PDAIEQSContextTarget.h"
#include "PDRangedEnemyController.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Actor.h"

void UPDAIEQSContextTarget::ProvideContext(FEnvQueryInstance& QueryInstance, FEnvQueryContextData& ContextData) const
{
	if (const APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(QueryInstance.Owner))
	{
		// [수정 이유] 사격 위치 탐색에서 표적이 없으면 Controller를 가짜 표적으로 반환하지 않는다.
		if (IsValid(Controller->GetCurrentTarget()))
		{
			UEnvQueryItemType_Actor::SetContextHelper(ContextData, Controller->GetCurrentTarget());
		}
	}
}
