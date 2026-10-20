#include "PADO/AbilitySystem/Effect/PDExecCalc_Damage.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "AbilitySystemComponent.h"

UPDExecCalc_Damage::UPDExecCalc_Damage()
{
	RelevantAttributesToCapture.Add(FGameplayEffectAttributeCaptureDefinition(UPDCombatAttributeSet::GetAttackPowerAttribute(), EGameplayEffectAttributeCaptureSource::Source, false));
	RelevantAttributesToCapture.Add(FGameplayEffectAttributeCaptureDefinition(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), EGameplayEffectAttributeCaptureSource::Target, false));
	RelevantAttributesToCapture.Add(FGameplayEffectAttributeCaptureDefinition(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), EGameplayEffectAttributeCaptureSource::Target, false));
}
float UPDExecCalc_Damage::ApplyArmor(float Damage, float ArmorGrade, float Penetration)
{
	// 등급과 관통력은 정수 단계다. 차이가 0 이하이면 피해를 그대로 둔다.
	const int32 Difference = FMath::RoundToInt(FMath::Max(0.0f, ArmorGrade)) - FMath::RoundToInt(FMath::Max(0.0f, Penetration));
	return Difference > 0 ? Damage / FMath::Pow(2.0f, static_cast<float>(Difference)) : Damage;
}
void UPDExecCalc_Damage::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Parameters, FGameplayEffectCustomExecutionOutput& Output) const
{
	const FGameplayEffectSpec& Spec = Parameters.GetOwningSpec();
	FAggregatorEvaluateParameters Evaluation;
	Evaluation.SourceTags = Spec.CapturedSourceTags.GetAggregatedTags();
	Evaluation.TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();
	float Attack = 0.0f, HeadGrade = 0.0f, BodyGrade = 0.0f;
	Parameters.AttemptCalculateCapturedAttributeMagnitude(RelevantAttributesToCapture[0], Evaluation, Attack);
	Parameters.AttemptCalculateCapturedAttributeMagnitude(RelevantAttributesToCapture[1], Evaluation, HeadGrade);
	Parameters.AttemptCalculateCapturedAttributeMagnitude(RelevantAttributesToCapture[2], Evaluation, BodyGrade);
	// Data.Damage includes PADO's ammo, hit and research multipliers. Missing combat sets contribute zero.
	const float Multiplier = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(TAG_PD_Data_Damage_Multiplier, false, 1.0f));
	float Damage = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(TAG_PD_Data_Damage, false, 0.0f) + FMath::Max(0.0f, Attack) * Multiplier);
	FGameplayTagContainer AssetTags;
	Spec.GetAllAssetTags(AssetTags);
	if (!AssetTags.HasTagExact(TAG_PD_Damage_IgnoreArmor))
	{
		// 부위가 없는 공격(보스)은 몸통과 같은 조끼 등급이다. 폭발은 IgnoreArmor로 들어온다.
		const float Grade = AssetTags.HasTagExact(TAG_PD_Damage_Part_Head) ? HeadGrade : BodyGrade;
		Damage = ApplyArmor(Damage, Grade, Spec.GetSetByCallerMagnitude(TAG_PD_Data_Damage_Penetration, false, 0.0f));
	}
	if (Damage > 0.0f)
	{
		Output.AddOutputModifier(FGameplayModifierEvaluatedData(UPDHealthAttributeSet::GetDamageAttribute(), EGameplayModOp::Additive, Damage));
	}
}
