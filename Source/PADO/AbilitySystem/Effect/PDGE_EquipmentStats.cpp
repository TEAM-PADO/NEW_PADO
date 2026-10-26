#include "PADO/AbilitySystem/Effect/PDGE_EquipmentStats.h"
#include "NativeGameplayTags.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"

namespace PDEquipmentStats
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AddMaxHealth, "Data.Equipment.Add.MaxHealth");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MulMaxHealth, "Data.Equipment.Mul.MaxHealth");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AddMoveSpeed, "Data.Equipment.Add.MoveSpeed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MulMoveSpeed, "Data.Equipment.Mul.MoveSpeed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AddAttackPower, "Data.Equipment.Add.AttackPower");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MulAttackPower, "Data.Equipment.Mul.AttackPower");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AddHeadArmorGrade, "Data.Equipment.Add.HeadArmorGrade");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MulHeadArmorGrade, "Data.Equipment.Mul.HeadArmorGrade");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AddBodyArmorGrade, "Data.Equipment.Add.BodyArmorGrade");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MulBodyArmorGrade, "Data.Equipment.Mul.BodyArmorGrade");

	struct FEntry
	{
		FGameplayAttribute Attribute;
		FGameplayTag AddTag;
		FGameplayTag MulTag;
	};

	const TArray<FEntry>& Entries()
	{
		static const TArray<FEntry> Table = {
			{ UPDHealthAttributeSet::GetMaxHealthAttribute(), AddMaxHealth, MulMaxHealth },
			{ UPDMovementAttributeSet::GetMoveSpeedAttribute(), AddMoveSpeed, MulMoveSpeed },
			{ UPDCombatAttributeSet::GetAttackPowerAttribute(), AddAttackPower, MulAttackPower },
			{ UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), AddHeadArmorGrade, MulHeadArmorGrade },
			{ UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), AddBodyArmorGrade, MulBodyArmorGrade },
		};
		return Table;
	}
}

const TArray<FGameplayAttribute>& UPDGE_EquipmentStats::GetSupportedAttributes()
{
	static const TArray<FGameplayAttribute> Attributes = []
	{
		TArray<FGameplayAttribute> Result;
		for (const PDEquipmentStats::FEntry& Entry : PDEquipmentStats::Entries()) Result.Add(Entry.Attribute);
		return Result;
	}();
	return Attributes;
}

FGameplayTag UPDGE_EquipmentStats::GetMagnitudeTag(const FGameplayAttribute& Attribute, EGameplayModOp::Type Operation)
{
	for (const PDEquipmentStats::FEntry& Entry : PDEquipmentStats::Entries())
	{
		if (Entry.Attribute == Attribute)
		{
			return Operation == EGameplayModOp::Additive ? Entry.AddTag
				: Operation == EGameplayModOp::Multiplicitive ? Entry.MulTag : FGameplayTag();
		}
	}
	return FGameplayTag();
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
			Magnitude.DataTag = GetMagnitudeTag(Attribute, Op);
			Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
		}
	}
}
