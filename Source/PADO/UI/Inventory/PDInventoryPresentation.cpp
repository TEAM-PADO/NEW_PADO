// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryPresentation.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "UI/Common/PDButtonBase.h"

namespace
{
	void TintBrush(FSlateBrush& Brush, const FLinearColor* Fill, const FLinearColor* Outline)
	{
		if (Fill)
			Brush.TintColor = Fill->CopyWithNewOpacity(Brush.TintColor.GetSpecifiedColor().A);
		if (Outline)
			Brush.OutlineSettings.Color = Outline->CopyWithNewOpacity(Brush.OutlineSettings.Color.GetSpecifiedColor().A);
	}
}

FLinearColor UPDInventoryPresentation::GetSelectionOutlineColor(const FLinearColor& Fallback) const
{
	const FLinearColor* Color = ChromeColors.Find(EPDInventoryChromeColor::Selection);
	return Color ? *Color : Fallback;
}

void UPDInventoryPresentation::ApplyAppearance(UUserWidget& Widget) const
{
	if (!Widget.WidgetTree) return;
	for (const FPDInventoryPartAppearance& Part : Appearance)
	{
		if (!Part.WidgetClass || !Widget.IsA(Part.WidgetClass)) continue;
		for (const FPDInventoryWidgetAppearance& Value : Part.Widgets)
		{
			UWidget* Target = Widget.GetWidgetFromName(Value.WidgetName);
			if (!Target || Target->GetTypedOuter<UWidgetTree>() != Widget.WidgetTree) continue;
			const FLinearColor* Fill = Value.FillColorRole == EPDInventoryChromeColor::None ? nullptr : ChromeColors.Find(Value.FillColorRole);
			const FLinearColor* Outline = Value.OutlineColorRole == EPDInventoryChromeColor::None ? nullptr : ChromeColors.Find(Value.OutlineColorRole);
			if (auto* Text = Cast<UTextBlock>(Target))
			{
				if (Value.bOverrideFont) Text->SetFont(Value.Font);
				if (Value.bOverrideTextColor) Text->SetColorAndOpacity(Value.TextColor);
			}
			else if (auto* Border = Cast<UBorder>(Target))
			{
				if (Value.bOverrideBrush || Fill || Outline)
				{
					FSlateBrush Brush = Value.bOverrideBrush ? Value.Brush : Border->Background;
					TintBrush(Brush, Fill, Outline);
					Border->SetBrush(Brush);
				}
				if (Value.bOverrideBrushColor) Border->SetBrushColor(Value.BrushColor);
			}
			else if (auto* Button = Cast<UPDButtonBase>(Target); Button && Value.ButtonStyle)
			{
				Button->SetPresentationStyle(Value.ButtonStyle);
			}
			else if (auto* Search = Cast<UEditableTextBox>(Target); Search && (Fill || Outline))
			{
				// UE 5.8 Slate retains the argument address, so use the input widget's own style storage.
				auto& Style = const_cast<FEditableTextBoxStyle&>(Search->GetWidgetStyle());
				TintBrush(Style.BackgroundImageNormal, Fill, Outline);
				TintBrush(Style.BackgroundImageHovered, Fill, Outline);
				TintBrush(Style.BackgroundImageFocused, Fill, ChromeColors.Find(EPDInventoryChromeColor::Selection));
				TintBrush(Style.BackgroundImageReadOnly, Fill, Outline);
				Search->SetWidgetStyle(Style);
			}
		}
	}
}
