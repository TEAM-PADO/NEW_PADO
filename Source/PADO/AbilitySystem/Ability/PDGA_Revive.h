#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "ActiveGameplayEffectHandle.h"
#include "PDGA_Revive.generated.h"

class UAnimMontage;
class UPDHealthComponent;

/** 기본 상호작용을 유지하는 동안 서버에서 진행하는 동료 소생. */
UCLASS()
class PADO_API UPDGA_Revive : public UGameplayAbility
{
    GENERATED_BODY()
public:
    UPDGA_Revive();

    /**
     * 소생하는 동안 소생하는 사람이 트는 전신 동작이다. 소생 시간에 맞춰 늘이거나 줄여 한 번 튼다.
     * 기본값은 무릎 꿇고 손 뻗기(AM_Revive_Kneel_Reach, 2026-12-07)다. 비우면 동작 없이 진행한다.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Revive|Animation")
    TObjectPtr<UAnimMontage> ReviveMontage;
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
    /** 소생 동작의 캐릭터 애니메이션 토큰이다. 0이면 틀지 않았다. */
    int32 ReviveMontageToken = 0;
};
