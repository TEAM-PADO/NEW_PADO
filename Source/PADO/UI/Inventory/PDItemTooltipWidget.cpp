// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDItemTooltipWidget.h"

#include "Components/TextBlock.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

#define LOCTEXT_NAMESPACE "PDInventoryUI"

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
	// 타일 배경색은 어두워서 글자에는 밝게 올려 쓴다.
	Text_Name->SetColorAndOpacity(FSlateColor((PDInventoryUI::GetItemColor(Definition) * 2.5f).CopyWithNewOpacity(1.0f)));

	FText Category = LOCTEXT("CategoryMisc", "잡동사니");
	if (Definition && Definition->IsWeapon())
	{
		Category = LOCTEXT("CategoryWeapon", "무기");
	}
	else if (Ammo)
	{
		Category = LOCTEXT("CategoryAmmo", "탄약");
	}
	else if (Definition && Definition->CanRegisterQuickslot())
	{
		Category = LOCTEXT("CategoryConsumable", "소모품");
	}
	if (Quickslot != INDEX_NONE)
	{
		Category = FText::Format(LOCTEXT("CategoryWithQuickslot", "{0} · 퀵슬롯 {1}번"), Category, PDInventoryUI::GetQuickslotKeyText(Quickslot));
	}
	PDItemTooltip::SetOptionalText(Text_Rarity, Category);

	FText Description;
	if (Magazine)
	{
		Description = Item.LoadedAmmoItemId.IsValid()
			? FText::Format(LOCTEXT("WeaponLoadedKind", "장전 {0} / {1}발 · {2}"),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity),
				PDInventoryUI::GetAmmoDisplayName(this, Item.LoadedAmmoItemId))
			: FText::Format(LOCTEXT("WeaponLoaded", "장전 {0} / {1}발"),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity));
	}
	else if (Ammo)
	{
		Description = FText::Format(LOCTEXT("AmmoCaliber", "규격 {0}"), PDItemTooltip::GetCaliberName(Ammo->Caliber));
	}
	PDItemTooltip::SetOptionalText(Text_Desc, Description);

	if (Text_Stats)
	{
		FNumberFormattingOptions WeightFormat;
		WeightFormat.MinimumFractionalDigits = 1;
		WeightFormat.MaximumFractionalDigits = 2;
		const float UnitWeight = Definition ? Definition->Weight : 0.0f;
		const FText WeightText = FText::Format(LOCTEXT("Weight", "무게 {0}kg"), FText::AsNumber(UnitWeight * Item.Quantity, &WeightFormat));

		const FText Stats = Definition && Definition->MaxStackSize > 1
			? FText::Format(LOCTEXT("StackAndWeight", "수량 {0} / {1}\n{2}"),
				FText::AsNumber(Item.Quantity), FText::AsNumber(Definition->MaxStackSize), WeightText)
			: WeightText;
		PDItemTooltip::SetOptionalText(Text_Stats, Stats);
	}
}

#undef LOCTEXT_NAMESPACE
