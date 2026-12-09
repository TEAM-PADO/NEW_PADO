// Copyright PADO. All Rights Reserved.
#include "UI/Common/PDProgressBar.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

class SPDProgressBar final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPDProgressBar) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&) { SetCanTick(false); }

	void Apply(const FPDProgressBarStyle& InStyle, const float InPercent, const float InPreview)
	{
		Style = InStyle;
		Preview = InPreview;
		SetTarget(InPercent);
		Invalidate(EInvalidateWidgetReason::LayoutAndVolatility);
	}

	void SetTarget(const float InPercent)
	{
		Target = FMath::Clamp(InPercent, 0.f, 1.f);
		if (Style.FillSpeed <= 0.f || !bHasDisplayed)
		{
			Displayed = Target;
			bHasDisplayed = true;
		}
		else if (!FMath::IsNearlyEqual(Displayed, Target) && !Timer.IsValid())
		{
			Timer = RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SPDProgressBar::Advance));
		}
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	void SetPreview(const float InPreview) { Preview = InPreview; Invalidate(EInvalidateWidgetReason::Paint); }
	void SetFill(const FLinearColor& Color) { Style.FillColor = Color; Invalidate(EInvalidateWidgetReason::Paint); }
	void Snap() { Displayed = Target; Invalidate(EInvalidateWidgetReason::Paint); }

	virtual FVector2D ComputeDesiredSize(float) const override { return Style.DesiredSize; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override
	{
		const FVector2D Size = Geometry.GetLocalSize();
		if (Size.X <= 0.f || Size.Y <= 0.f) return Layer;
		const float Opacity = WidgetStyle.GetColorAndOpacityTint().A;
		const auto Faded = [Opacity](FLinearColor C) { C.A *= Opacity; return C; };
		const float Radius = FMath::Min(Style.CornerRadius, float(Size.Y * .5f));
		const auto Box = [&](float X0, float X1, float Y0, float Y1, const FLinearColor& Color, int32 InLayer, float Outline = 0.f, FLinearColor OutlineColor = FLinearColor::Transparent)
		{
			const float W = X1 - X0, H = Y1 - Y0;
			if (W <= .01f || H <= .01f || (Color.A <= 0.f && Outline <= 0.f)) return;
			const float R = FMath::Min(Radius, FMath::Min(W, H) * .5f);
			const FSlateRoundedBoxBrush Brush = Outline > 0.f
				? FSlateRoundedBoxBrush(FLinearColor::White, R, Faded(OutlineColor), Outline)
				: FSlateRoundedBoxBrush(FLinearColor::White, R);
			FSlateDrawElement::MakeBox(Out, InLayer, Geometry.ToPaintGeometry(FVector2D(W, H), FSlateLayoutTransform(FVector2D(X0, Y0))),
				&Brush, ESlateDrawEffect::None, Faded(Color));
		};

		// 칸으로 나누면 각 칸을 따로 그려 칸 사이가 비어 보이게 한다.
		const int32 Count = Style.Segments >= 2 ? Style.Segments : 1;
		const float Gap = Count > 1 ? FMath::Min(Style.SegmentGap, float(Size.X / Count * .5f)) : 0.f;
		const float Cell = (Size.X - Gap * (Count - 1)) / Count;
		const bool bLow = Style.LowThreshold > 0.f && Displayed <= Style.LowThreshold;
		const FLinearColor Fill = bLow ? Style.LowColor : Style.FillColor;
		const bool bCompare = Preview >= 0.f && !FMath::IsNearlyEqual(Preview, Displayed, .001f);
		const float Preview01 = FMath::Clamp(Preview, 0.f, 1.f);
		const float Base = bCompare ? FMath::Min(Displayed, Preview01) : Displayed;
		const float CompareEnd = bCompare ? FMath::Max(Displayed, Preview01) : Base;
		const FLinearColor CompareColor = Preview01 > Displayed ? Style.IncreaseColor : Style.DecreaseColor;
		const float Outline = Style.OutlineColor.A > 0.f ? Style.OutlineWidth : 0.f;

		for (int32 I = 0; I < Count; ++I)
		{
			const float X0 = I * (Cell + Gap), X1 = X0 + Cell;
			Box(X0, X1, 0.f, Size.Y, Style.TrackColor, Layer, Outline, Style.OutlineColor);
			// 채움은 바 전체 길이 기준 비율을 칸 안으로 잘라 그린다.
			const auto Span = [&](float From, float To, const FLinearColor& Color)
			{
				const float A = FMath::Max(X0, From * Size.X), B = FMath::Min(X1, To * Size.X);
				if (B > A) Box(A, B, 0.f, Size.Y, Color, Layer + 1);
				if (B > A && Style.HighlightStrength > 0.f)
				{
					FLinearColor Shine = FLinearColor::White;
					Shine.A = Style.HighlightStrength;
					Box(A, B, 0.f, FMath::Max(1.f, float(Size.Y * .4f)), Shine, Layer + 2);
				}
			};
			Span(0.f, Base, Fill);
			if (bCompare) Span(Base, CompareEnd, CompareColor);
		}
		if (Style.HeadWidth > 0.f && Displayed > 0.f && Displayed < 1.f)
		{
			const float X = Displayed * Size.X;
			Box(FMath::Max(0.f, X - Style.HeadWidth), X, 0.f, Size.Y, Style.HeadColor, Layer + 3);
		}
		return Layer + 3;
	}

private:
	EActiveTimerReturnType Advance(double, float DeltaTime)
	{
		Displayed = FMath::FInterpConstantTo(Displayed, Target, DeltaTime, FMath::Max(Style.FillSpeed, .01f));
		Invalidate(EInvalidateWidgetReason::Paint);
		if (!FMath::IsNearlyEqual(Displayed, Target)) return EActiveTimerReturnType::Continue;
		Timer.Reset();
		return EActiveTimerReturnType::Stop;
	}

	FPDProgressBarStyle Style;
	float Target = 0.f;
	float Displayed = 0.f;
	float Preview = -1.f;
	bool bHasDisplayed = false;
	TSharedPtr<FActiveTimerHandle> Timer;
};

TSharedRef<SWidget> UPDProgressBar::RebuildWidget()
{
	Bar = SNew(SPDProgressBar);
	return Bar.ToSharedRef();
}

void UPDProgressBar::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	if (Bar) Bar->Apply(Style, Percent, PreviewPercent);
}

void UPDProgressBar::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Bar.Reset();
}

void UPDProgressBar::SetPercent(const float InPercent)
{
	const float Clamped = FMath::Clamp(InPercent, 0.f, 1.f);
	if (FMath::IsNearlyEqual(Percent, Clamped) && Bar) return;
	Percent = Clamped;
	if (Bar) Bar->SetTarget(Percent);
}

void UPDProgressBar::SetPreviewPercent(const float InPercent)
{
	if (FMath::IsNearlyEqual(PreviewPercent, InPercent)) return;
	PreviewPercent = InPercent;
	if (Bar) Bar->SetPreview(PreviewPercent);
}

void UPDProgressBar::SetFillColor(const FLinearColor InColor)
{
	if (Style.FillColor.Equals(InColor)) return;
	Style.FillColor = InColor;
	if (Bar) Bar->SetFill(InColor);
}

void UPDProgressBar::SnapToTarget()
{
	if (Bar) Bar->Snap();
}

#if WITH_EDITOR
const FText UPDProgressBar::GetPaletteCategory()
{
	return NSLOCTEXT("PDProgressBar", "Palette", "PADO");
}
#endif
