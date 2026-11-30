#include "PDAIEQSContextTarget.h"
#include "PDRangedEnemyController.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Actor.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Point.h"

void UPDAIEQSContextTarget::ProvideContext(FEnvQueryInstance& QueryInstance, FEnvQueryContextData& ContextData) const
{
	const APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(QueryInstance.Owner);
	if (!Controller) return;
	// 보이는 위협은 액터로, 보이지 않는 위협은 원거리 적이 아는 추정 위치로 준다.
	if (IsValid(Controller->GetCurrentTarget()))
	{
		UEnvQueryItemType_Actor::SetContextHelper(ContextData, Controller->GetCurrentTarget());
		return;
	}
	if (Controller->GetSituation().bHasThreat)
	{
		UEnvQueryItemType_Point::SetContextHelper(ContextData, Controller->GetSituation().ThreatLocation);
	}
}
