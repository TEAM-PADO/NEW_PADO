#pragma once
#include "CoreMinimal.h"
#include "PDServiceQuestItem.generated.h"

/** Raw item ID preserves planning rows even before their gameplay definitions exist. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceQuestItem
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Count = 0;
};
