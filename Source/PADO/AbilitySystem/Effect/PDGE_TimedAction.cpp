#include "PADO/AbilitySystem/Effect/PDGE_TimedAction.h"

#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

UPDGE_TimedAction::UPDGE_TimedAction()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;

	FSetByCallerFloat ActionDuration;
	ActionDuration.DataTag = TAG_PD_Data_TimedAction_Duration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(ActionDuration);

	// 다른 배율(과적·감속)과 실제로 곱해지게 Compound를 쓴다.
	FGameplayModifierInfo& SpeedModifier = Modifiers.AddDefaulted_GetRef();
	SpeedModifier.Attribute = UPDMovementAttributeSet::GetMoveSpeedAttribute();
	SpeedModifier.ModifierOp = EGameplayModOp::MultiplyCompound;
	FSetByCallerFloat SpeedMultiplier;
	SpeedMultiplier.DataTag = TAG_PD_Data_MoveSpeed_Multiplier;
	SpeedModifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SpeedMultiplier);
}
