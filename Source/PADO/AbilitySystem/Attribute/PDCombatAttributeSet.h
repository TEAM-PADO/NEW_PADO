#pragma once
#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDAttributeAccessors.h"
#include "PDCombatAttributeSet.generated.h"

/** Neutral defaults preserve existing damage until equipment or research supplies combat stats. */
UCLASS()
class PADO_API UPDCombatAttributeSet : public UAttributeSet
{
	GENERATED_BODY()
public:
	UPDCombatAttributeSet() : AttackPower(0.0f), HeadArmorGrade(0.0f), BodyArmorGrade(0.0f), GunDamageBonus(0.0f), HealAmountBonus(0.0f), HealTimeReduction(0.0f), ReloadTimeReduction(0.0f), RunNoiseRadiusReduction(0.0f) {}
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_AttackPower, Category = "PD|Combat")
	FGameplayAttributeData AttackPower;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, AttackPower)
	/** Helmet grade. Head hits divide damage by 2^(grade - penetration) when positive. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_HeadArmorGrade, Category = "PD|Combat")
	FGameplayAttributeData HeadArmorGrade;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, HeadArmorGrade)
	/** Vest grade. Torso, arms, legs and partless attacks use it. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_BodyArmorGrade, Category = "PD|Combat")
	FGameplayAttributeData BodyArmorGrade;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, BodyArmorGrade)
	/** Research gun damage ratio (0.15 = +15%). A user value rule adds it to Value.GunDamageScale for Gun items. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_GunDamageBonus, Category = "PD|Combat")
	FGameplayAttributeData GunDamageBonus;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, GunDamageBonus)
	/** Research heal amount (HP). A user value rule adds it to Value.HealAmount for Heal items. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_HealAmountBonus, Category = "PD|Combat")
	FGameplayAttributeData HealAmountBonus;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, HealAmountBonus)
	/** Research heal time reduction (s). A user value rule subtracts it from Value.UseTime for Heal items. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_HealTimeReduction, Category = "PD|Combat")
	FGameplayAttributeData HealTimeReduction;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, HealTimeReduction)
	/** Research reload time reduction (s). A user value rule subtracts it from Value.ReloadTime for Gun items; the montage plays faster to match. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_ReloadTimeReduction, Category = "PD|Combat")
	FGameplayAttributeData ReloadTimeReduction;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, ReloadTimeReduction)
	/** Research run noise radius reduction (cm). A user value rule subtracts it from Value.RunNoiseRadius. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_RunNoiseRadiusReduction, Category = "PD|Combat")
	FGameplayAttributeData RunNoiseRadiusReduction;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, RunNoiseRadiusReduction)
private:
	UFUNCTION() void OnRep_AttackPower(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_HeadArmorGrade(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_BodyArmorGrade(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_GunDamageBonus(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_HealAmountBonus(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_HealTimeReduction(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_ReloadTimeReduction(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_RunNoiseRadiusReduction(const FGameplayAttributeData& OldValue);
};
