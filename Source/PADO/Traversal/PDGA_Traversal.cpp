#include "Traversal/PDGA_Traversal.h"
#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalTypes.h"
#include "Traversal/PDTraversalDefinition.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "NativeGameplayTags.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "TimerManager.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PD_Ability_Traversal, "Ability.Movement.Traversal");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PD_State_Traversing, "State.Traversing");

UPDGA_Traversal::UPDGA_Traversal()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
    FGameplayTagContainer Tags; Tags.AddTag(TAG_PD_Ability_Traversal); SetAssetTags(Tags);
    ActivationOwnedTags.AddTag(TAG_PD_State_Traversing);
    ActivationBlockedTags.AddTag(TAG_PD_State_HandsBlocked);
    ActivationBlockedTags.AddTag(TAG_PD_State_Downed);
    ActivationBlockedTags.AddTag(TAG_PD_State_Dead);
}

void UPDGA_Traversal::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* Info, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* Event)
{
    Super::ActivateAbility(Handle, Info, ActivationInfo, Event);
    bReceivedTargetData = false;
    Traversal = Info->AvatarActor.IsValid() ? Info->AvatarActor->FindComponentByClass<UPDTraversalComponent>() : nullptr;
    UPDTraversalComponent* Component = Traversal.Get();
    UAbilitySystemComponent* ASC = Info->AbilitySystemComponent.Get();
    if (!Component || !ASC || !Component->Definition) { FinishTraversal(true); return; }
    if (Info->IsNetAuthority() && !Info->IsLocallyControlled())
    {
        TargetDataDelegate = ASC->AbilityTargetDataSetDelegate(Handle, ActivationInfo.GetActivationPredictionKey())
            .AddUObject(this, &ThisClass::OnTargetData);
        GetWorld()->GetTimerManager().SetTimer(TargetDataTimeout, this, &ThisClass::OnTargetDataTimeout,
            Component->Definition->RequestTimeout, false);
        ASC->CallReplicatedTargetDataDelegatesIfSet(Handle, ActivationInfo.GetActivationPredictionKey());
        return;
    }
    FPDTraversalState Plan = Component->GetPendingPlan();
    // A local authority already built this plan on the same input call. Re-evaluating the
    // Chooser consumes PoseSearch's pose-reselection history twice for one press.
    // Remote requests still rebuild their geometry and selection in OnTargetData.
    if (!Component->BeginAbility(this, Plan, Info->IsNetAuthority()))
    { Component->RejectRequest(Plan.Sequence); FinishTraversal(true); return; }
    if (!Info->IsNetAuthority())
    {
        FGameplayAbilityTargetDataHandle Data;
        auto* Intent = new FPDTraversalTargetData();
        Intent->Sequence = Plan.Sequence; Intent->Direction = Component->GetPendingDirection(); Data.Add(Intent);
        FScopedPredictionWindow Prediction(ASC, true);
        ASC->CallServerSetReplicatedTargetData(Handle, ActivationInfo.GetActivationPredictionKey(), Data,
            FGameplayTag(), ASC->ScopedPredictionKey);
    }
}

void UPDGA_Traversal::OnTargetData(const FGameplayAbilityTargetDataHandle& Data, FGameplayTag)
{
    if (bReceivedTargetData || !IsActive()) return;
    bReceivedTargetData = true;
    UPDTraversalComponent* Component = Traversal.Get();
    UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
    // Copy before consuming GAS's cached target data.
    FPDTraversalTargetData Intent;
    const bool bValid = Data.Num() == 1 && Data.Get(0)
        && Data.Get(0)->GetScriptStruct() == FPDTraversalTargetData::StaticStruct();
    if (bValid) Intent = *static_cast<const FPDTraversalTargetData*>(Data.Get(0));
    if (ASC) ASC->ConsumeClientReplicatedTargetData(CurrentSpecHandle, CurrentActivationInfo.GetActivationPredictionKey());
    GetWorld()->GetTimerManager().ClearTimer(TargetDataTimeout);
    FPDTraversalState Plan; Plan.Sequence = Intent.Sequence;
    if (!bValid || !Component || !Component->BuildPlan(Intent.Direction, Plan)
        || !Component->BeginAbility(this, Plan, true))
    {
        if (Component && Intent.Sequence > 0) Component->RejectRequest(Intent.Sequence);
        FinishTraversal(true);
    }
}

void UPDGA_Traversal::OnTargetDataTimeout() { FinishTraversal(true); }
void UPDGA_Traversal::FinishTraversal(bool bCancelled)
{
    if (IsActive()) EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo,
        CurrentActorInfo && CurrentActorInfo->IsNetAuthority(), bCancelled);
}
void UPDGA_Traversal::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicate, bool bCancelled)
{
    if (UAbilitySystemComponent* ASC = Info ? Info->AbilitySystemComponent.Get() : nullptr)
        ASC->AbilityTargetDataSetDelegate(Handle, ActivationInfo.GetActivationPredictionKey()).Remove(TargetDataDelegate);
    TargetDataDelegate.Reset();
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(TargetDataTimeout);
    if (UPDTraversalComponent* Component = Traversal.Get()) Component->EndAbility(this, bCancelled);
    Super::EndAbility(Handle, Info, ActivationInfo, bReplicate, bCancelled);
}
