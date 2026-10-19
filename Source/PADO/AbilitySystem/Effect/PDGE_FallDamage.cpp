#include "PADO/AbilitySystem/Effect/PDGE_FallDamage.h"

#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

UPDGE_FallDamage::UPDGE_FallDamage()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayModifierInfo& DamageModifier = Modifiers.AddDefaulted_GetRef();
	DamageModifier.Attribute = UPDHealthAttributeSet::GetDamageAttribute();
	DamageModifier.ModifierOp = EGameplayModOp::Additive;

	FSetByCallerFloat DamageAmount;
	DamageAmount.DataTag = TAG_PD_Data_Damage;
	DamageModifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(DamageAmount);
}
