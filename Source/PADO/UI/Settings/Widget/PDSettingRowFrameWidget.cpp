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
	PDUIAccent::UseSurfaceGeometry(*this, TEXT("FX_Interaction"));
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
		Border->SetBrush(bHighlighted ? HighlightedBrush : RestingBrush.GetValue());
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
