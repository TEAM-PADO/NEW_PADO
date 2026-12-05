// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDItemTooltipWidget.h"

#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "Inventory/Struct/PDInventoryCommandStruct.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDUIAccentMotion.h"
#include "UI/Inventory/PDItemStatRowWidget.h"
#include "Components/PanelWidget.h"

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

void UPDItemTooltipWidget::Configure(const FPDItemInstance& Item, const int32 Quickslot, const bool bShowContextHint)
{
	if (bShowContextHint) ConfigureForLocation(Item, EPDInventoryLocation::Inventory, Quickslot);
	else ApplyData(Item, PDItemPresentation::MakeTooltip(this, Item, Quickslot, GetOwningLocalPlayer()));
}

void UPDItemTooltipWidget::ConfigureForLocation(const FPDItemInstance& Item, const EPDInventoryLocation Location,
	const int32 Quickslot, const FText& SourceName, const FText& QuickTransferHint)
{
	auto Data = PDItemPresentation::MakeTooltipForLocation(this, Item, Location, Quickslot, GetOwningLocalPlayer(), SourceName);
	if (!QuickTransferHint.IsEmpty()) Data.ContextHint = QuickTransferHint;
	ApplyData(Item, Data);
}

void UPDItemTooltipWidget::ApplyData(const FPDItemInstance& Item, const FPDItemTooltipData& Data)
{
	Text_Name->SetText(Data.Name);
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);
	if (auto* Icon = Cast<UImage>(GetWidgetFromName(TEXT("Image_Item"))))
		PDItemPresentation::SetItemIcon(*Icon, PDItemPresentation::ResolveItemIcon(Definition));
	if (PDInventoryUI::GetPresentation(this).bTintTooltipNameByItemType)
	{
		if (!bNameTintApplied) AuthoredNameColor = Text_Name->GetColorAndOpacity();
		bNameTintApplied = true;
		Text_Name->SetColorAndOpacity(FSlateColor((PDInventoryUI::GetItemColor(Definition, this) * PDInventoryUI::GetPresentation(this).TooltipNameTintBoost).CopyWithNewOpacity(1.f)));
	}
	else
	{
		if (bNameTintApplied) Text_Name->SetColorAndOpacity(AuthoredNameColor);
		bNameTintApplied = false;
	}

	PDItemTooltip::SetOptionalText(Text_Rarity, Data.Category);
	PDItemTooltip::SetOptionalText(Text_Desc, Data.Description);
	auto SetText = [this](const TCHAR* Name, const FText& Value)
	{
		PDItemTooltip::SetOptionalText(Cast<UTextBlock>(GetWidgetFromName(Name)), Value);
	};
	auto Show = [this](const TCHAR* Name, const bool bVisible)
	{
		if (UWidget* Part = GetWidgetFromName(Name)) Part->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	};
	SetText(TEXT("Text_HealValue"), Data.HealAmount);
	SetText(TEXT("TooltipHealRowLabel"), PDInventoryUI::GetText(TEXT("Tooltip.HealLabel")));
	SetText(TEXT("TooltipUseTimeRowLabel"), PDInventoryUI::GetText(TEXT("Tooltip.UseTimeLabel")));
	SetText(TEXT("TooltipQuantityRowLabel"), PDInventoryUI::GetText(TEXT("Tooltip.QuantityLabel")));
	SetText(TEXT("TooltipWeightRowLabel"), PDInventoryUI::GetText(TEXT("Tooltip.WeightLabel")));
	SetText(TEXT("TooltipHintLabel"), Data.ContextHint);
	SetText(TEXT("Text_UseTimeValue"), Data.UseTime);
	SetText(TEXT("Text_QuantityValue"), Data.Quantity);
	SetText(TEXT("Text_WeightValue"), Data.TotalWeight);
	SetText(TEXT("Text_EquipmentStats"), Data.EquipmentStats);
	SetText(TEXT("Text_Tags"), Data.Tags);
	auto* StatList = Cast<UPanelWidget>(GetWidgetFromName(TEXT("TooltipStatList")));
	const bool bStatBars = StatList && StatRowClass;
	if (bStatBars) PDItemPresentation::ApplyStatLines(*this, StatList, StatRowClass, Data.StatLines);
	else if (StatList) StatList->SetVisibility(ESlateVisibility::Collapsed);
	// The bar list replaces the text effect rows; WBPs without it keep the old rows.
	Show(TEXT("TooltipHealRow"), !bStatBars && !Data.HealAmount.IsEmpty());
	Show(TEXT("TooltipUseTimeRow"), !bStatBars && !Data.UseTime.IsEmpty());
	Show(TEXT("Text_EquipmentStats"), !bStatBars && !Data.EquipmentStats.IsEmpty());
	Show(TEXT("TooltipEffectRuleSize"), !bStatBars);
	Show(TEXT("TooltipEffects"), bStatBars ? !Data.StatLines.IsEmpty()
		: !Data.HealAmount.IsEmpty() || !Data.UseTime.IsEmpty() || !Data.EquipmentStats.IsEmpty());
	Show(TEXT("TooltipHint"), !Data.ContextHint.IsEmpty());
	PDItemTooltip::SetOptionalText(Text_Stats, GetWidgetFromName(TEXT("Text_QuantityValue")) ? FText::GetEmpty() : Data.Stats);
	if (auto* Icon = Cast<UImage>(GetWidgetFromName(TEXT("Image_Category"))))
	{
		UTexture2D* Texture = PDItemPresentation::ResolveCategoryIcon(this, Definition);
		if (Texture) Icon->SetBrushFromTexture(Texture);
		Show(TEXT("TooltipCategoryIconSize"), Texture != nullptr);
	}
	Show(TEXT("TooltipCategoryRow"), !Data.Category.IsEmpty());
}

