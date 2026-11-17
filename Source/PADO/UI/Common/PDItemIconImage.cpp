// Copyright PADO. All Rights Reserved.
#include "UI/Common/PDItemIconImage.h"
#include "UI/Common/PDUITheme.h"
#include "Widgets/Images/SImage.h"

namespace
{
	class SPDItemIconImage : public SImage
	{
		virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,
			FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override
		{
			FWidgetStyle SharedStyle=Style;
			SharedStyle.BlendColorAndOpacityTint(UPDUITheme::Get()->ItemIconTint);
			return SImage::OnPaint(Args,Geometry,Culling,Elements,Layer,SharedStyle,bEnabled);
		}
	};
}

TSharedRef<SWidget> UPDItemIconImage::RebuildWidget()
{
	MyImage=SNew(SPDItemIconImage).FlipForRightToLeftFlowDirection(ShouldFlipForRightToLeftFlowDirection());
	return MyImage.ToSharedRef();
}
