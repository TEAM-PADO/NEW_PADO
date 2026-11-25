#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"

UCommonButtonInternalBase* UPDStationChoiceButton::ConstructInternalButton()
{
	// Initialize the authored content before CommonUI wraps it and binds its click delegate.
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Station/WBP_StationRegionChoice.WBP_StationRegionChoice_C"));
	Outline=PDUIAuthored::Find<UBorder>(*this,TEXT("Outline"));
	Art=PDUIAuthored::Find<UImage>(*this,TEXT("Art"));
	TitleText=PDUIAuthored::Find<UCommonTextBlock>(*this,TEXT("TitleText"));
	SubtitleText=PDUIAuthored::Find<UCommonTextBlock>(*this,TEXT("SubtitleText"));
	if (Outline && !bCapturedOutline) { AuthoredOutlineBrush=Outline->Background; bCapturedOutline=true; }
	RefreshOutline();
	if (!IsDesignTime()) SetPresentation(ImageBrush,TitleLabel,SubtitleLabel);
	return Super::ConstructInternalButton();
}

void UPDStationChoiceButton::NativePreConstruct()
{
	// Reuse the common effect setup so its storage image is not painted a second time.
	Super::NativePreConstruct();
}

int32 UPDStationChoiceButton::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements,const int32 Layer,const FWidgetStyle& WidgetStyle,const bool bParentEnabled) const
{
	// The card surface is inside CommonUI's padding, so the outer button bounds are not its contour.
	const int32 Painted=UCommonButtonBase::NativePaint(Args,Geometry,CullingRect,Elements,Layer,WidgetStyle,bParentEnabled);
	return Outline && bUseAuthoredInteractionFx ? PDUIAccent::PaintSurface(*this,TEXT("FX_Interaction"),Geometry,
		Outline->GetPaintSpaceGeometry(),Outline->Background,Elements,Painted,WidgetStyle,bParentEnabled && GetIsEnabled()) : Painted;
}

void UPDStationChoiceButton::SetPresentation(const FSlateBrush& Brush, const FText& Title, const FText& Subtitle)
{
	ImageBrush=Brush; TitleLabel=Title; SubtitleLabel=Subtitle;
	if (!ImageBrush.GetResourceObject()) ImageBrush.DrawAs=ESlateBrushDrawType::NoDrawType;
	if (Art)
	{
		FSlateBrush DisplayBrush=ImageBrush;
		// 기본 RoundedBox 그리기는 텍스처도 지원한다. 아틀라스 영역·반전·색은 원본 그대로 둔다.
		DisplayBrush.OutlineSettings=Art->GetBrush().OutlineSettings;
		if (DisplayBrush.GetResourceObject()) DisplayBrush.DrawAs=ESlateBrushDrawType::RoundedBox;
		Art->SetBrush(DisplayBrush);
	}
	if (TitleText) TitleText->SetText(Title);
	if (SubtitleText) SubtitleText->SetText(Subtitle);
}

void UPDStationChoiceButton::SetConfirmed(bool bInConfirmed)
{
	bConfirmed=bInConfirmed;
	RefreshOutline();
}

void UPDStationChoiceButton::RefreshOutline()
{
	if (!Outline) return;
	FSlateBrush Frame=AuthoredOutlineBrush;
	if(bConfirmed)
	{
		if(const auto* Confirmed=PDUIAuthored::Find<UImage>(*this,TEXT("Style_ConfirmedOutline")))Frame=Confirmed->GetBrush();
		if (ConfirmedOutlineRole != EPDUIChromeColor::None)
		{
			const FLinearColor AuthoredColor = Frame.OutlineSettings.Color.GetSpecifiedColor();
			Frame.OutlineSettings.Color = FPDUIChromeBindings::ResolveColor(ConfirmedOutlineRole, AuthoredColor, this).CopyWithNewOpacity(AuthoredColor.A);
		}
	}
	Outline->SetBrush(Frame);
}

void UPDStationChoiceButton::NativeOnHovered()
{
	Super::NativeOnHovered();
	RefreshOutline();
}

void UPDStationChoiceButton::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	RefreshOutline();
}

void UPDStationChoiceButton::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	RefreshOutline();
}

void UPDStationChoiceButton::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	RefreshOutline();
}
