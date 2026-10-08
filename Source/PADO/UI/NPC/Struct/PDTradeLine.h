#pragma once

#include "CoreMinimal.h"
#include "PDTradeLine.generated.h"

USTRUCT(BlueprintType)
struct PADO_API FPDTradeLine
{
	GENERATED_BODY()

	/** Buy: offer ID. Sell: owned stack ID; never identify ownership by item type alone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName EntryId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "1")) int32 Quantity = 1;
};
