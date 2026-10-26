#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Net/UnrealNetwork.h"
void UPDCombatAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, AttackPower, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, HeadArmorGrade, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, BodyArmorGrade, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, GunDamageBonus, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, HealAmountBonus, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, HealTimeReduction, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, ReloadTimeReduction, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDCombatAttributeSet, RunNoiseRadiusReduction, COND_None, REPNOTIFY_Always);
}
void UPDCombatAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& Value)
{
	Super::PreAttributeChange(Attribute, Value);
	Value = FMath::Max(0.0f, Value);
}
void UPDCombatAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& Value) const
{
	Super::PreAttributeBaseChange(Attribute, Value);
	Value = FMath::Max(0.0f, Value);
}
void UPDCombatAttributeSet::OnRep_AttackPower(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, AttackPower, OldValue);
}
void UPDCombatAttributeSet::OnRep_HeadArmorGrade(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, HeadArmorGrade, OldValue);
}
void UPDCombatAttributeSet::OnRep_BodyArmorGrade(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, BodyArmorGrade, OldValue);
}
void UPDCombatAttributeSet::OnRep_GunDamageBonus(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, GunDamageBonus, OldValue);
}

void UPDCombatAttributeSet::OnRep_HealAmountBonus(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, HealAmountBonus, OldValue);
}

void UPDCombatAttributeSet::OnRep_HealTimeReduction(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, HealTimeReduction, OldValue);
}

void UPDCombatAttributeSet::OnRep_ReloadTimeReduction(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, ReloadTimeReduction, OldValue);
}

void UPDCombatAttributeSet::OnRep_RunNoiseRadiusReduction(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDCombatAttributeSet, RunNoiseRadiusReduction, OldValue);
}
