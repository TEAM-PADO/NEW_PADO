#include "UI/Raid/PDRaidHUDWidget.h"
#include "Character/PDCharacterBase.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Rendering/DrawElements.h"
#include "UI/Raid/PDRaidHUDUMG.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

const APDCharacterBase* UPDRaidHUDWidget::GetDamageDirectionPawn() const
{
	const auto* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const auto* Player = GetOwningPlayer();
	const auto* Pawn = Player ? Cast<APDCharacterBase>(Player->GetPawn()) : nullptr;
	return Raid && Raid->HasMatchStarted() && !Raid->HasMatchEnded() && Pawn && Pawn->IsAlive() &&
		!Player->IsInState(NAME_Spectating) ? Pawn : nullptr;
}

bool UPDRaidHUDWidget::ShowDamageDirection(const FVector2D& WorldDirection)
{
	const APDCharacterBase* Pawn = GetDamageDirectionPawn();
	if (!Pawn || WorldDirection.IsNearlyZero() || DamageDirectionDuration <= 0.f) return false;

	if (DamageDirectionPawn.Get() != Pawn)
	{
		DamageDirections.Reset();
		DamageDirectionPawn = Pawn;
	}
	const FVector2D Direction = WorldDirection.GetSafeNormal();
	DamageDirections.RemoveAll([&Direction](const FDamageDirection& Entry)
	{
		return FVector2D::DotProduct(Entry.WorldDirection, Direction) >= .966; // 15 degrees
	});
	if (DamageDirections.Num() == 8) DamageDirections.RemoveAt(0);
	DamageDirections.Add({Direction, DamageDirectionDuration});
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
	return true;
}

void UPDRaidHUDWidget::AdvanceDamageDirections(float DeltaSeconds)
{
	if (DamageDirections.IsEmpty()) return;
	if (!DamageDirectionPawn.IsValid() || DamageDirectionPawn.Get() != GetDamageDirectionPawn())
	{
		DamageDirections.Reset();
		DamageDirectionPawn.Reset();
		return;
	}
	for (FDamageDirection& Entry : DamageDirections) Entry.Remaining -= DeltaSeconds;
	DamageDirections.RemoveAll([](const FDamageDirection& Entry) { return Entry.Remaining <= 0.f; });
}

int32 UPDRaidHUDWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, WidgetStyle, bParentEnabled);
	if (DamageDirections.IsEmpty() || !DamageDirectionPawn.IsValid() || DamageDirectionPawn.Get() != GetDamageDirectionPawn()) return Layer;

	const FVector2D Size = Geometry.GetLocalSize();
	const double ShortSide = FMath::Min(Size.X, Size.Y);
	if (ShortSide <= 1.0) return Layer;

	TRACE_CPUPROFILER_EVENT_SCOPE(PD_RaidHUD_DamageDirectionPaint);
	FVector ViewLocation;
	FRotator ViewRotation;
	GetOwningPlayer()->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const double Yaw = FMath::DegreesToRadians(ViewRotation.Yaw);
	FVector2D Forward;
	FMath::SinCos(&Forward.Y, &Forward.X, Yaw);
	const FVector2D Right(-Forward.Y, Forward.X);
	const FVector2D Center = Size * .5;
	const double Radius = ShortSide * .09;
	const FPaintGeometry Paint = Geometry.ToPaintGeometry();
	const float StrokeWidth = FMath::Max(2.f, static_cast<float>(ShortSide * .0033));
	const double HalfWidth = ShortSide * .027;
	const double TipHeight = ShortSide * .007;
	const double WingDepth = ShortSide * .0038;
	constexpr double Samples[] = {-1.0, -.73, -.43, -.15, 0.0, .15, .43, .73, 1.0};
	const FLinearColor BaseColor = DamageDirectionColor * WidgetStyle.GetColorAndOpacityTint();
	const float FadeDuration = DamageDirectionDuration * .75f;
	for (const FDamageDirection& Entry : DamageDirections)
	{
		const double Side = FVector2D::DotProduct(Entry.WorldDirection, Right);
		const double Ahead = FVector2D::DotProduct(Entry.WorldDirection, Forward);
		const FVector2D Outward(Side, -Ahead);
		const FVector2D Across(-Outward.Y, Outward.X);
		const FVector2D Anchor = Center + Outward * Radius;
		// Give Slate its point buffer directly, avoiding the extra double-precision array and conversion pass.
		TArray<FVector2f> Points;
		Points.SetNumUninitialized(UE_ARRAY_COUNT(Samples));
		// The wings bend inward. The center rises toward the source as part of the same stroke.
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const double Along = Samples[Index];
			const double Offset = Index == Points.Num() / 2 ? TipHeight : -WingDepth * FMath::Square(Along);
			Points[Index] = FVector2f(Anchor + Across * (HalfWidth * Along) + Outward * Offset);
		}
		const float Alpha = FMath::Clamp(Entry.Remaining / FadeDuration, 0.f, 1.f);
		FLinearColor Color = BaseColor;
		Color.A *= Alpha;
		FSlateDrawElement::MakeLines(Elements, Layer + 1, Paint, MoveTemp(Points), ESlateDrawEffect::None, Color, true, StrokeWidth);
	}
	return Layer + 1;
}

using namespace PDRaidHUDUMG;

