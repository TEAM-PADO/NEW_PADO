// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDItemTooltipWidget.h"

#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDUIAccentMotion.h"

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
	const FPDItemTooltipData Data = PDItemPresentation::MakeTooltip(this, Item, Quickslot, GetOwningLocalPlayer());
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
		if (bApplyUITheme) Text_Name->SetColorAndOpacity(FSlateColor(PDInventoryUI::GetTheme(this).Foreground));
		else if (bNameTintApplied) Text_Name->SetColorAndOpacity(AuthoredNameColor);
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
	SetText(TEXT("TooltipHintLabel"), PDInventoryUI::GetText(TEXT("Tooltip.ContextHint")));
	SetText(TEXT("Text_UseTimeValue"), Data.UseTime);
	SetText(TEXT("Text_QuantityValue"), Data.Quantity);
	SetText(TEXT("Text_WeightValue"), Data.TotalWeight);
	SetText(TEXT("Text_EquipmentStats"), Data.EquipmentStats);
	Show(TEXT("TooltipHealRow"), !Data.HealAmount.IsEmpty());
	Show(TEXT("TooltipUseTimeRow"), !Data.UseTime.IsEmpty());
	Show(TEXT("TooltipEffects"), !Data.HealAmount.IsEmpty() || !Data.UseTime.IsEmpty() || !Data.EquipmentStats.IsEmpty());
	Show(TEXT("TooltipHint"), bShowContextHint);
	PDItemTooltip::SetOptionalText(Text_Stats, GetWidgetFromName(TEXT("Text_QuantityValue")) ? FText::GetEmpty() : Data.Stats);
	if (auto* Icon = Cast<UImage>(GetWidgetFromName(TEXT("Image_Category"))))
	{
		UTexture2D* Texture = PDItemPresentation::ResolveCategoryIcon(this, Definition);
		if (Texture) Icon->SetBrushFromTexture(Texture);
		Show(TEXT("TooltipCategoryIconSize"), Texture != nullptr);
	}
}

void UPDItemTooltipWidget::BeginEntrance()
{
	EntranceElapsed = 0.f;
	SetRenderOpacity(.45f);
}

void UPDItemTooltipWidget::NativeTick(const FGeometry& MyGeometry, const float DeltaSeconds)
{
	Super::NativeTick(MyGeometry, DeltaSeconds);
	if (EntranceElapsed >= .12f) return;
	EntranceElapsed = FMath::Min(.12f, EntranceElapsed + FMath::Max(0.f, DeltaSeconds));
	const float Progress = EntranceElapsed / .12f;
	SetRenderOpacity(FMath::Lerp(.45f, 1.f, Progress * (2.f - Progress)));
	PDUIAccent::Paint(*this, TEXT("FX_Interaction"), 0.f, FMath::Sin(PI * Progress) * .4f, Progress);
}

FVector2D UPDItemTooltipWidget::CalculatePosition(const FVector2D MousePosition, const FVector2D TooltipSize, const FVector2D ViewportSize)
{
	constexpr float Edge = 8.f;
	const FVector2D Offset(16.f, 18.f);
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
