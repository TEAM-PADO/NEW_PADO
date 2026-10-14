#pragma once
#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDAttributeAccessors.h"
#include "PDCombatAttributeSet.generated.h"

/** Neutral defaults preserve existing damage until equipment actually supplies combat stats. */
UCLASS()
class PADO_API UPDCombatAttributeSet : public UAttributeSet
{
	GENERATED_BODY()
public:
	UPDCombatAttributeSet() : AttackPower(0.0f), Defense(0.0f) {}
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_AttackPower, Category = "PD|Combat")
	FGameplayAttributeData AttackPower;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, AttackPower)
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Defense, Category = "PD|Combat")
	FGameplayAttributeData Defense;
	PD_ATTRIBUTE_ACCESSORS(UPDCombatAttributeSet, Defense)
private:
	UFUNCTION() void OnRep_AttackPower(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_Defense(const FGameplayAttributeData& OldValue);
};