void UPDRaidHUDWidget::RefreshCombat(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, float Scale, bool bPreview)
{
	if (auto* Kill = Find<UUserWidget>(this, TEXT("Hit_Kill")))
	{
		Show(Kill, KillFeedbackRemaining > 0.f);
		if (KillFeedbackRemaining > 0.f)
		{
			const float Remaining = FMath::Clamp(KillFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, KillFeedbackDuration), 0.f, 1.f);
			if (auto* Burst = Find<UImage>(Kill, TEXT("Image_KillBurst")))
			{
				if (auto* Material = Burst->GetDynamicMaterial())
					Material->SetScalarParameterValue(TEXT("KillProgress"), 1.f - Remaining);
			}
			FVector2D* Authored = AuthoredScales.Find(Kill);
			if (!Authored) Authored = &AuthoredScales.Add(Kill, Kill->GetRenderTransform().Scale);
			Kill->SetRenderScale(*Authored * FMath::Lerp(1.f, KillStartScale, Remaining));
			FLinearColor Color = KillMarkerColor; Color.A *= FMath::Min(1.f, KillFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, KillFadeSeconds));
			Kill->SetColorAndOpacity(Color);
		}
	}
	const auto MarkerColor = [this](EPDHitMarkerKind Kind)
	{
		return Kind == EPDHitMarkerKind::Head ? HeadshotMarkerColor : Kind == EPDHitMarkerKind::Blocked ? BlockedMarkerColor : HitMarkerColor;
	};
	const bool bHit = Data.HitFeedbackRemaining > 0.f;
	const EPDHitMarkerKind Kind = Data.HitMarkerKind;
	for (const auto& Part : { TPair<FName, EPDHitMarkerKind>(TEXT("Hit_Normal"), EPDHitMarkerKind::Penetrated),
		TPair<FName, EPDHitMarkerKind>(TEXT("Hit_Head"), EPDHitMarkerKind::Head),
		TPair<FName, EPDHitMarkerKind>(TEXT("Hit_Blocked"), EPDHitMarkerKind::Blocked) })
	{
		auto* Group = Find<UUserWidget>(this, *Part.Key.ToString());
		Show(Group, bHit && Kind == Part.Value);
		if (!Group || !bHit || Kind != Part.Value) continue;
		const float Progress = 1.f - Data.HitFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, GetHitMarkerSeconds(Kind));
		const float Pop = Kind == EPDHitMarkerKind::Blocked ? 1.f
			: 1.f + (Kind == EPDHitMarkerKind::Head ? HeadHitScaleBoost : NormalHitScaleBoost) * FMath::Sin(PI * FMath::Clamp(Progress, 0.f, 1.f));
		FVector2D* Authored = AuthoredScales.Find(Group);
		if (!Authored) Authored = &AuthoredScales.Add(Group, Group->GetRenderTransform().Scale);
		Group->SetRenderScale(*Authored * Pop);
		FLinearColor Color = MarkerColor(Kind);
		Color.A *= FMath::Min(1.f, Data.HitFeedbackRemaining / FMath::Max(UE_SMALL_NUMBER, HitFadeSeconds));
		Group->SetColorAndOpacity(Color);
	}

	auto* Canvas = Find<UCanvasPanel>(this, TEXT("Canvas_DamageNumbers"));
	if (!Canvas) return;
	const FVector2D Viewport = UWidgetLayoutLibrary::GetViewportSize(GetWorld());
	APlayerController* Owner = GetOwningPlayer();
	const int32 Count = !bPreview && Owner && DamageNumberClass && Viewport.X > 0.f && Viewport.Y > 0.f ? Data.DamageNumbers.Num() : 0;
	while (DamageNumberWidgets.Num() < Count)
	{
		auto* Number = CreateWidget<UUserWidget>(this, DamageNumberClass);
		if (!Number) break;
		auto* NumberSlot = Canvas->AddChildToCanvas(Number);
		NumberSlot->SetAutoSize(true);
		NumberSlot->SetAlignment(FVector2D(.5f, 1.f));
		DamageNumberWidgets.Add(Number);
	}
	FNumberFormattingOptions Decimal; Decimal.MinimumFractionalDigits = Decimal.MaximumFractionalDigits = 1;
	for (int32 I = 0; I < DamageNumberWidgets.Num(); ++I)
	{
		auto* Number = DamageNumberWidgets[I].Get();
		FVector2D Screen;
		const bool bProjected = I < Count && UGameplayStatics::ProjectWorldToScreen(Owner, Data.DamageNumbers[I].WorldLocation, Screen);
		Show(Number, bProjected);
		if (!bProjected) continue;
		const auto& Damage = Data.DamageNumbers[I];
		const float Age = 1.f - Damage.Remaining / FMath::Max(UE_SMALL_NUMBER,Damage.Duration);
		const FVector2D Local = Screen / Viewport * Geometry.GetLocalSize();
		if (auto* NumberSlot = Cast<UCanvasPanelSlot>(Number->Slot)) NumberSlot->SetPosition(Local - FVector2D(0.f, DamageNumberRise * Age * Scale));
		const FVector2D Authored = AuthoredScales.FindOrAdd(Number, Number->GetRenderTransform().Scale);
		Number->SetRenderScale(Authored * Scale);
		FLinearColor Color = MarkerColor(Damage.Kind);
		Color.A *= FMath::Clamp(Damage.Remaining / .25f, 0.f, 1.f);
		Number->SetColorAndOpacity(Color);
		for (const auto& Label : { TPair<FName, EPDHitMarkerKind>(TEXT("Text_Normal"), EPDHitMarkerKind::Penetrated),
			TPair<FName, EPDHitMarkerKind>(TEXT("Text_Head"), EPDHitMarkerKind::Head),
			TPair<FName, EPDHitMarkerKind>(TEXT("Text_Blocked"), EPDHitMarkerKind::Blocked) })
		{
			Text(Number, *Label.Key.ToString(), FText::AsNumber(Damage.Damage, &Decimal));
			Show(Number->GetWidgetFromName(Label.Key), Damage.Kind == Label.Value);
		}
	}
}
