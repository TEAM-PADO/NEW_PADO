#include "UI/Common/PDUIAccentMotion.h"
#include "UI/Common/PDUITheme.h"

#include "Blueprint/UserWidget.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Widgets/SWidget.h"
#include "Rendering/DrawElements.h"

void PDUIAccent::UseSurfaceGeometry(UUserWidget& Owner, const FName ImageName)
{
	if (auto* Image = Cast<UImage>(Owner.GetWidgetFromName(ImageName)))
	{
		FSlateBrush Brush = Image->GetBrush();
		Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
		Image->SetBrush(Brush);
	}
}

int32 PDUIAccent::PaintSurface(const UUserWidget& Owner, const FName ImageName, const FGeometry& Root,
	const FGeometry& Surface, const FSlateBrush& SurfaceBrush, FSlateWindowElementList& Elements,
	const int32 Layer, const FWidgetStyle& Style, const bool bEnabled, const float FallbackCornerRatio)
{
	const auto* Image = Cast<UImage>(Owner.GetWidgetFromName(ImageName));
	if (!bEnabled || !Image || !Image->IsVisible()) return Layer;
	const FVector2D LocalSize = Surface.GetLocalSize();
	if (LocalSize.X <= 0.f || LocalSize.Y <= 0.f) return Layer;
	const FVector2D PixelSize = Surface.GetAbsoluteSize();
	const float Scale = PixelSize.Y / LocalSize.Y;
	float Outset = 0.f;
	float Radius = PixelSize.Y * FallbackCornerRatio;
	// Quiet states can suppress their fill while retaining the authored contour.
	// Keep that contour during hover entry, release and keyboard transitions too.
	const auto& Outline = SurfaceBrush.OutlineSettings;
	const float FixedRadius = FMath::Min(FMath::Min(Outline.CornerRadii.X, Outline.CornerRadii.Y),
		FMath::Min(Outline.CornerRadii.Z, Outline.CornerRadii.W));
	if (SurfaceBrush.DrawAs == ESlateBrushDrawType::RoundedBox ||
		(SurfaceBrush.DrawAs == ESlateBrushDrawType::NoDrawType &&
		 Outline.RoundingType == ESlateBrushRoundingType::FixedRadius && FixedRadius > 0.f))
	{
		Radius = Outline.RoundingType == ESlateBrushRoundingType::HalfHeightRadius
			? FMath::Min(PixelSize.X, PixelSize.Y) * .5f
			: FixedRadius * Scale;
	}
	if (auto* Material = Cast<UMaterialInstanceDynamic>(Image->GetBrush().GetResourceObject()))
	{
		// Read the saved preset, never the scaled value written by the preceding paint.
		if (Material->Parent)
			Material->Parent->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SurfaceOutset")), Outset);
		Outset = FMath::Max(0.f, Outset);
		Material->SetScalarParameterValue(TEXT("SurfaceOutset"), Outset * Scale);
		if(Outset>0.f && Material->Parent)
			for(const FName Parameter:{FName(TEXT("OutlineOffset")),FName(TEXT("OutlineWidth")),FName(TEXT("GlowWidth")),FName(TEXT("SurfaceGap"))})
			{
				float AuthoredValue=0.f;
				if(Material->Parent->GetScalarParameterValue(FMaterialParameterInfo(Parameter),AuthoredValue))
					Material->SetScalarParameterValue(Parameter,AuthoredValue*Scale);
			}
		Material->SetScalarParameterValue(TEXT("CornerRadius"), FMath::Clamp(Radius, 0.f, float(FMath::Min(PixelSize.X, PixelSize.Y) * .5f)));
	}
	const FVector2D Position = Root.AbsoluteToLocal(Surface.LocalToAbsolute(FVector2D(-Outset)));
	const FVector2D Size = Root.AbsoluteToLocal(Surface.LocalToAbsolute(LocalSize + FVector2D(Outset))) - Position;
	FSlateBrush Brush = Image->GetBrush();
	Brush.DrawAs = ESlateBrushDrawType::Image;
	FLinearColor Tint = Style.GetColorAndOpacityTint() * Image->GetColorAndOpacity() * Brush.GetTint(Style);
	Tint.A *= Image->GetRenderOpacity();
	FSlateDrawElement::MakeBox(Elements, Layer + 1, Root.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
		&Brush, ESlateDrawEffect::None, Tint);
	return Layer + 1;
}

