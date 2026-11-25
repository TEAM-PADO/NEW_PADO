// Copyright PADO. All Rights Reserved.
#include "UI/Loading/PDPortalLoadingIndicator.h"

#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

class SPDPortalLoadingIndicator final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPDPortalLoadingIndicator) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		RegisterActiveTimer(1.f / 30.f, FWidgetActiveTimerDelegate::CreateSP(this, &SPDPortalLoadingIndicator::Advance));
	}

	void SetAppearance(float InSize, FLinearColor InColor)
	{
		Size = FMath::Clamp(InSize, 24.f, 256.f);
		Color = InColor;
		Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Size); }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
		FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const FVector2D Available = Geometry.GetLocalSize();
		const float Diameter = FMath::Min(Available.X, Available.Y);
		const FVector2D Center = Available * .5f;
		const FLinearColor Tint = Color * Style.GetColorAndOpacityTint();
		const ESlateDrawEffect Effect = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
		const auto Arc = [&](float Radius, float Aspect, float Axis, float Start, float Sweep, float Alpha)
		{
			TArray<FVector2D, TInlineAllocator<64>> Samples;
			constexpr int32 Steps = 48;
			for (int32 Index = 0; Index <= Steps; ++Index)
			{
				const float Angle = Start + Sweep * Index / Steps;
				const FVector2D P(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius * Aspect);
				Samples.Add(Center + FVector2D(P.X * FMath::Cos(Axis) - P.Y * FMath::Sin(Axis),
					P.X * FMath::Sin(Axis) + P.Y * FMath::Cos(Axis)) * Diameter);
			}
			const TArray<FVector2D> Points(Samples);
			FLinearColor Glow = Tint; Glow.A *= Alpha * .13f;
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, Effect, Glow, true, Diameter * .075f);
			FLinearColor Ink = Tint; Ink.A *= Alpha;
			FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), Points, Effect, Ink, true, FMath::Max(1.2f, Diameter * .018f));
		};
		// Interrupted, tilted rings make opposite rotation visible even at a small size.
		for (int32 Ring = 0; Ring < 3; ++Ring)
		{
			const float Rate = Ring == 1 ? -.88f : Ring == 0 ? .52f : 1.16f;
			const float Phase = static_cast<float>(FMath::Fmod(AnimationSeconds * Rate, 2. * PI)) + Ring * 1.7f;
			const float Radius = .43f - Ring * .085f;
			const float Aspect = Ring == 0 ? .84f : Ring == 1 ? .66f : .89f;
			const float Axis = Ring == 1 ? -.65f : .42f;
			Arc(Radius, Aspect, Axis, Phase, 4.2f, .88f);
			Arc(Radius, Aspect, Axis, Phase + 4.7f, .62f, .48f);
		}
		const float Pulse = .72f + .16f * static_cast<float>(FMath::Sin(AnimationSeconds * 1.7));
		Arc(.073f, 1.f, 0.f, 0.f, 2.f * PI, Pulse);
		return Layer + 2;
	}

private:
	EActiveTimerReturnType Advance(double, float DeltaTime)
	{
		AnimationSeconds += DeltaTime;
		Invalidate(EInvalidateWidgetReason::Paint);
		return EActiveTimerReturnType::Continue;
	}
	float Size = 88.f;
	double AnimationSeconds = 0.;
	FLinearColor Color = FLinearColor::White;
};

TSharedRef<SWidget> UPDPortalLoadingIndicator::RebuildWidget()
{
	SAssignNew(Portal, SPDPortalLoadingIndicator);
	ApplyAppearance();
	return Portal.ToSharedRef();
}

void UPDPortalLoadingIndicator::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	ApplyAppearance();
}

void UPDPortalLoadingIndicator::ApplyAppearance()
{
	if (Portal) Portal->SetAppearance(SymbolSize, FPDUIChromeBindings::ResolveColor(ColorRole, PortalColor, this).CopyWithNewOpacity(PortalColor.A));
}

void UPDPortalLoadingIndicator::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Portal.Reset();
}
