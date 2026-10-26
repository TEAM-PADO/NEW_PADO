#include "PADO/Item/Definition/PDItemDefinition.h"

#include "Misc/DataValidation.h"
#include "PADO/AbilitySystem/Definition/PDAbilityDefinition.h"
#include "PADO/Item/Tag/PDItemGameplayTags.h"
#include "PADO/Item/Trait/PDItemQuickslotTrait.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PADO/Item/Trait/PDItemContainerTrait.h"
#include "PADO/Item/Trait/PDItemEquipmentVisualTrait.h"

const FPrimaryAssetType UPDItemDefinition::PrimaryAssetType(TEXT("Item"));

#if WITH_EDITOR
EDataValidationResult UPDItemDefinition::IsDataValid(
	FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	FString Error;
	if (!Validate(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}

	return Result == EDataValidationResult::NotValidated
		? EDataValidationResult::Valid
		: Result;
}
#endif

bool UPDItemDefinition::IsUsable() const
{
	return IsValid(UseAction);
}

bool UPDItemDefinition::IsWeapon() const
{
	return GetEquipmentType() == EPDEquipmentType::Weapon;
}

EPDEquipmentType UPDItemDefinition::GetEquipmentType() const
{
	if (const UPDItemEquipmentTrait* Equipment = FindTrait<UPDItemEquipmentTrait>())
	{
		return Equipment->SlotType;
	}
	// Existing weapon assets predate the common equipment trait; keep their IDs compatible.
	return ItemId.MatchesTag(TAG_PD_Item_Id_Weapon) ? EPDEquipmentType::Weapon : EPDEquipmentType::None;
}

bool UPDItemDefinition::CanRegisterQuickslot() const
{
	return FindTrait<UPDItemQuickslotTrait>() != nullptr;
}

bool UPDItemDefinition::SupportsStacking() const
{
	return MaxStackSize > 1 && !RequiresSingleInstance();
}

bool UPDItemDefinition::RequiresSingleInstance() const
{
	for (const UPDItemTrait* Trait : Traits)
	{
		if (Trait && Trait->RequiresSingleInstance())
		{
			return true;
		}
	}
	return false;
}

bool UPDItemDefinition::Validate(FString& OutError) const
{
	// 잘못 설정하면 아이템이 실제로 동작하지 않는 항목만 막는다.
	// 표시 이름, 아이콘, 메시 구성, 탄약 Fragment 배치 순서처럼 비어 있거나
	// 달라도 게임이 굴러가는 항목은 검증하지 않는다.
	OutError.Reset();

	// 인벤토리 한도 계산의 기준이다. 잘못되면 슬롯과 무게 판정이 무너진다.
	if (MaxStackSize < 1)
	{
		OutError = TEXT("MaxStackSize는 1 이상이어야 합니다.");
		return false;
	}
	if (!FMath::IsFinite(Weight) || Weight < 0.0f)
	{
		OutError = TEXT("Weight는 0 이상의 유한한 값이어야 합니다.");
		return false;
	}

	FString PresentationError;
	if (!Presentation.Validate(PresentationError))
	{
		OutError = FString::Printf(
			TEXT("Presentation이 유효하지 않습니다: %s"),
			*PresentationError);
		return false;
	}

	// UseAction 계약이 깨지면 장착해도 Ability를 부여할 수 없다.
	if (UseAction)
	{
		FString AbilityError;
		if (!UseAction->ValidateWithActionContract(AbilityError))
		{
			OutError = FString::Printf(
				TEXT("UseAction이 유효하지 않습니다: %s"),
				*AbilityError);
			return false;
		}
	}

	// 같은 Trait이 둘이면 FindTrait이 첫 번째만 돌려주고 나머지 설정은 조용히
	// 무시된다. 저작 실수가 런타임에 드러나지 않으므로 여기서 막는다.
	TSet<const UClass*> SeenTraitClasses;
	for (const UPDItemTrait* Trait : Traits)
	{
		if (!Trait)
		{
			continue;
		}

		bool bAlreadySeen = false;
		SeenTraitClasses.Add(Trait->GetClass(), &bAlreadySeen);
		if (bAlreadySeen)
		{
			OutError = FString::Printf(
				TEXT("Trait '%s'가 두 번 이상 들어 있습니다."),
				*Trait->GetClass()->GetName());
			return false;
		}

		FString TraitError;
		if (!Trait->Validate(TraitError))
		{
			OutError = FString::Printf(
				TEXT("Trait '%s'가 유효하지 않습니다: %s"),
				*Trait->GetClass()->GetName(),
				*TraitError);
			return false;
		}

		// 쌓으면 개체마다 다른 상태(장전 탄 등)가 섞인다.
		if (Trait->RequiresSingleInstance() && MaxStackSize != 1)
		{
			OutError = FString::Printf(
				TEXT("Trait '%s'가 있는 아이템은 하나씩 다뤄야 합니다. MaxStackSize는 1이어야 합니다."),
				*Trait->GetClass()->GetName());
			return false;
		}
	}

	// 장착 아이템은 장비칸으로 관리하고 퀵슬롯에 중복 등록하지 않는다.
	if (IsEquippable() && CanRegisterQuickslot())
	{
		OutError = TEXT("장착 아이템에는 Quickslot Trait을 넣지 않습니다. 장비칸으로 관리합니다.");
		return false;
	}

	if (IsEquippable() && MaxStackSize != 1)
	{
		OutError = TEXT("Equipment must have MaxStackSize = 1.");
		return false;
	}
	// 배낭과 조끼가 수납을 더한다. 배낭에는 반드시 있고, 조끼는 있을 때만 칸을 더한다.
	const UPDItemContainerTrait* Container = FindTrait<UPDItemContainerTrait>();
	const bool bCanStore = GetEquipmentType() == EPDEquipmentType::Backpack || GetEquipmentType() == EPDEquipmentType::BodyArmor;
	if ((Container && !bCanStore) || (GetEquipmentType() == EPDEquipmentType::Backpack && !Container))
	{
		OutError = TEXT("Worn Container goes on Backpack (required) or BodyArmor equipment only.");
		return false;
	}

	// 착용 외형은 무기 외 장착칸에서만 보인다. 무기는 손의 액터로 보이고, 장착하지 않는 아이템은 입지 않는다.
	if (FindTrait<UPDItemEquipmentVisualTrait>() && (!IsEquippable() || IsWeapon()))
	{
		OutError = TEXT("Equipment Visual Trait은 착용 장비(모자·조끼·배낭)에만 넣습니다.");
		return false;
	}
	return true;
}

const UPDItemTrait* UPDItemDefinition::FindTrait(
	TSubclassOf<UPDItemTrait> TraitClass) const
{
	if (!TraitClass)
	{
		return nullptr;
	}

	for (const UPDItemTrait* Trait : Traits)
	{
		if (Trait && Trait->IsA(TraitClass))
		{
			return Trait;
		}
	}

	return nullptr;
}

void UPDItemDefinition::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AppendTags(ItemTags);
}
