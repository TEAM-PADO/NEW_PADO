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
int32 UPDExecCalc_Damage::GetArmorReductionSteps(float ArmorGrade, float Penetration)
{
	// 등급과 관통력은 정수 단계다. 차이가 0 이하이면 피해를 그대로 둔다.
	return FMath::Max(0, FMath::RoundToInt(FMath::Max(0.0f, ArmorGrade)) - FMath::RoundToInt(FMath::Max(0.0f, Penetration)));
}
int32 UPDExecCalc_Damage::GetArmorReductionSteps(const UAbilitySystemComponent& Target, bool bHeadHit, float Penetration)
{
	const UPDCombatAttributeSet* Combat = Target.GetSet<UPDCombatAttributeSet>();
	return Combat
		? GetArmorReductionSteps(SelectArmorGrade(bHeadHit, Combat->GetHeadArmorGrade(), Combat->GetBodyArmorGrade()), Penetration)
		: 0;
}
float UPDExecCalc_Damage::SelectArmorGrade(bool bHeadHit, float HeadGrade, float BodyGrade)
{
	return bHeadHit ? HeadGrade : BodyGrade;
}
float UPDExecCalc_Damage::ApplyArmor(float Damage, float ArmorGrade, float Penetration)
{
	const int32 Steps = GetArmorReductionSteps(ArmorGrade, Penetration);
	return Steps > 0 ? Damage / FMath::Pow(2.0f, static_cast<float>(Steps)) : Damage;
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
	int32 ReductionSteps = 0;
	if (!AssetTags.HasTagExact(TAG_PD_Damage_IgnoreArmor))
	{
		// 부위가 없는 공격(보스)은 몸통과 같은 조끼 등급이다. 폭발은 IgnoreArmor로 들어온다.
		const float Grade = SelectArmorGrade(AssetTags.HasTagExact(TAG_PD_Damage_Part_Head), HeadGrade, BodyGrade);
		const float Penetration = Spec.GetSetByCallerMagnitude(TAG_PD_Data_Damage_Penetration, false, 0.0f);
		ReductionSteps = GetArmorReductionSteps(Grade, Penetration);
		Damage = ApplyArmor(Damage, Grade, Penetration);
	}
	if (Damage > 0.0f)
	{
		// 체력 쪽은 Damage를 처리할 때 방어 횟수를 함께 읽으므로 Damage보다 먼저 내보낸다.
		if (ReductionSteps > 0)
		{
			Output.AddOutputModifier(FGameplayModifierEvaluatedData(
				UPDHealthAttributeSet::GetArmorReductionStepsAttribute(), EGameplayModOp::Additive, static_cast<float>(ReductionSteps)));
		}
		Output.AddOutputModifier(FGameplayModifierEvaluatedData(UPDHealthAttributeSet::GetDamageAttribute(), EGameplayModOp::Additive, Damage));
	}
}
