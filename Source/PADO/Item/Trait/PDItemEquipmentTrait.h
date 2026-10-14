#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "GameplayEffect.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PADO/AbilitySystem/Struct/PDGameplayEffectRecipeStruct.h"
#include "PDItemEquipmentTrait.generated.h"

class UGameplayAbility;

/** Category is independent of slot index: both weapon slots accept Weapon. */
UENUM(BlueprintType)
enum class EPDEquipmentType : uint8
{
	None, Weapon, Headwear, BodyArmor, Backpack
};

USTRUCT(BlueprintType)
struct PADO_API FPDEquipmentStatModifier
{
	GENERATED_BODY()
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	FGameplayAttribute Attribute;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TEnumAsByte<EGameplayModOp::Type> Operation = EGameplayModOp::Additive;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	float Magnitude = 0.0f;
	bool operator==(const FPDEquipmentStatModifier& Other) const
	{
		return Attribute == Other.Attribute && Operation == Other.Operation && Magnitude == Other.Magnitude;
	}
};

/** All equipment, including weapons, uses the same equipped lifetime. Never stores runtime handles. */
UCLASS(meta = (DisplayName = "Equipment"))
class PADO_API UPDItemEquipmentTrait : public UPDItemTrait
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	EPDEquipmentType SlotType = EPDEquipmentType::None;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TArray<FPDEquipmentStatModifier> StatModifiers;
	/** Applied to the wearer's ASC while equipped, independently of the item held in the hand. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TArray<FPDGameplayEffectRecipeStruct> EquippedEffects;
	/** Server-activated passive abilities; canceled and revoked by exact instance on unequip. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	TArray<TSubclassOf<UGameplayAbility>> PassiveAbilities;
	virtual bool Validate(FString& OutError) const override;
};
