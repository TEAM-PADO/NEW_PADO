#include "PADO/AbilitySystem/Effect/PDGE_Heal.h"

#include "AbilitySystemComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

UPDGE_Heal::UPDGE_Heal()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayModifierInfo& HealModifier = Modifiers.AddDefaulted_GetRef();
	HealModifier.Attribute = UPDHealthAttributeSet::GetHealthAttribute();
	HealModifier.ModifierOp = EGameplayModOp::Additive;

	FSetByCallerFloat HealAmount;
	HealAmount.DataTag = TAG_PD_Data_Heal;
	HealModifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(HealAmount);
}

bool UPDGE_Heal::ApplyHeal(
	UAbilitySystemComponent& Source,
	UAbilitySystemComponent& Target,
	float Amount,
	AActor* EffectCauser)
{
	const AActor* SourceOwner = Source.GetOwnerActor();
	if (Amount <= 0.0f || !SourceOwner || !SourceOwner->HasAuthority())
	{
		return false;
	}

	// 피해와 같은 Effect Context 규칙이다(GASItemActionSystem.md).
	FGameplayEffectContextHandle EffectContext = Source.MakeEffectContext();
	EffectContext.AddInstigator(Source.GetOwnerActor(), EffectCauser);

	const FGameplayEffectSpecHandle Spec =
		Source.MakeOutgoingSpec(StaticClass(), 1.0f, EffectContext);
	if (!Spec.IsValid())
	{
		return false;
	}

	Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Heal, Amount);
	const FActiveGameplayEffectHandle Handle = &Source == &Target
		? Source.ApplyGameplayEffectSpecToSelf(*Spec.Data.Get())
		: Source.ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), &Target);
	return Handle.WasSuccessfullyApplied();
}
