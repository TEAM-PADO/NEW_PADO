#include "PADO/AbilitySystem/Ability/PDGA_Revive.h"

#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

UPDGA_Revive::UPDGA_Revive()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
    FGameplayTagContainer Tags;
    Tags.AddTag(TAG_PD_Ability_Action);
    Tags.AddTag(TAG_PD_Ability_Action_Timed);
    SetAssetTags(Tags);
    ActivationBlockedTags.AddTag(TAG_PD_State_HandsBlocked);
    ActivationBlockedTags.AddTag(TAG_PD_State_TimedAction);
}

bool UPDGA_Revive::CanBeCanceled() const
{
    return !bCompleting && Super::CanBeCanceled();
}

void UPDGA_Revive::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
    bCompleting = false;
    APDCharacterBase* Source = Cast<APDCharacterBase>(GetAvatarActorFromActorInfo());
    SourceHealth = Source ? Source->GetHealthComponent() : nullptr;
    APDCharacterBase* Target = SourceHealth.IsValid()
        ? SourceHealth->PendingReviveTarget.Get() : nullptr;
    TargetHealth = Target ? Target->GetHealthComponent() : nullptr;
    UPDAbilitySystemComponent* ASC = Cast<UPDAbilitySystemComponent>(
        GetAbilitySystemComponentFromActorInfo());
    if (!ActorInfo || !ActorInfo->IsNetAuthority() || !ASC ||
        !SourceHealth.IsValid() || !SourceHealth->CanReviveTarget(Target) ||
        !TargetHealth.IsValid() || !TargetHealth->BeginBeingRevived(Source))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }
    SourceHealth->ReviveTarget = Target;
    Source->ForceNetUpdate();
    TimedStateHandle = ASC->BeginTimedActionState(SourceHealth->ReviveDuration);
    if (!TimedStateHandle.IsValid())
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }
    GetWorld()->GetTimerManager().SetTimer(CheckTimer, this,
        &UPDGA_Revive::CheckConditions, 0.05f, true);
    GetWorld()->GetTimerManager().SetTimer(CompleteTimer, this,
        &UPDGA_Revive::CompleteRevive, SourceHealth->ReviveDuration, false);
}

bool UPDGA_Revive::CanContinue() const
{
    const APDCharacterBase* Source = SourceHealth.IsValid()
        ? Cast<APDCharacterBase>(SourceHealth->GetOwner()) : nullptr;
    const APDCharacterBase* Target = TargetHealth.IsValid()
        ? Cast<APDCharacterBase>(TargetHealth->GetOwner()) : nullptr;
    return Source && Target && !Source->IsActorBeingDestroyed() && !Target->IsActorBeingDestroyed() &&
        TargetHealth->LifeState.Reviver == Source && SourceHealth->CanReviveTarget(Target);
}

void UPDGA_Revive::CheckConditions()
{
    if (IsActive() && !CanContinue())
    {
        EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(),
            GetCurrentActivationInfo(), true, true);
    }
}

void UPDGA_Revive::CompleteRevive()
{
    if (!IsActive()) return;
    if (!CanContinue())
    {
        CheckConditions();
        return;
    }
    bCompleting = true;
    const bool bRevived = TargetHealth->Revive();
    EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(),
        GetCurrentActivationInfo(), true, !bRevived);
}

void UPDGA_Revive::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateEndAbility, bool bWasCancelled)
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(CheckTimer);
        World->GetTimerManager().ClearTimer(CompleteTimer);
    }
    if (TargetHealth.IsValid())
    {
        TargetHealth->EndBeingRevived(SourceHealth.IsValid()
            ? Cast<APDCharacterBase>(SourceHealth->GetOwner()) : nullptr);
    }
    if (SourceHealth.IsValid())
    {
        SourceHealth->ReviveTarget = nullptr;
        SourceHealth->GetOwner()->ForceNetUpdate();
    }
    if (UPDAbilitySystemComponent* ASC = ActorInfo
        ? Cast<UPDAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get()) : nullptr)
    {
        ASC->EndTimedActionState(TimedStateHandle);
    }
    SourceHealth.Reset();
    TargetHealth.Reset();
    bCompleting = false;
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
