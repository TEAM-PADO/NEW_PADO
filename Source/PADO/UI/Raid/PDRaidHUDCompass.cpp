#include "UI/Raid/PDRaidHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Core/Raid/Struct/PDRaidMapPosition.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerState.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/Raid/PDAllyMarkerDrawing.h"
#include "UI/Raid/PDRaidHUDUMG.h"

namespace
{
	constexpr float IconHalfSize = PDAllyMarkerDrawing::MedicalMarkerSize * .5f;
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
		CompassDownedMarkerAnchor = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), AnchorName);
		CompassDownedMarkerAnchor->SetVisibility(ESlateVisibility::HitTestInvisible);
		auto* AnchorSlot = Compass->AddChildToCanvas(CompassDownedMarkerAnchor);
		AnchorSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 0.f));
		AnchorSlot->SetOffsets(FMargin(0.f, 78.f, 0.f, 22.f));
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

int32 UPDRaidHUDWidget::PaintCompassDownedMarkers(FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style) const
{
	if (CompassDownedMarkers.IsEmpty() || !CompassDownedMarkerAnchor || !CompassDownedMarkerAnchor->IsVisible()) return Layer;
	const FGeometry& Geometry = CompassDownedMarkerAnchor->GetPaintSpaceGeometry();
	const FVector2D Size = Geometry.GetLocalSize();
	if (Size.GetMin() <= 0.f) return Layer;

	const FVector2D RowCenter = Size * .5;
	const FLinearColor Tint = Style.GetColorAndOpacityTint();
	for (const FCompassDownedMarker& Marker : CompassDownedMarkers)
	{
		const FVector2D Center = RowCenter + FVector2D(Marker.Offset, 0.f);
		PDAllyMarkerDrawing::Paint(Geometry, Elements, Layer + 1, Center, EPDLifeState::Downed, Tint, 1.f, true);
		const FVector2D LabelPosition = Center + FVector2D(LabelOffset, -.5 * Marker.LabelSize.Y);
		FSlateDrawElement::MakeText(Elements, Layer + 2, Geometry.ToPaintGeometry(Marker.LabelSize, FSlateLayoutTransform(LabelPosition)),
			Marker.Distance, CompassDownedDistanceFont, ESlateDrawEffect::None, Tint * PDAllyMarkerDrawing::MedicalMarkerColor);
	}
	return Layer + 2;
}
