#pragma once
#include "CoreMinimal.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayEffectTypes.h"
#include "PDEquipmentGrant.generated.h"

class UPDItemDefinition;

USTRUCT()
struct FPDEquipmentGrant
{
	GENERATED_BODY()
	UPROPERTY() FGuid InstanceId;
	UPROPERTY() TObjectPtr<UPDItemDefinition> Definition;
	TArray<FGameplayAbilitySpecHandle> Abilities;
	TArray<FActiveGameplayEffectHandle> Effects;
};
