#pragma once

#include "PADO/AI/RangedEnemy/PDAIRangedAttackAbility.h"
#include "PDRaiderRifleAbility.generated.h"

UCLASS()
class PADO_API UPDRaiderRifleAbility : public UPDAIRangedAttackAbility
{
	GENERATED_BODY()

public:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};
