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
	UPDCombatAttributeSet() : AttackPower(0.0f), HeadArmorGrade(0.0f), BodyArmorGrade(0.0f), GunDamageBonus(0.0f) {}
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
	/** Research gun damage ratio (0.15 = +15%). Fire Action multiplies it in before armor. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_GunDamageBonus, Category = "PD|Combat")
	FGameplayAttributeData GunDamageBonus;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, GunDamageBonus)
private:
	UFUNCTION() void OnRep_AttackPower(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_HeadArmorGrade(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_BodyArmorGrade(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_GunDamageBonus(const FGameplayAttributeData& OldValue);
};
