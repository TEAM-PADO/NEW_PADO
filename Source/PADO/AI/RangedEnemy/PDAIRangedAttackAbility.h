#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "PDAIRangedAttackAbility.generated.h"

class APDWorldItemActor;
class UPDHeldItemComponent;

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
	void HandleLocalShotFired(APDWorldItemActor* Item);

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float PreparationSeconds = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float ShotIntervalSeconds = 2.0f;

	FTimerHandle AttackTimer;
	TWeakObjectPtr<UPDHeldItemComponent> ShotHeldItems;
	FDelegateHandle ShotFiredHandle;
};
