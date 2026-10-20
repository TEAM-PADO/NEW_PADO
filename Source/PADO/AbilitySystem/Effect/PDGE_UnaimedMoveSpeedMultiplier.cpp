#include "PADO/AbilitySystem/Effect/PDGE_UnaimedMoveSpeedMultiplier.h"

#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

UPDGE_UnaimedMoveSpeedMultiplier::UPDGE_UnaimedMoveSpeedMultiplier()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	FSetByCallerFloat EffectDuration;
	EffectDuration.DataTag = TAG_PD_Data_Effect_Duration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(EffectDuration);

	FGameplayModifierInfo& SpeedModifier = Modifiers.AddDefaulted_GetRef();
	SpeedModifier.Attribute = UPDMovementAttributeSet::GetUnaimedMoveSpeedScaleAttribute();
	SpeedModifier.ModifierOp = EGameplayModOp::MultiplyCompound;
	FSetByCallerFloat SpeedMultiplier;
	SpeedMultiplier.DataTag = TAG_PD_Data_MoveSpeed_UnaimedMultiplier;
	SpeedModifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SpeedMultiplier);

	// 대상에 하나만 둔다. 다시 걸면 지속시간만 새로 시작한다.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	StackingType = EGameplayEffectStackingType::AggregateByTarget;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	StackLimitCount = 1;
	StackDurationRefreshPolicy =
		EGameplayEffectStackingDurationPolicy::RefreshOnSuccessfulApplication;
	StackPeriodResetPolicy =
		EGameplayEffectStackingPeriodPolicy::ResetOnSuccessfulApplication;
	StackExpirationPolicy =
		EGameplayEffectStackingExpirationPolicy::ClearEntireStack;
}
