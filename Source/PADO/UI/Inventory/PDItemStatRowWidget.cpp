// Copyright PADO. All Rights Reserved.
#include "UI/Inventory/PDItemStatRowWidget.h"

#include "Components/TextBlock.h"
#include "UI/Common/PDProgressBar.h"
#include "UI/Inventory/PDItemPresentationData.h"

void UPDItemStatRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (Bar_Stat) AuthoredFillColor = Bar_Stat->Style.FillColor;
}

void UPDItemStatRowWidget::SetStat(const FPDItemStatLine& Line)
{
	Text_Label->SetText(Line.Label);
	if (Text_Value)
	{
		Text_Value->SetText(Line.Value);
		Text_Value->SetVisibility(Line.Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (!Bar_Stat) return;
	if (!Line.HasBar())
	{
		Bar_Stat->SetVisibility(ESlateVisibility::Hidden);
		return;
	}
	const int32 Steps = FMath::Max(0, Line.Steps);
	if (Bar_Stat->Style.Segments != (Steps >= 2 ? Steps : 0))
	{
		Bar_Stat->Style.Segments = Steps >= 2 ? Steps : 0;
		Bar_Stat->SynchronizeProperties();
	}
	const float Percent = Steps > 0 ? float(FMath::Clamp(Line.FilledSteps, 0, Steps)) / float(Steps) : FMath::Clamp(Line.Fraction, 0.f, 1.f);
	Bar_Stat->SetFillColor(Line.bHighlight && HighlightFillColor.A > 0.f ? HighlightFillColor : AuthoredFillColor);
	Bar_Stat->SetPreviewPercent(-1.f);
	Bar_Stat->SetPercent(Percent);
	Bar_Stat->SnapToTarget();
	Bar_Stat->SetVisibility(ESlateVisibility::HitTestInvisible);
}
