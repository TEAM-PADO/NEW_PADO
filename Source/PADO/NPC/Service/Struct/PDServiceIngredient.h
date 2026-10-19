#pragma once
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PDServiceIngredient.generated.h"
USTRUCT(BlueprintType)
struct PADO_API FPDServiceIngredient
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FGameplayTag ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Count = 0;
};
