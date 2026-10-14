#pragma once
#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "PDGE_EquipmentStats.generated.h"

/** A single aggregate effect: additive entries sum, multiplicative entries multiply before GAS. */
UCLASS()
class PADO_API UPDGE_EquipmentStats : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UPDGE_EquipmentStats();
	static const TArray<FGameplayAttribute>& GetSupportedAttributes();
	static FName MakeMagnitudeName(const FGameplayAttribute& Attribute, EGameplayModOp::Type Operation);
};
