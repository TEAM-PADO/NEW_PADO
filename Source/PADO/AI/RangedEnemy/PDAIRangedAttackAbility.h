#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayTagContainer.h"
#include "PDAIRangedAttackAbility.generated.h"

class UGameplayEffect;

UCLASS()
class PADO_API UPDAIRangedAttackAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UPDAIRangedAttackAbility();
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	void BeginPreparation();
	void FireOnce();
	void CancelForLostTarget();

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float PreparationSeconds = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float ShotIntervalSeconds = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Combat", meta=(ClampMin="0.0"))
	float ShotDamage = 20.0f;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Combat", meta=(ClampMin="1.0"))
	float MaxRange = 10000.0f;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Combat")
	TSubclassOf<UGameplayEffect> DamageEffectClass;

	/** 실제 PADO 피해 GE에서 사용하는 SetByCaller 태그로 교체한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Combat")
	FGameplayTag DamageMagnitudeTag;

	FTimerHandle AttackTimer;
};
