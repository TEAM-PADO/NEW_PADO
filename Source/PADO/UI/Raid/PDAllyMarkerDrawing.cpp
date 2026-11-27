#include "UI/Raid/PDAllyMarkerDrawing.h"

#include "Rendering/DrawElements.h"
#include "Layout/Geometry.h"

void PDAllyMarkerDrawing::Paint(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
	const FVector2D& Center, EPDLifeState LifeState, const FLinearColor& Tint, float Scale, bool bShowMedicalCross)
{
	const bool bDead = LifeState == EPDLifeState::Dead;
	const FLinearColor Color = (bDead ? FLinearColor(.96f, .88f, .78f) : MedicalMarkerColor) * Tint;
	const FLinearColor Edge(.015f, .023f, .026f, .9f * Tint.A);
	const FPaintGeometry PaintGeometry = Geometry.ToPaintGeometry();
	const float Size = (bShowMedicalCross ? MedicalMarkerSize : 22.f) * Scale;
	const auto Stroke = [&](std::initializer_list<FVector2f> Path, float Width)
	{
		TArray<FVector2f> Points;
		Points.Reserve(static_cast<int32>(Path.size()));
		for (const FVector2f& Point : Path) Points.Add(FVector2f(Center) + Point * Size);
		TArray<FVector2f> Outline = Points;
		FSlateDrawElement::MakeLines(Elements, Layer, PaintGeometry, MoveTemp(Outline), ESlateDrawEffect::None, Edge, true, (Width + 2.f) * Scale);
		FSlateDrawElement::MakeLines(Elements, Layer + 1, PaintGeometry, MoveTemp(Points), ESlateDrawEffect::None, Color, true, Width * Scale);
	};

	if (bDead)
	{
		Stroke({{-.24f, .35f}, {-.24f, .17f}, {-.42f, .10f}, {-.45f, -.10f}, {-.37f, -.29f}, {-.18f, -.41f},
			{.18f, -.41f}, {.37f, -.29f}, {.45f, -.10f}, {.42f, .10f}, {.24f, .17f}, {.24f, .35f}, {-.24f, .35f}}, 2.f);
		Stroke({{-.23f, -.1f}, {-.12f, -.1f}}, 2.6f);
		Stroke({{.12f, -.1f}, {.23f, -.1f}}, 2.6f);
		Stroke({{0.f, .22f}, {0.f, .35f}}, 1.6f);
		return;
	}

	Stroke({{-.44f, -.44f}, {.44f, -.44f}, {.44f, .44f}, {-.44f, .44f}, {-.44f, -.44f}}, 1.6f);
	if (bShowMedicalCross)
	{
		Stroke({{-.23f, 0.f}, {.23f, 0.f}}, 2.f);
		Stroke({{0.f, -.23f}, {0.f, .23f}}, 2.f);
	}
}
