#include "UI/Raid/PDRaidHUDWidget.h"

#include "Components/CanvasPanelSlot.h"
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

	const UTextBlock* FindCompassDistanceText(const UPDRaidHUDWidget& HUD)
	{
		return PDRaidHUDUMG::Find<UTextBlock>(PDRaidHUDUMG::Find<UUserWidget>(&HUD, TEXT("Ping_0")), TEXT("Text_Distance"));
	}
}

void UPDRaidHUDWidget::RefreshCompassDownedMarkers(TConstArrayView<FPDRaidMapPosition> Positions, const APlayerState& Viewer,
	const FVector& ViewLocation, float Yaw)
{
	struct FCandidate
	{
		float Offset;
		float Meters;
	};
	TArray<FCandidate, TInlineAllocator<3>> Candidates;
	for (const FPDRaidMapPosition& Entry : Positions)
	{
		if (Entry.LifeState != EPDLifeState::Downed || !IsValid(Entry.PlayerState) || Entry.PlayerState == &Viewer) continue;
		float Bearing, Meters;
		PDMapUI::BearingTo(ViewLocation, Yaw, Entry.Location, Bearing, Meters);
		Candidates.Add({FMath::Clamp(Bearing * CompassUnitsPerDegree, -CompassPingReach, CompassPingReach), Meters});
	}
	if (Candidates.IsEmpty()) return;
	const UTextBlock* DistanceText = FindCompassDistanceText(*this);
	if (!DistanceText || !FSlateApplication::IsInitialized()) return;
	const auto FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	Candidates.StableSort([](const FCandidate& A, const FCandidate& B) { return A.Meters < B.Meters; });
	for (const FCandidate& Candidate : Candidates)
	{
		FText Distance = PDMapUI::DistanceText(Candidate.Meters);
		const FVector2D LabelSize = FontMeasure->Measure(Distance, DistanceText->GetFont());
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
	if (CompassDownedMarkers.IsEmpty()) return Layer;
	const UWidget* Compass = GetWidgetFromName(TEXT("Group_Compass_Canvas"));
	const UWidget* Heading = GetWidgetFromName(TEXT("Text_Heading"));
	const auto* RowSlot = Heading ? Cast<UCanvasPanelSlot>(Heading->Slot) : nullptr;
	const UTextBlock* DistanceText = FindCompassDistanceText(*this);
	if (!Compass || !Compass->IsVisible() || !RowSlot || !DistanceText) return Layer;
	const FGeometry& Geometry = Compass->GetPaintSpaceGeometry();
	const FVector2D CompassSize = Geometry.GetLocalSize();
	if (CompassSize.GetMin() <= 0.f) return Layer;

	// The old numeric heading's row has room below the ticks, clear of the manual pings above them.
	const FVector2D RowCenter(CompassSize.X * .5, RowSlot->GetPosition().Y + RowSlot->GetSize().Y * .5);
	const FLinearColor Tint = Style.GetColorAndOpacityTint();
	for (const FCompassDownedMarker& Marker : CompassDownedMarkers)
	{
		const FVector2D Center = RowCenter + FVector2D(Marker.Offset, 0.f);
		PDAllyMarkerDrawing::Paint(Geometry, Elements, Layer + 1, Center, EPDLifeState::Downed, Tint, 1.f, true);
		const FVector2D LabelPosition = Center + FVector2D(LabelOffset, -.5 * Marker.LabelSize.Y);
		FSlateDrawElement::MakeText(Elements, Layer + 2, Geometry.ToPaintGeometry(Marker.LabelSize, FSlateLayoutTransform(LabelPosition)),
			Marker.Distance, DistanceText->GetFont(), ESlateDrawEffect::None, Tint * PDAllyMarkerDrawing::MedicalMarkerColor);
	}
	return Layer + 2;
}
