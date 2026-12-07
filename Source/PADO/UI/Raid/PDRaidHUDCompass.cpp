#include "UI/Raid/PDRaidHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Core/Raid/Struct/PDRaidMapPosition.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerState.h"
#include "Rendering/SlateRenderer.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/Raid/PDRaidHUDUMG.h"

namespace
{
	/** WBP_RaidHUD_CompassDownedMarker 아이콘 폭(24)의 절반이다. 겹침 계산과 방위 맞춤에 쓴다. */
	constexpr float IconHalfSize = 12.f;
	constexpr float LabelOffset = IconHalfSize + 4.f;
	constexpr float MarkerGap = 4.f;
}

void UPDRaidHUDWidget::BindCompassDownedMarkerAnchor()
{
	const FName AnchorName(TEXT("CompassDownedMarkerAnchor"));
	CompassDownedMarkerAnchor = GetWidgetFromName(AnchorName);
	if (CompassDownedMarkerAnchor) return;
	if (auto* Compass = PDRaidHUDUMG::Find<UCanvasPanel>(this, TEXT("Group_Compass_Canvas")); Compass && WidgetTree)
	{
		CompassDownedMarkerAnchor = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), AnchorName);
		CompassDownedMarkerAnchor->SetVisibility(ESlateVisibility::HitTestInvisible);
		auto* AnchorSlot = Compass->AddChildToCanvas(CompassDownedMarkerAnchor);
		AnchorSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 0.f));
		AnchorSlot->SetOffsets(FMargin(0.f, 86.f, 0.f, 22.f));
	}
}

float UPDRaidHUDWidget::GetCompassMarkerOffset(const FVector& ViewLocation, float Yaw, const FVector& Location, float& OutMeters) const
{
	float Bearing;
	PDMapUI::BearingTo(ViewLocation, Yaw, Location, Bearing, OutMeters);
	return FMath::Clamp(Bearing * CompassUnitsPerDegree, -CompassPingReach, CompassPingReach);
}

void UPDRaidHUDWidget::RefreshCompassDownedMarkers(TConstArrayView<FPDRaidMapPosition> Positions, const APlayerState& Viewer,
	const FVector& ViewLocation, float Yaw)
{
	CompassDownedMarkers.Reset();
	if (!CompassDownedMarkerAnchor || !FSlateApplication::IsInitialized()) return;
	struct FCandidate
	{
		float Offset;
		float Meters;
	};
	TArray<FCandidate, TInlineAllocator<3>> Candidates;
	for (const FPDRaidMapPosition& Entry : Positions)
	{
		if (Entry.LifeState != EPDLifeState::Downed || !IsValid(Entry.PlayerState) || Entry.PlayerState == &Viewer) continue;
		float Meters;
		const float Offset = GetCompassMarkerOffset(ViewLocation, Yaw, Entry.Location, Meters);
		Candidates.Add({Offset, Meters});
	}
	if (Candidates.IsEmpty()) return;
	const auto FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	Candidates.StableSort([](const FCandidate& A, const FCandidate& B) { return A.Meters < B.Meters; });
	for (const FCandidate& Candidate : Candidates)
	{
		FText Distance = PDMapUI::DistanceText(Candidate.Meters);
		const FVector2D LabelSize = FontMeasure->Measure(Distance, CompassDownedDistanceFont);
		const double Left = Candidate.Offset - IconHalfSize;
		const double Right = Candidate.Offset + LabelOffset + LabelSize.X;
		if (CompassDownedMarkers.ContainsByPredicate([Left, Right](const FCompassDownedMarker& Marker)
		{
			return Left < Marker.Offset + LabelOffset + Marker.LabelSize.X + MarkerGap && Right + MarkerGap > Marker.Offset - IconHalfSize;
		})) continue;
		CompassDownedMarkers.Add({Candidate.Offset, MoveTemp(Distance), LabelSize});
	}
}

void UPDRaidHUDWidget::RefreshCompassDownedMarkerWidgets()
{
	// 아이콘·거리 글자 모양은 CompassDownedMarkerClass WBP가 정한다. 나침반 줄 가운데에서 방위만큼 옮기고 거리 글자만 바꾼다.
	auto* Anchor = Cast<UCanvasPanel>(CompassDownedMarkerAnchor.Get());
	FillPartPool(CompassDownedMarkerWidgets, CompassDownedMarkerClass, Anchor, CompassDownedMarkers.Num(), FAnchors(.5f, .5f), FVector2D(0.f, .5f), 0);
	for (int32 Index = 0; Index < CompassDownedMarkerWidgets.Num(); ++Index)
	{
		UUserWidget* Widget = CompassDownedMarkerWidgets[Index].Get();
		if (!Widget) continue;
		const FCompassDownedMarker* Marker = CompassDownedMarkers.IsValidIndex(Index) ? &CompassDownedMarkers[Index] : nullptr;
		PDRaidHUDUMG::Show(Widget, Marker != nullptr);
		if (!Marker) continue;
		// 왼쪽 정렬이라 아이콘 반 폭만큼 당겨 아이콘 가운데가 방위에 오게 한다.
		if (auto* MarkerSlot = Cast<UCanvasPanelSlot>(Widget->Slot)) MarkerSlot->SetPosition(FVector2D(Marker->Offset - IconHalfSize, 0.f));
		PDRaidHUDUMG::Text(Widget, TEXT("Text_Distance"), Marker->Distance);
	}
}
