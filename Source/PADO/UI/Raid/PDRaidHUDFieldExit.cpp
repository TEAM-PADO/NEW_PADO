#include "UI/Raid/PDRaidHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Character/PDCharacterBase.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Core/Raid/PDFieldExitGate.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/Raid/PDRaidHUDUMG.h"

void UPDRaidHUDWidget::BindFieldExitStatusAnchor()
{
	const FName AnchorName(TEXT("FieldExitStatusAnchor"));
	FieldExitStatusAnchor = GetWidgetFromName(AnchorName);
	if (FieldExitStatusAnchor) return;
	// 나침반 묶음 아래에 한 줄 자리를 만든다. 나침반이 숨으면 함께 숨는다.
	if (auto* Compass = PDRaidHUDUMG::Find<UCanvasPanel>(this, TEXT("Group_Compass_Canvas")); Compass && WidgetTree)
	{
		FieldExitStatusAnchor = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), AnchorName);
		FieldExitStatusAnchor->SetVisibility(ESlateVisibility::HitTestInvisible);
		auto* AnchorSlot = Compass->AddChildToCanvas(FieldExitStatusAnchor);
		AnchorSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 0.f));
		AnchorSlot->SetOffsets(FMargin(0.f, FieldExitStatusTop, 0.f, 32.f));
	}
}

void UPDRaidHUDWidget::RefreshFieldExitStatus(const APDCharacterBase* Viewer)
{
	UWorld* World = GetWorld();
	if (!Viewer || !World || !FieldExitStatusAnchor)
	{
		FieldExitStatus.Reset();
		return;
	}
	// 충전·열림 중인 탈출구 가운데 가장 가까운 하나만 알린다. 팀원이 연 먼 탈출구도 포함한다.
	const FVector From = Viewer->GetActorLocation();
	FPDFieldExitStatus Nearest;
	double NearestDistanceSquared = TNumericLimits<double>::Max();
	for (TActorIterator<APDFieldExitGate> It(World); It; ++It)
	{
		const FPDFieldExitStatus Status = It->GetStatus();
		if (Status.Phase != EPDFieldExitPhase::Charging && Status.Phase != EPDFieldExitPhase::Open) continue;
		const double DistanceSquared = FVector::DistSquared(From, It->GetActorLocation());
		if (DistanceSquared >= NearestDistanceSquared) continue;
		Nearest = Status;
		NearestDistanceSquared = DistanceSquared;
	}
	if (Nearest.Phase == EPDFieldExitPhase::Idle)
	{
		FieldExitStatus.Reset();
		return;
	}

	const bool bCharging = Nearest.Phase == EPDFieldExitPhase::Charging;
	const int32 Seconds = FMath::Max(1, FMath::CeilToInt(Nearest.Remaining));
	const float Meters = static_cast<float>(FMath::Sqrt(NearestDistanceSquared) * .01);
	const int32 ShownMeters = Meters >= FieldExitStatusDistanceFrom ? FMath::RoundToInt(Meters) : 0;
	const float Ratio = Nearest.Duration > 0.f ? FMath::Clamp(Nearest.Remaining / Nearest.Duration, 0.f, 1.f) : 0.f;
	// 충전은 차오르고, 열림은 남은 시간만큼 줄어든다.
	const float Fraction = bCharging ? 1.f - Ratio : Ratio;
	if (FieldExitStatus && FieldExitStatus->bCharging == bCharging && FieldExitStatus->Seconds == Seconds && FieldExitStatus->Meters == ShownMeters)
	{
		FieldExitStatus->Fraction = Fraction;
		return;
	}

	FFieldExitStatusLine& Line = FieldExitStatus.Emplace();
	Line.bCharging = bCharging;
	Line.Fraction = Fraction;
	Line.Seconds = Seconds;
	Line.Meters = ShownMeters;
	Line.Label = bCharging ? NSLOCTEXT("PADO.FieldExit", "StatusCharging", "탈출구 충전 중") : NSLOCTEXT("PADO.FieldExit", "StatusOpen", "탈출구 열림");
	const FText SecondsText = FText::Format(NSLOCTEXT("PADO.FieldExit", "StatusSeconds", "{0}초"), FText::AsNumber(Seconds));
	Line.Tail = ShownMeters > 0
		? FText::Format(NSLOCTEXT("PADO.FieldExit", "StatusSecondsDistance", "{0}  ·  {1}"), SecondsText, PDMapUI::DistanceText(ShownMeters))
		: SecondsText;
}

void UPDRaidHUDWidget::RefreshFieldExitStatusWidget()
{
	// 줄 모양(판·글꼴·막대 크기)은 FieldExitStatusClass WBP가 정한다. 여기서는 글자·강조색·막대 비율만 바꾼다.
	auto* Anchor = Cast<UCanvasPanel>(FieldExitStatusAnchor.Get());
	if (!FieldExitStatusWidget && FieldExitStatus && Anchor && FieldExitStatusClass)
	{
		FieldExitStatusWidget = CreateWidget<UUserWidget>(this, FieldExitStatusClass);
		if (FieldExitStatusWidget)
		{
			auto* LineSlot = Anchor->AddChildToCanvas(FieldExitStatusWidget);
			LineSlot->SetAnchors(FAnchors(.5f, .5f));
			LineSlot->SetAlignment(FVector2D(.5f, .5f));
			LineSlot->SetAutoSize(true);
		}
	}
	if (!FieldExitStatusWidget) return;
	PDRaidHUDUMG::Show(FieldExitStatusWidget, FieldExitStatus.IsSet());
	if (!FieldExitStatus) return;
	const FFieldExitStatusLine& Line = *FieldExitStatus;
	const FLinearColor Accent = Line.bCharging ? FieldExitChargingColor : FieldExitOpenColor;
	PDRaidHUDUMG::Text(FieldExitStatusWidget, TEXT("Text_Label"), Line.Label);
	if (auto* Tail = PDRaidHUDUMG::Find<UTextBlock>(FieldExitStatusWidget, TEXT("Text_Tail")))
	{
		Tail->SetText(Line.Tail);
		Tail->SetColorAndOpacity(FSlateColor(Accent));
	}
	if (auto* Icon = PDRaidHUDUMG::Find<UImage>(FieldExitStatusWidget, TEXT("Image_Icon"))) Icon->SetColorAndOpacity(Accent);
	if (auto* Fill = PDRaidHUDUMG::Find<UImage>(FieldExitStatusWidget, TEXT("Image_BarFill")))
	{
		Fill->SetColorAndOpacity(Accent);
		// 충전은 차오르고, 열림은 남은 시간만큼 줄어든다. 피벗이 왼쪽이라 가로 비율만 바꾸면 된다.
		Fill->SetRenderScale(FVector2D(Line.Fraction, 1.f));
	}
}
