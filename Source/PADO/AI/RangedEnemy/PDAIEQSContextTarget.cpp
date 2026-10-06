#include "PDAIEQSContextTarget.h"
#include "PDRangedEnemyController.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Actor.h"

void UPDAIEQSContextTarget::ProvideContext(FEnvQueryInstance& QueryInstance, FEnvQueryContextData& ContextData) const
{
	if (const APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(QueryInstance.Owner))
	{
		if (IsValid(Controller->GetCurrentTarget()))
		{
			UEnvQueryItemType_Actor::SetContextHelper(ContextData, Controller->GetCurrentTarget());
		}
	}
}
