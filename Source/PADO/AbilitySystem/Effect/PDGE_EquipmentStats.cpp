#include "PADO/AbilitySystem/Effect/PDGE_EquipmentStats.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"

const TArray<FGameplayAttribute>& UPDGE_EquipmentStats::GetSupportedAttributes()
{
	static const TArray<FGameplayAttribute> Attributes = {
		UPDHealthAttributeSet::GetMaxHealthAttribute(), UPDMovementAttributeSet::GetMoveSpeedAttribute(),
		UPDCombatAttributeSet::GetAttackPowerAttribute(), UPDCombatAttributeSet::GetHeadArmorGradeAttribute(),
		UPDCombatAttributeSet::GetBodyArmorGradeAttribute()
	};
	return Attributes;
}
FName UPDGE_EquipmentStats::MakeMagnitudeName(const FGameplayAttribute& Attribute, EGameplayModOp::Type Operation)
{
	return FName(*FString::Printf(TEXT("Equip.%s.%s"), Operation == EGameplayModOp::Additive ? TEXT("Add") : TEXT("Mul"), *Attribute.GetName()));
}
UPDGE_EquipmentStats::UPDGE_EquipmentStats()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	for (const FGameplayAttribute& Attribute : GetSupportedAttributes())
	{
		for (EGameplayModOp::Type Op : { EGameplayModOp::Additive, EGameplayModOp::Multiplicitive })
		{
			FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
			Modifier.Attribute = Attribute;
			Modifier.ModifierOp = Op;
			FSetByCallerFloat Magnitude;
			Magnitude.DataName = MakeMagnitudeName(Attribute, Op);
			Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
		}
	}
}
