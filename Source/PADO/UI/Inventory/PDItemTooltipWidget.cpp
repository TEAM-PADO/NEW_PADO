// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDItemTooltipWidget.h"

#include "Components/TextBlock.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "PADO/Item/Trait/PDItemContainerTrait.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Common/PDUITheme.h"

namespace PDItemTooltip
{
	void SetOptionalText(UTextBlock* Text, const FText& Value)
	{
		if (Text)
		{
			Text->SetText(Value);
			Text->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
	}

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

void UPDItemTooltipWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// 따라다니기만 하고 커서 입력은 가로막지 않는다.
	SetVisibility(ESlateVisibility::HitTestInvisible);
	PDItemTooltip::SetOptionalText(Text_Enchants, FText::GetEmpty());
	PDItemTooltip::SetOptionalText(Text_Buy, FText::GetEmpty());
	PDItemTooltip::SetOptionalText(Text_Sell, FText::GetEmpty());
}

void UPDItemTooltipWidget::Configure(const FPDItemInstance& Item, const int32 Quickslot)
{
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);
	const UPDItemMagazineTrait* Magazine = PDInventoryUI::FindMagazine(Definition);
	const UPDItemAmmoTrait* Ammo = Definition ? Definition->FindTrait<UPDItemAmmoTrait>() : nullptr;

	Text_Name->SetText(PDInventoryUI::GetDisplayName(Definition, Item));
	if (PDInventoryUI::GetPresentation(this).bTintTooltipNameByItemType)
		Text_Name->SetColorAndOpacity(FSlateColor((PDInventoryUI::GetItemColor(Definition, this) * PDInventoryUI::GetPresentation(this).TooltipNameTintBoost).CopyWithNewOpacity(1.f)));
	else if (bApplyUITheme)
		Text_Name->SetColorAndOpacity(FSlateColor(PDInventoryUI::GetTheme(this).Foreground));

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
		Category = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.CategoryWithQuickslot")), Category, PDInventoryUI::GetQuickslotKeyText(Quickslot, this));
	}
	PDItemTooltip::SetOptionalText(Text_Rarity, Category);

	FText Description;
	if (Magazine)
	{
		Description = Item.LoadedAmmoItemId.IsValid()
			? FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.WeaponLoadedKind")),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity),
				PDInventoryUI::GetAmmoDisplayName(this, Item.LoadedAmmoItemId))
			: FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.WeaponLoaded")),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity));
	}
	else if (Ammo)
	{
		Description = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.AmmoCaliber")), PDItemTooltip::GetCaliberName(Ammo->Caliber));
	}
	PDItemTooltip::SetOptionalText(Text_Desc, Description);

	if (Text_Stats)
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
		PDItemTooltip::SetOptionalText(Text_Stats, Stats);
	}
}

