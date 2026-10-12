#pragma once
#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "PDGA_Traversal.generated.h"
class UPDTraversalComponent;

/** Locally predicted intent; the authority repeats geometry and Chooser evaluation. */
UCLASS()
class PADO_API UPDGA_Traversal : public UGameplayAbility
{
    GENERATED_BODY()
public:
    UPDGA_Traversal();
    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
    virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
    void FinishTraversal(bool bCancelled);
private:
    TWeakObjectPtr<UPDTraversalComponent> Traversal;
    FDelegateHandle TargetDataDelegate;
    FTimerHandle TargetDataTimeout;
    bool bReceivedTargetData = false;
    void OnTargetData(const FGameplayAbilityTargetDataHandle& Data, FGameplayTag ApplicationTag);
    void OnTargetDataTimeout();
};
