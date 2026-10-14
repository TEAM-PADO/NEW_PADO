#pragma once
#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemContainerTrait.generated.h"

/** A worn container opens a separate inventory section. Contents belong to the equipped slot. */
UCLASS(meta = (DisplayName = "Worn Container"))
class PADO_API UPDItemContainerTrait : public UPDItemTrait
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Container", meta = (ClampMin = "1", ClampMax = "256"))
	int32 SlotCapacity = 12;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Container", meta = (ClampMin = "0.0", Units = "kg"))
	float AdditionalMaxWeight = 0.0f;
	virtual bool Validate(FString& OutError) const override
	{
		OutError.Reset();
		if (SlotCapacity < 1 || SlotCapacity > 256 || !FMath::IsFinite(AdditionalMaxWeight) || AdditionalMaxWeight < 0.0f)
		{
			OutError = TEXT("Worn container requires 1..256 slots and a finite nonnegative weight bonus.");
			return false;
		}
		return true;
	}
};
