#include "UI/NPC/Widget/PDResearchProgressRing.h"
#include "Widgets/SLeafWidget.h"
#include "Rendering/DrawElements.h"

class SResearchProgressRing : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SResearchProgressRing) {} SLATE_END_ARGS()
	void Construct(const FArguments&) {}
	void Update(const UPDResearchProgressRing& Source)
	{
		const float NewDiameter = FMath::Max(24.f, Source.Diameter);
		const bool bSizeChanged = Diameter != NewDiameter;
		Diameter = NewDiameter;
		Thickness = FMath::Clamp(Source.Thickness, 1.f, Diameter / 8.f);
		Maximum = FMath::Clamp(Source.MaximumLevels, 1, 64);
		Completed = FMath::Clamp(Source.CompletedLevels, 0, Maximum);
		Gap = FMath::Clamp(Source.SegmentGapDegrees, 0.f, 180.f / Maximum);
		Empty = Source.EmptyColor; Progress = Source.ProgressColor; Focus = Source.FocusColor;
		bFocused = Source.bFocused;
		Invalidate(bSizeChanged ? EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint : EInvalidateWidgetReason::Paint);
	}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Diameter); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FVector2D Center = Geometry.GetLocalSize() * .5;
		const float Radius = FMath::Max(1.f, float(FMath::Min(Center.X, Center.Y)) - Thickness - 3.f);
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const auto Arc = [&](float Start, float End, float R, const FLinearColor& Color, float Width)
		{
			TArray<FVector2D> Points;
			const int32 Samples = FMath::Max(3, FMath::CeilToInt((End - Start) / 4.f));
			for (int32 I = 0; I <= Samples; ++I)
			{
				const float Angle = FMath::DegreesToRadians(FMath::Lerp(Start, End, float(I) / Samples));
				Points.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * R);
			}
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color * Tint, true, Width);
		};
		for (int32 I = 0; I < Maximum; ++I)
		{
			const float Start = -90.f + I * 360.f / Maximum + Gap * .5f;
			const float End = -90.f + (I + 1) * 360.f / Maximum - Gap * .5f;
			Arc(Start, End, Radius, I < Completed ? Progress : Empty, Thickness);
		}
		if (bFocused) Arc(-90.f, 270.f, Radius + Thickness + 1.f, Focus, 1.f);
		return Layer;
	}
private:
	float Diameter = 96.f, Thickness = 3.f, Gap = 7.f;
	int32 Completed = 0, Maximum = 5;
	FLinearColor Empty, Progress, Focus;
	bool bFocused = false;
};

TSharedRef<SWidget> UPDResearchProgressRing::RebuildWidget()
{
	SAssignNew(Ring, SResearchProgressRing); Ring->Update(*this); return Ring.ToSharedRef();
}
void UPDResearchProgressRing::SynchronizeProperties() { Super::SynchronizeProperties(); if (Ring) Ring->Update(*this); }
void UPDResearchProgressRing::SetProgress(int32 Completed, int32 Maximum)
{
	MaximumLevels = FMath::Max(1, Maximum); CompletedLevels = FMath::Clamp(Completed, 0, MaximumLevels);
	if (Ring) Ring->Update(*this);
}
void UPDResearchProgressRing::SetFocused(bool bValue) { bFocused = bValue; if (Ring) Ring->Update(*this); }
void UPDResearchProgressRing::ReleaseSlateResources(bool bReleaseChildren) { Super::ReleaseSlateResources(bReleaseChildren); Ring.Reset(); }
