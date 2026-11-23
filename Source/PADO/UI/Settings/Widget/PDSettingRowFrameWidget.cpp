// Copyright PADO. All Rights Reserved.

#include "UI/Settings/Widget/PDSettingRowFrameWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"

void UPDSettingRowFrameWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	PDUIAccent::UseSurfaceGeometry(*this, TEXT("FX_Interaction"));
}

void UPDSettingRowFrameWidget::SetLabel(const FText& InLabel)
{
	Text_Label->SetText(InLabel);
}

void UPDSettingRowFrameWidget::SetHighlighted(const bool bHighlighted, const bool bShowOutline)
{
	const bool bFocused = bHighlighted && bShowOutline;
	AccentMotion.SetItemState(*this, false, bFocused, bFocused && !bWasHighlighted);
	bWasHighlighted = bFocused;
	if (auto* Border = Cast<UBorder>(GetWidgetFromName(TEXT("Border_Row"))))
	{
		if (!RestingBrush.IsSet()) RestingBrush = Border->Background;
		FSlateBrush Brush = bHighlighted ? HighlightedBrush : RestingBrush.GetValue();
		if (bHighlighted)
		{
			const FLinearColor Fill = Brush.TintColor.GetSpecifiedColor();
			const FLinearColor Outline = Brush.OutlineSettings.Color.GetSpecifiedColor();
			if (HighlightedFillRole != EPDUIChromeColor::None)
				Brush.TintColor = FPDUIChromeBindings::ResolveColor(HighlightedFillRole, Fill, this).CopyWithNewOpacity(Fill.A);
			if (!bShowOutline)
				Brush.OutlineSettings = RestingBrush->OutlineSettings;
			else if (HighlightedOutlineRole != EPDUIChromeColor::None)
				Brush.OutlineSettings.Color = FPDUIChromeBindings::ResolveColor(HighlightedOutlineRole, Outline, this).CopyWithNewOpacity(Outline.A);
		}
		Border->SetBrush(Brush);
	}
}

void UPDSettingRowFrameWidget::NativeDestruct()
{
	AccentMotion.Reset(*this);
	bWasHighlighted = false;
	Super::NativeDestruct();
}

int32 UPDSettingRowFrameWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry,
	const FSlateRect& CullingRect, FSlateWindowElementList& Elements, const int32 Layer,
	const FWidgetStyle& Style, const bool bParentEnabled) const
{
	const int32 Painted = Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, Style, bParentEnabled);
	const auto* Border = Cast<UBorder>(GetWidgetFromName(TEXT("Border_Row")));
	return Border ? PDUIAccent::PaintSurface(*this, TEXT("FX_Interaction"), Geometry,
		Border->GetPaintSpaceGeometry(), Border->Background, Elements, Painted, Style, bParentEnabled && GetIsEnabled()) : Painted;
}
