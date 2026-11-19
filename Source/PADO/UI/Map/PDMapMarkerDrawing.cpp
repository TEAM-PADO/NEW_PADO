#include "UI/Map/PDMapMarkerDrawing.h"
#include "UI/Map/PDMapStyle.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"

void PDMapMarkerDrawing::Paint(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
	const FWidgetStyle& WidgetStyle, const FPDMapMarkerStyle& Marker, const FVector2D& Center,
	const FText& Text, const FLinearColor& ParticipantColor, bool bMine, float Scale, float Heading, bool bShowLabel)
{
	const FVector2D Size=FVector2D(Marker.Brush.ImageSize)*Scale;
	const float Angle=Heading+FMath::DegreesToRadians(Marker.RotationDegrees);
	const auto Draw=[&](int32 DrawLayer,const FVector2D& Extent,const FSlateBrush& Brush,const FLinearColor& Tint)
	{
		if (Brush.DrawAs==ESlateBrushDrawType::NoDrawType || Extent.X<=0 || Extent.Y<=0) return;
		FSlateDrawElement::MakeRotatedBox(Elements,DrawLayer,
			Geometry.ToPaintGeometry(Extent,FSlateLayoutTransform(Center-Extent*.5)),&Brush,
			ESlateDrawEffect::None,Angle,TOptional<FVector2f>(),FSlateDrawElement::RelativeToElement,Tint);
	};
	const auto& Border=bMine && Marker.OwnerBorderBrush.DrawAs!=ESlateBrushDrawType::NoDrawType ? Marker.OwnerBorderBrush : Marker.BorderBrush;
	Draw(Layer,Size+Marker.BorderPadding*Scale*2.,Border,Border.GetTint(WidgetStyle));
	FLinearColor Tint=Marker.Brush.GetTint(WidgetStyle);
	if (Marker.bUseParticipantColor) Tint*=ParticipantColor;
	Draw(Layer+1,Size,Marker.Brush,Tint);
	const auto& Label=Marker.Label;
	if (!bShowLabel || !Label.bVisible || Text.IsEmpty() || !Label.Font.FontObject) return;
	auto Font=Label.Font;Font.Size*=Scale;
	const FVector2D TextSize=FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text,Font);
	const FVector2D Position=Center+Size*(Label.Anchor-FVector2D(.5,.5))+Label.Offset*Scale-TextSize*Label.Alignment;
	if (Label.ShadowColor.A>0.f)
		FSlateDrawElement::MakeText(Elements,Layer+2,
			Geometry.ToPaintGeometry(FVector2D(1),FSlateLayoutTransform(Position+Label.ShadowOffset*Scale)),Text,Font,ESlateDrawEffect::None,Label.ShadowColor);
	FSlateDrawElement::MakeText(Elements,Layer+3,
		Geometry.ToPaintGeometry(FVector2D(1),FSlateLayoutTransform(Position)),Text,Font,
		ESlateDrawEffect::None,Label.bUseParticipantColor ? Label.Color*ParticipantColor : Label.Color);
}
