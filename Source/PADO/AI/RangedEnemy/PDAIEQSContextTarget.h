#pragma once

#include "CoreMinimal.h"
#include "EnvironmentQuery/EnvQueryContext.h"
#include "PDAIEQSContextTarget.generated.h"

/** [기존 뼈대 참고] 사격 위치 EQS가 Controller의 현재 표적을 기준으로 사용할 때 선택한다. */
UCLASS()
class PADO_API UPDAIEQSContextTarget : public UEnvQueryContext
{
	GENERATED_BODY()
public:
	virtual void ProvideContext(FEnvQueryInstance& QueryInstance, FEnvQueryContextData& ContextData) const override;
};