void PDUIAccent::Paint(UUserWidget& Owner, const FName ImageName, const float Focus, const float Pulse, const float Phase)
{
	Paint(Cast<UImage>(Owner.GetWidgetFromName(ImageName)), Focus, Pulse, Phase);
}

void PDUIAccent::Paint(UImage* Image, const float Focus, const float Pulse, const float Phase)
{
	if (!Image) return;
	const bool bVisible = Focus > .001f || Pulse > .001f;
	const auto Visibility = bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (Image->GetVisibility() != Visibility) Image->SetVisibility(Visibility);
	if (!bVisible) return;
	if (auto* Material = Image->GetDynamicMaterial())
	{
		Material->SetScalarParameterValue(TEXT("Focus"), FMath::Clamp(Focus, 0.f, 1.f));
		Material->SetScalarParameterValue(TEXT("Pulse"), FMath::Clamp(Pulse, 0.f, 1.f));
		Material->SetScalarParameterValue(TEXT("Phase"), FMath::Clamp(Phase, 0.f, 1.f));
	}
}

void FPDUIAccentMotion::SetItemState(UUserWidget& Owner, const bool bSelected, const bool bAttention, const bool bPulse)
{
	if (auto* Image = Cast<UImage>(Owner.GetWidgetFromName(ImageName)))
		if (auto* Material = Image->GetDynamicMaterial())
		{
			Material->SetScalarParameterValue(TEXT("Selected"), bSelected ? 1.f : 0.f);
			Material->SetScalarParameterValue(TEXT("Attention"), bAttention ? 1.f : 0.f);
		}
	SetTarget(Owner, bSelected || bAttention, bPulse);
}

void FPDUIAccentMotion::SetTarget(UUserWidget& Owner, const bool bFocused, const bool bPulse)
{
	const float NewTarget = bFocused ? 1.f : 0.f;
	if (!Owner.GetWidgetFromName(ImageName)) return;
	const auto* Theme = UPDUITheme::Resolve(&Owner);
	Duration = FMath::Max(UE_SMALL_NUMBER, Theme->InteractionDuration);
	FocusSpeed = FMath::Max(UE_SMALL_NUMBER, Theme->InteractionFocusSpeed);
	if (!bPulse && Elapsed >= Duration && FMath::IsNearlyEqual(Target, NewTarget, .001f) && FMath::IsNearlyEqual(Level, NewTarget, .001f)) return;
	Target = NewTarget;
	if (bPulse) Elapsed = 0.f;
	if (Timer.IsValid()) return;
	if (auto Slate = Owner.GetCachedWidget())
	{
		const TWeakObjectPtr<UUserWidget> WeakOwner(&Owner);
		Timer = Slate->RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda(
			[this, WeakOwner](double, float DeltaSeconds)
			{
				auto* Widget = WeakOwner.Get();
				if (!Widget) return EActiveTimerReturnType::Stop;
				Advance(*Widget, DeltaSeconds);
				if (Elapsed < Duration || !FMath::IsNearlyEqual(Level, Target, .001f)) return EActiveTimerReturnType::Continue;
				Timer.Reset();
				return EActiveTimerReturnType::Stop;
			}));
	}
	else
	{
		// Initial selection may be supplied before the authored Slate tree is cached.
		Level = Target;
		Elapsed = Duration;
		PDUIAccent::Paint(Owner, ImageName, Level, 0.f, 1.f);
	}
}

void FPDUIAccentMotion::Advance(UUserWidget& Owner, const float DeltaSeconds)
{
	Elapsed = FMath::Min(Duration, Elapsed + FMath::Max(0.f, DeltaSeconds));
	Level = FMath::FInterpConstantTo(Level, Target, FMath::Max(0.f, DeltaSeconds), FocusSpeed);
	const float Phase = Duration > 0.f ? Elapsed / Duration : 1.f;
	PDUIAccent::Paint(Owner, ImageName, Level, FMath::Sin(PI * Phase), Phase);
}

void FPDUIAccentMotion::Reset(UUserWidget& Owner)
{
	if (auto Handle = Timer.Pin())
		if (auto Slate = Owner.GetCachedWidget()) Slate->UnRegisterActiveTimer(Handle.ToSharedRef());
	Timer.Reset();
	Level = Target = 0.f;
	Elapsed = MAX_flt;
	PDUIAccent::Paint(Owner, ImageName, 0.f, 0.f, 1.f);
}
