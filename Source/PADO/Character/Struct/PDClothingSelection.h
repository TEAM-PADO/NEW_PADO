#pragma once

#include "CoreMinimal.h"
#include "PDClothingSelection.generated.h"

USTRUCT(BlueprintType)
struct PADO_API FPDClothingSelection
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FName Upper;
	UPROPERTY(BlueprintReadOnly) FName Lower;
	UPROPERTY(BlueprintReadOnly) FName Mask;
	UPROPERTY(BlueprintReadOnly) FName Gloves;

	bool operator==(const FPDClothingSelection& Other) const = default;
};
