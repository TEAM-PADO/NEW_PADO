#pragma once

#include "CoreMinimal.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"

namespace PDInventoryDropIndicator
{
	/** A prohibition sign adds a shape cue to the existing authoritative CanDrop colour. */
	inline int32 Paint(const FGeometry& Root, const FGeometry& Target, FSlateWindowElementList& Elements, const int32 Layer)
	{
		const FVector2D Size = Target.GetLocalSize();
		if (Size.X <= 0.f || Size.Y <= 0.f) return Layer;
		const FVector2D Center = Root.AbsoluteToLocal(Target.LocalToAbsolute(Size * .5f));
		const FVector2D Edge = Root.AbsoluteToLocal(Target.LocalToAbsolute(Size * .5f + FVector2D(FMath::Min(Size.X, Size.Y) * .24f, 0)));
		const double Radius = FMath::Max(8., FVector2D::Distance(Center, Edge));
		const FLinearColor Ink(1.f, .025f, .035f, 1.f);
		TArray<FVector2D> Ring;
		for (int32 Index = 0; Index <= 40; ++Index)
		{
			const double Angle = Index * 2. * PI / 40.;
			Ring.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
		FSlateDrawElement::MakeLines(Elements, Layer + 1, Root.ToPaintGeometry(), Ring, ESlateDrawEffect::None, Ink, true, 3.f);
		const FVector2D Diagonal(Radius * .7, -Radius * .7);
		FSlateDrawElement::MakeLines(Elements, Layer + 1, Root.ToPaintGeometry(), TArray<FVector2D>{Center - Diagonal, Center + Diagonal}, ESlateDrawEffect::None, Ink, true, 3.f);
		return Layer + 1;
	}
}