void UPDItemTooltipWidget::BeginEntrance()
{
	EntranceElapsed = 0.f;
	if (!AuthoredEntranceOpacity.IsSet()) AuthoredEntranceOpacity=GetRenderOpacity();
	const auto& Theme=*UPDUITheme::Get();
	SetRenderOpacity(AuthoredEntranceOpacity.GetValue()*(Theme.TooltipEntranceSeconds>0.f?Theme.TooltipStartOpacity:1.f));
	if (Theme.TooltipEntranceSeconds<=0.f) PDUIAccent::Paint(*this,TEXT("FX_Interaction"),0.f,0.f,1.f);
}

void UPDItemTooltipWidget::NativeDestruct()
{
	if (AuthoredEntranceOpacity.IsSet()) SetRenderOpacity(AuthoredEntranceOpacity.GetValue());
	EntranceElapsed=MAX_flt;
	PDUIAccent::Paint(*this,TEXT("FX_Interaction"),0.f,0.f,1.f);
	Super::NativeDestruct();
}

void UPDItemTooltipWidget::NativeTick(const FGeometry& MyGeometry, const float DeltaSeconds)
{
	Super::NativeTick(MyGeometry, DeltaSeconds);
	const auto& Theme=*UPDUITheme::Get();
	if (Theme.TooltipEntranceSeconds<=0.f || EntranceElapsed >= Theme.TooltipEntranceSeconds) return;
	EntranceElapsed = FMath::Min(Theme.TooltipEntranceSeconds, EntranceElapsed + FMath::Max(0.f, DeltaSeconds));
	const float Progress = EntranceElapsed / Theme.TooltipEntranceSeconds;
	SetRenderOpacity(AuthoredEntranceOpacity.Get(1.f)*FMath::Lerp(Theme.TooltipStartOpacity, 1.f, Progress * (2.f - Progress)));
	PDUIAccent::Paint(*this, TEXT("FX_Interaction"), 0.f, FMath::Sin(PI * Progress) * Theme.TooltipEntrancePulse, Progress);
}

FVector2D UPDItemTooltipWidget::CalculatePosition(const FVector2D MousePosition, const FVector2D TooltipSize, const FVector2D ViewportSize)
{
	const auto& Theme=*UPDUITheme::Get();
	const float Edge = FMath::Max(0.f,Theme.TooltipScreenMargin);
	const FVector2D Offset=Theme.TooltipCursorOffset;
	FVector2D Position = MousePosition + Offset;
	if (Position.X + TooltipSize.X > ViewportSize.X - Edge) Position.X = MousePosition.X - TooltipSize.X - Offset.X;
	if (Position.Y + TooltipSize.Y > ViewportSize.Y - Edge) Position.Y = MousePosition.Y - TooltipSize.Y - Offset.Y;
	Position.X = FMath::Clamp(Position.X, Edge, FMath::Max(Edge, ViewportSize.X - TooltipSize.X - Edge));
	Position.Y = FMath::Clamp(Position.Y, Edge, FMath::Max(Edge, ViewportSize.Y - TooltipSize.Y - Edge));
	return Position;
}

void UPDItemTooltipWidget::PositionAtCursor(const FVector2D MousePosition, const FVector2D ViewportSize)
{
	SetPositionInViewport(CalculatePosition(MousePosition, GetDesiredSize(), ViewportSize), false);
}
