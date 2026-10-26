#include "PADO/AbilitySystem/Effect/PDGE_ResearchStats.h"

#include "PADO/Character/PDResearchComponent.h"

UPDGE_ResearchStats::UPDGE_ResearchStats()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	for (const FPDResearchEffect& Effect : UPDResearchComponent::GetEffects())
	{
		if (Effect.Target != EPDResearchTarget::Attribute)
		{
			continue;
		}
		FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = Effect.Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat Magnitude;
		Magnitude.DataTag = Effect.MagnitudeTag;
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
	}
}
