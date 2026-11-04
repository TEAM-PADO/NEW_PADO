#include "PDAIEQSContextTarget.h"
#include "PDRangedEnemyController.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Actor.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Point.h"

void UPDAIEQSContextTarget::ProvideContext(FEnvQueryInstance& QueryInstance, FEnvQueryContextData& ContextData) const
{
	if (const APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(QueryInstance.Owner))
	{
		FVector HitThreat;
		if (Controller->GetHitCoverQueryThreat(QueryInstance.QueryID, HitThreat))
		{
			UEnvQueryItemType_Point::SetContextHelper(ContextData, HitThreat);
			return;
		}
		if (IsValid(Controller->GetCurrentTarget()))
		{
			UEnvQueryItemType_Actor::SetContextHelper(ContextData, Controller->GetCurrentTarget());
		}
	}
}
