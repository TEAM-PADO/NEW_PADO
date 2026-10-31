// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDItemTooltipWidget.h"

#include "Components/TextBlock.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "PADO/Item/Struct/PDItemInstance.h"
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
	const FPDItemTooltipData Data = PDItemPresentation::MakeTooltip(this, Item, Quickslot, GetOwningLocalPlayer());
	Text_Name->SetText(Data.Name);
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);
	if (PDInventoryUI::GetPresentation(this).bTintTooltipNameByItemType)
	{
		if (!bNameTintApplied) AuthoredNameColor = Text_Name->GetColorAndOpacity();
		bNameTintApplied = true;
		Text_Name->SetColorAndOpacity(FSlateColor((PDInventoryUI::GetItemColor(Definition, this) * PDInventoryUI::GetPresentation(this).TooltipNameTintBoost).CopyWithNewOpacity(1.f)));
	}
	else
	{
		if (bApplyUITheme) Text_Name->SetColorAndOpacity(FSlateColor(PDInventoryUI::GetTheme(this).Foreground));
		else if (bNameTintApplied) Text_Name->SetColorAndOpacity(AuthoredNameColor);
		bNameTintApplied = false;
	}

	PDItemTooltip::SetOptionalText(Text_Rarity, Data.Category);
	PDItemTooltip::SetOptionalText(Text_Desc, Data.Description);
	PDItemTooltip::SetOptionalText(Text_Stats, Data.Stats);
}
