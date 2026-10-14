#pragma once
#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayEffect.h"
#include "PDEquipmentTestTypes.generated.h"

UCLASS(NotBlueprintable, HideDropdown)
class UPDEquipmentTestPassive : public UGameplayAbility
{
	GENERATED_BODY()
public:
	UPDEquipmentTestPassive();
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

UCLASS(NotBlueprintable, HideDropdown)
class UPDEquipmentTestEffect : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UPDEquipmentTestEffect();
};
