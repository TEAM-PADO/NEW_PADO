#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Raid/PDRaidHUDUMG.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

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
