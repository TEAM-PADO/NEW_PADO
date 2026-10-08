#include "PADO/AbilitySystem/Effect/PDGE_TimedAction.h"

#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

UPDGE_TimedAction::UPDGE_TimedAction()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;

	FSetByCallerFloat ActionDuration;
	ActionDuration.DataTag = TAG_PD_Data_TimedAction_Duration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(ActionDuration);
}
