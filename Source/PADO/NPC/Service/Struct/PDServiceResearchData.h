#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "PDServiceResearchData.generated.h"

USTRUCT(BlueprintType)
struct PADO_API FPDServiceResearchData : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TitleKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName UnitKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bPercent = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<float> Values;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<int32> Costs;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CostItemId;
};
