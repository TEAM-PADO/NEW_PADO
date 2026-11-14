// Copyright PADO. All Rights Reserved.

#include "UI/Settings/Widget/PDSettingRowFrameWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/Common/PDUITheme.h"

void UPDSettingRowFrameWidget::NativePreConstruct()
{
	if (bApplyUITheme) UPDUITheme::Apply(this);
	Super::NativePreConstruct();
}

void UPDSettingRowFrameWidget::SetLabel(const FText& InLabel)
{
	Text_Label->SetText(InLabel);
}

void UPDSettingRowFrameWidget::SetHighlighted(const bool bHighlighted)
{
	AccentMotion.SetItemState(*this, false, bHighlighted, bHighlighted && !bWasHighlighted);
	bWasHighlighted = bHighlighted;
	if (auto* Border = Cast<UBorder>(GetWidgetFromName(TEXT("Border_Row"))))
	{
		if (!RestingBrush.IsSet()) RestingBrush = Border->Background;
		FSlateBrush Brush = RestingBrush.GetValue();
		if (bHighlighted)
		{
			Brush.OutlineSettings.Width = 2.f;
			Brush.OutlineSettings.Color = FSlateColor(FLinearColor::FromSRGBColor(FColor(237,230,219)));
			Brush.TintColor = FSlateColor(FLinearColor::FromSRGBColor(FColor(9,10,23)));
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
	if (auto* Image = Cast<UImage>(GetWidgetFromName(TEXT("FX_Interaction"))))
		if (Image->IsVisible())
			if (auto* Material = Image->GetDynamicMaterial())
				Material->SetScalarParameterValue(TEXT("CornerRadius"), Image->GetCachedGeometry().GetAbsoluteSize().Y * .5f);
	return Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, Style, bParentEnabled);
}
