#include "UI/Map/PDMapStylePreviewWidget.h"
#include "UI/Map/PDMapStyle.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Map/PDMapMarkerDrawing.h"
#include "UI/Map/PDMapUIUtils.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/SLeafWidget.h"

namespace
{
	FVector2D MarkerBounds(const UPDMapStylePreviewWidget& Owner,const FPDMapMarkerStyle& Marker)
	{
		const FVector2D Size=FVector2D(Marker.Brush.ImageSize)+Marker.BorderPadding*2.;
		const float Angle=FMath::DegreesToRadians(Marker.RotationDegrees+Owner.PreviewHeadingDegrees);
		const float C=FMath::Abs(FMath::Cos(Angle)),S=FMath::Abs(FMath::Sin(Angle));
		return {C*Size.X+S*Size.Y,S*Size.X+C*Size.Y};
	}
	class SPDMapStylePreview final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPDMapStylePreview) {} SLATE_ARGUMENT(UPDMapStylePreviewWidget*,Owner) SLATE_END_ARGS()
		void Construct(const FArguments& Args) { Owner=Args._Owner; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override
		{
			const auto* Marker=Owner.IsValid() ? Owner->GetMarkerStyle() : nullptr;
			return Marker ? MarkerBounds(*Owner.Get(),*Marker) : FVector2D::ZeroVector;
		}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& Geometry,const FSlateRect&,FSlateWindowElementList& Elements,
			int32 Layer,const FWidgetStyle& Style,bool) const override
		{
			const auto* Marker=Owner.IsValid() ? Owner->GetMarkerStyle() : nullptr;
			if (!Marker) return Layer;
			const FVector2D Bounds=MarkerBounds(*Owner.Get(),*Marker), Size=Geometry.GetLocalSize();
			if (Bounds.X<=0 || Bounds.Y<=0) return Layer;
			const float Scale=FMath::Min(Size.X/Bounds.X,Size.Y/Bounds.Y);
			PDMapMarkerDrawing::Paint(Geometry,Elements,Layer,Style,*Marker,Size*.5,Owner->PreviewLabel,
				Owner->GetParticipantColor(),Owner->bPreviewOwner,Scale,FMath::DegreesToRadians(Owner->PreviewHeadingDegrees),Owner->bShowLabel);
			return Layer+4;
		}
	private:
		TWeakObjectPtr<UPDMapStylePreviewWidget> Owner;
	};
}

const FPDMapMarkerStyle* UPDMapStylePreviewWidget::GetMarkerStyle() const
{
	const auto* Screen=GetTypedOuter<UPDMapScreenWidget>();
	const auto* Data=StyleOverride ? StyleOverride.Get() : Screen ? Screen->GetMapStyle() : nullptr;
	if (!Data) return nullptr;
	switch(MarkerType)
	{
	case EPDMapMarkerType::Teammate:return &Data->Teammate;
	case EPDMapMarkerType::Ping:return &Data->Ping;
	case EPDMapMarkerType::Extraction:return &Data->Extraction;
	case EPDMapMarkerType::Player:return &Data->Player;
	case EPDMapMarkerType::PlayerCenter:return &Data->PlayerCenter;
	}
	return nullptr;
}

FLinearColor UPDMapStylePreviewWidget::GetParticipantColor() const
{
	const auto* Screen=GetTypedOuter<UPDMapScreenWidget>();
	const auto* Controller=Screen ? Screen->GetOwningPlayer() : nullptr;
	return PDMapUI::PingColor(GetWorld(),Controller ? Controller->PlayerState.Get() : nullptr);
}

TSharedRef<SWidget> UPDMapStylePreviewWidget::RebuildWidget()
{
	ForceVolatile(true);
	return SNew(SPDMapStylePreview).Owner(this);
}
