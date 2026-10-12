#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "ActiveGameplayEffectHandle.h"
#include "PDGA_Revive.generated.h"

class UPDHealthComponent;

/** 기본 상호작용을 유지하는 동안 서버에서 진행하는 동료 소생. */
UCLASS()
class PADO_API UPDGA_Revive : public UGameplayAbility
{
    GENERATED_BODY()
public:
    UPDGA_Revive();
    virtual bool CanBeCanceled() const override;
protected:
    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData) override;
    virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        bool bReplicateEndAbility, bool bWasCancelled) override;
private:
    bool CanContinue() const;
    void CheckConditions();
    void CompleteRevive();
    TWeakObjectPtr<UPDHealthComponent> SourceHealth;
    TWeakObjectPtr<UPDHealthComponent> TargetHealth;
    FActiveGameplayEffectHandle TimedStateHandle;
    FTimerHandle CheckTimer;
    FTimerHandle CompleteTimer;
    bool bCompleting = false;
};
