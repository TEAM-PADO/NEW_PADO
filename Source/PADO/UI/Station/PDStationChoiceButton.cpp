#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "UI/Common/PDUITheme.h"

UCommonButtonInternalBase* UPDStationChoiceButton::ConstructInternalButton()
{
	// Initialize the authored content before CommonUI wraps it and binds its click delegate.
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Station/WBP_StationRegionChoice.WBP_StationRegionChoice_C"));
	Outline=PDUIAuthored::Find<UBorder>(*this,TEXT("Outline"));
	Art=PDUIAuthored::Find<UImage>(*this,TEXT("Art"));
	TitleText=PDUIAuthored::Find<UCommonTextBlock>(*this,TEXT("TitleText"));
	SubtitleText=PDUIAuthored::Find<UCommonTextBlock>(*this,TEXT("SubtitleText"));
	if (Outline && !bCapturedOutline) { AuthoredOutlineColor=Outline->GetBrushColor(); bCapturedOutline=true; }
	if (!IsDesignTime()) SetPresentation(ImageBrush,TitleLabel,SubtitleLabel);
	return Super::ConstructInternalButton();
}

void UPDStationChoiceButton::NativePreConstruct()
{
	// 카드의 이미지/명암은 전용 구성에서 지정한다. 공용 버튼의 배경 일괄 적용을 피한다.
	UCommonButtonBase::NativePreConstruct();
}

void UPDStationChoiceButton::SetPresentation(const FSlateBrush& Brush, const FText& Title, const FText& Subtitle)
{
	ImageBrush=Brush; TitleLabel=Title; SubtitleLabel=Subtitle;
	if (!ImageBrush.GetResourceObject()) ImageBrush.DrawAs=ESlateBrushDrawType::NoDrawType;
	if (Art) Art->SetBrush(ImageBrush);
	if (TitleText) TitleText->SetText(Title);
	if (SubtitleText) SubtitleText->SetText(Subtitle);
}

void UPDStationChoiceButton::SetConfirmed(bool bConfirmed)
{
	if (Outline) Outline->SetBrushColor(bConfirmed ? UPDUITheme::Resolve(this)->Accent : AuthoredOutlineColor);
}
