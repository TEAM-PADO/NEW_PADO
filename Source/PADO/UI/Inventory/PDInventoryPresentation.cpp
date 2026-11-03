// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryPresentation.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"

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
			if (auto* Text = Cast<UTextBlock>(Target))
			{
				if (Value.bOverrideFont) Text->SetFont(Value.Font);
				if (Value.bOverrideTextColor) Text->SetColorAndOpacity(Value.TextColor);
			}
			if (auto* Border = Cast<UBorder>(Target))
			{
				if (Value.bOverrideBrush) Border->SetBrush(Value.Brush);
				if (Value.bOverrideBrushColor) Border->SetBrushColor(Value.BrushColor);
			}
		}
	}
}
