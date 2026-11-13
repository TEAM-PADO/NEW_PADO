#include "UI/Common/PDUIAccentMotion.h"

#include "Blueprint/UserWidget.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Widgets/SWidget.h"

void PDUIAccent::Paint(UUserWidget& Owner, const FName ImageName, const float Focus, const float Pulse, const float Phase)
{
	auto* Image = Cast<UImage>(Owner.GetWidgetFromName(ImageName));
	if (!Image) return;
	const bool bVisible = Focus > .001f || Pulse > .001f;
	Image->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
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
	if (auto* Image = Cast<UImage>(Owner.GetWidgetFromName(TEXT("FX_Interaction"))))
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
	if (!Owner.GetWidgetFromName(TEXT("FX_Interaction"))) return;
	if (!bPulse && Elapsed >= .32f && FMath::IsNearlyEqual(Target, NewTarget, .001f) && FMath::IsNearlyEqual(Level, NewTarget, .001f)) return;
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
				return Elapsed < .32f || !FMath::IsNearlyEqual(Level, Target, .001f)
					? EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
			}));
	}
	else
	{
		// Initial selection may be supplied before the authored Slate tree is cached.
		Level = Target;
		Elapsed = .32f;
		PDUIAccent::Paint(Owner, TEXT("FX_Interaction"), Level, 0.f, 1.f);
	}
}

void FPDUIAccentMotion::Advance(UUserWidget& Owner, const float DeltaSeconds)
{
	Elapsed = FMath::Min(.32f, Elapsed + FMath::Max(0.f, DeltaSeconds));
	Level = FMath::FInterpConstantTo(Level, Target, FMath::Max(0.f, DeltaSeconds), 10.f);
	const float Phase = Elapsed / .32f;
	PDUIAccent::Paint(Owner, TEXT("FX_Interaction"), Level, FMath::Sin(PI * Phase), Phase);
}

void FPDUIAccentMotion::Reset(UUserWidget& Owner)
{
	if (auto Handle = Timer.Pin())
		if (auto Slate = Owner.GetCachedWidget()) Slate->UnRegisterActiveTimer(Handle.ToSharedRef());
	Timer.Reset();
	Level = Target = 0.f;
	Elapsed = .32f;
	PDUIAccent::Paint(Owner, TEXT("FX_Interaction"), 0.f, 0.f, 1.f);
}
