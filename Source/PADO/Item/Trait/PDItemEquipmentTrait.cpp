#include "PADO/Item/Trait/PDItemEquipmentTrait.h"
#include "Abilities/GameplayAbility.h"
#include "PADO/AbilitySystem/Ability/PDGA_Base.h"
#include "PADO/AbilitySystem/Effect/PDGE_EquipmentStats.h"

bool UPDItemEquipmentTrait::Validate(FString& OutError) const
{
	OutError.Reset();
	if (SlotType == EPDEquipmentType::None || uint8(SlotType) > uint8(EPDEquipmentType::Backpack))
	{
		OutError = TEXT("Equipment requires a valid slot category.");
		return false;
	}
	for (const FPDEquipmentStatModifier& Modifier : StatModifiers)
	{
		if (!UPDGE_EquipmentStats::GetSupportedAttributes().Contains(Modifier.Attribute) ||
			!FMath::IsFinite(Modifier.Magnitude) ||
			(Modifier.Operation != EGameplayModOp::Additive && Modifier.Operation != EGameplayModOp::Multiplicitive) ||
			(Modifier.Operation == EGameplayModOp::Multiplicitive && Modifier.Magnitude <= 0.0f))
		{
			OutError = TEXT("Equipment stat requires a supported attribute and a finite additive or positive multiplicative value.");
			return false;
		}
	}
	for (const FPDGameplayEffectRecipeStruct& Recipe : EquippedEffects)
	{
		if (!Recipe.Validate(OutError)) return false;
		const UGameplayEffect* Effect = Recipe.EffectClass->GetDefaultObject<UGameplayEffect>();
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const bool bNonStacking = Effect->StackingType == EGameplayEffectStackingType::None;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		if (Effect->DurationPolicy != EGameplayEffectDurationType::Infinite || !bNonStacking)
		{
			OutError = TEXT("Equipped effects must be Infinite and non-stacking so each item owns its effect.");
			return false;
		}
	}
	TSet<UClass*> SeenAbilities;
	for (TSubclassOf<UGameplayAbility> Ability : PassiveAbilities)
	{
		if (!Ability || Ability->HasAnyClassFlags(CLASS_Abstract) || SeenAbilities.Contains(Ability) ||
			Ability->IsChildOf(UPDGA_Base::StaticClass()) ||
			Ability->GetDefaultObject<UGameplayAbility>()->GetNetExecutionPolicy() != EGameplayAbilityNetExecutionPolicy::ServerOnly ||
			Ability->GetDefaultObject<UGameplayAbility>()->GetInstancingPolicy() == EGameplayAbilityInstancingPolicy::NonInstanced)
		{
			OutError = TEXT("Equipment passives require unique concrete ServerOnly GameplayAbilities, not hand Action abilities that require an Action Definition.");
			return false;
		}
		SeenAbilities.Add(Ability);
	}
	return true;
}
