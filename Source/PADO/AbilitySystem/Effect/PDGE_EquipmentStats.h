#pragma once
#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "PDGE_EquipmentStats.generated.h"

/**
 * A single aggregate effect: additive entries sum, multiplicative entries multiply before GAS.
 * Each supported attribute and operation has its own SetByCaller tag, so equipment changes update the
 * applied effect in place instead of replacing it.
 */
UCLASS()
class PADO_API UPDGE_EquipmentStats : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UPDGE_EquipmentStats();
	static const TArray<FGameplayAttribute>& GetSupportedAttributes();
	/** Invalid for an attribute or operation this effect does not carry. */
	static FGameplayTag GetMagnitudeTag(const FGameplayAttribute& Attribute, EGameplayModOp::Type Operation);
};
