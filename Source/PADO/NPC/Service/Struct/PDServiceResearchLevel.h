#pragma once
#include "CoreMinimal.h"
#include "PDServiceResearchLevel.generated.h"
USTRUCT(BlueprintType)
struct PADO_API FPDServiceResearchLevel
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName ResearchId;
	UPROPERTY(BlueprintReadOnly) int32 Level = 0;
};
