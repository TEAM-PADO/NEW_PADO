#include "PADO/AbilitySystem/Effect/PDExecCalc_Damage.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "AbilitySystemComponent.h"

UPDExecCalc_Damage::UPDExecCalc_Damage()
{
	RelevantAttributesToCapture.Add(FGameplayEffectAttributeCaptureDefinition(UPDCombatAttributeSet::GetAttackPowerAttribute(), EGameplayEffectAttributeCaptureSource::Source, false));
	RelevantAttributesToCapture.Add(FGameplayEffectAttributeCaptureDefinition(UPDCombatAttributeSet::GetDefenseAttribute(), EGameplayEffectAttributeCaptureSource::Target, false));
}
void UPDExecCalc_Damage::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Parameters, FGameplayEffectCustomExecutionOutput& Output) const
{
	const FGameplayEffectSpec& Spec = Parameters.GetOwningSpec();
	FAggregatorEvaluateParameters Evaluation;
	Evaluation.SourceTags = Spec.CapturedSourceTags.GetAggregatedTags();
	Evaluation.TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();
	float Attack = 0.0f, Defense = 0.0f;
	Parameters.AttemptCalculateCapturedAttributeMagnitude(RelevantAttributesToCapture[0], Evaluation, Attack);
	Parameters.AttemptCalculateCapturedAttributeMagnitude(RelevantAttributesToCapture[1], Evaluation, Defense);
	// Data.Damage includes PADO's ammo and hit multipliers. Missing combat sets contribute zero.
	const float Multiplier = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(TAG_PD_Data_Damage_Multiplier, false, 1.0f));
	const float Damage = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(TAG_PD_Data_Damage, false, 0.0f) + FMath::Max(0.0f, Attack) * Multiplier - FMath::Max(0.0f, Defense));
	if (Damage > 0.0f)
	{
		Output.AddOutputModifier(FGameplayModifierEvaluatedData(UPDHealthAttributeSet::GetDamageAttribute(), EGameplayModOp::Additive, Damage));
	}
}
