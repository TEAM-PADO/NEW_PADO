// Copyright PADO. All Rights Reserved.
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Struct/PDItemInstance.h"
#include "Item/Trait/PDItemAmmoTrait.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Item/Trait/PDItemContainerTrait.h"
#include "AbilitySystem/Definition/PDTimedActionDefinition.h"

namespace PDItemTooltip
{
	/** 규격 태그의 마지막 이름이다. Item.Caliber.Rifle → Rifle */
	FText GetCaliberName(const FGameplayTag& Caliber)
	{
		FString Name = Caliber.GetTagName().ToString();
		int32 LastDot = INDEX_NONE;
		if (Name.FindLastChar(TEXT('.'), LastDot))
		{
			Name.RightChopInline(LastDot + 1);
		}
		return FText::FromString(Name);
	}
}

FPDItemTooltipData PDItemPresentation::MakeTooltip(const UObject* Context, const FPDItemInstance& Item,
	const int32 Quickslot, const ULocalPlayer* Player)
{
	FPDItemTooltipData Data;
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(Context, Item);
	const UPDItemMagazineTrait* Magazine = PDInventoryUI::FindMagazine(Definition);
	const UPDItemAmmoTrait* Ammo = Definition ? Definition->FindTrait<UPDItemAmmoTrait>() : nullptr;

	Data.Name = PDInventoryUI::GetDisplayName(Definition, Item);

	FText Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryMisc"));
	if (Definition && Definition->IsWeapon())
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryWeapon"));
	}
	else if (Ammo)
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryAmmo"));
	}
	else if (Definition && Definition->IsEquippable())
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryEquipment"));
	}
	else if (Definition && Definition->CanRegisterQuickslot())
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryConsumable"));
	}
	if (Quickslot != INDEX_NONE)
	{
		Category = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.CategoryWithQuickslot")), Category, PDInventoryUI::GetQuickslotKeyTextForPlayer(Quickslot, Player));
	}
	Data.Category = Category;

	FText Description;
	if (Magazine)
	{
		Description = Item.LoadedAmmoItemId.IsValid()
			? FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.WeaponLoadedKind")),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity),
				PDInventoryUI::GetAmmoDisplayName(Context, Item.LoadedAmmoItemId))
			: FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.WeaponLoaded")),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity));
	}
	else if (Ammo)
	{
		Description = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.AmmoCaliber")), PDItemTooltip::GetCaliberName(Ammo->Caliber));
	}
	Data.Description = Description;

	{
		FNumberFormattingOptions WeightFormat;
		WeightFormat.MinimumFractionalDigits = 1;
		WeightFormat.MaximumFractionalDigits = 2;
		const float UnitWeight = Definition ? Definition->Weight : 0.0f;
		const FText WeightText = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Weight")), FText::AsNumber(UnitWeight * Item.Quantity, &WeightFormat));

		FText Stats = Definition && Definition->MaxStackSize > 1
			? FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.StackAndWeight")),
				FText::AsNumber(Item.Quantity), FText::AsNumber(Definition->MaxStackSize), WeightText)
			: WeightText;
		if (const UPDItemEquipmentTrait* Equipment = Definition ? Definition->FindTrait<UPDItemEquipmentTrait>() : nullptr)
		{
			for (const FPDEquipmentStatModifier& Modifier : Equipment->StatModifiers)
			{
				const FString Key = FString(TEXT("Tooltip.Stat.")) + Modifier.Attribute.GetName();
				FNumberFormattingOptions StatFormat;
				StatFormat.AlwaysSign = Modifier.Operation == EGameplayModOp::Additive;
				const FText Line = FText::Format(PDInventoryUI::GetText(Modifier.Operation == EGameplayModOp::Additive ? TEXT("Tooltip.StatAdd") : TEXT("Tooltip.StatMultiply")),
					PDInventoryUI::GetText(*Key), FText::AsNumber(Modifier.Magnitude, &StatFormat));
				Stats = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Line")), Stats, Line);
			}
			if (!Equipment->EquippedEffects.IsEmpty() || !Equipment->PassiveAbilities.IsEmpty())
			{
				Stats = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Line")), Stats, PDInventoryUI::GetText(TEXT("Tooltip.EquippedPassive")));
			}
		}
		if (const UPDItemContainerTrait* Container = Definition ? Definition->FindTrait<UPDItemContainerTrait>() : nullptr)
		{
			const FText Line = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Container")), FText::AsNumber(Container->SlotCapacity), FText::AsNumber(Container->AdditionalMaxWeight));
			Stats = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Line")), Stats, Line);
		}
		Data.Stats = Stats;
	}
	return Data;
}

FPDItemActionData PDItemPresentation::MakeActions(const UObject* Context, const FPDItemInstance& Item,
	const bool bEquipment, const bool bHeld, const bool bStash, const int32 RegisteredQuickslot, const ULocalPlayer* Player)
{
	FPDItemActionData Data;
	Data.bSplit = !bEquipment && Item.Quantity >= 2;
	if (bStash) return Data;
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(Context, Item);
	Data.bHold = bEquipment && Definition && Definition->IsWeapon() && !bHeld;
	Data.bUse = !bEquipment && Definition && Definition->CanRegisterQuickslot()
		&& Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()) != nullptr;
	Data.bEquip = Definition && Definition->IsEquippable();
	Data.bDrop = true;
	Data.bQuickslot = !bEquipment && Definition && Definition->CanRegisterQuickslot();
	Data.bQuickslotRemove = !bEquipment && RegisteredQuickslot != INDEX_NONE;
	Data.EquipLabel = PDInventoryUI::GetText(bEquipment ? TEXT("Action.Unequip") : TEXT("Action.Equip"));
	Data.QuickslotLabel = PDInventoryUI::GetText(RegisteredQuickslot == INDEX_NONE ? TEXT("Action.Quickslot") : TEXT("Action.QuickslotChange"));
	Data.QuickslotRemoveLabel = FText::Format(PDInventoryUI::GetText(TEXT("Action.QuickslotRemoveNumber")), PDInventoryUI::GetQuickslotKeyTextForPlayer(RegisteredQuickslot, Player));
	return Data;
}
