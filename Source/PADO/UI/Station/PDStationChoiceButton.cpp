#include "UI/Station/PDStationChoiceButton.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/VerticalBox.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Station/PDStationWidgetHelpers.h"

UCommonButtonInternalBase* UPDStationChoiceButton::ConstructInternalButton()
{
	// CommonUI가 Initialize에서 내부 버튼으로 감싸고 클릭을 연결하기 전에 내용을 만든다.
	// RebuildWidget에서 만들면 초기화 시 루트가 없어 클릭 델리게이트가 연결되지 않는다.
	if (!WidgetTree->RootWidget)
	{
		const auto& Theme = *UPDUITheme::Resolve(this);
		Outline = WidgetTree->ConstructWidget<UBorder>();
		Outline->SetPadding(FMargin(2)); Outline->SetBrushColor(Theme.Line);
		WidgetTree->RootWidget = Outline;
		auto* Overlay = WidgetTree->ConstructWidget<UOverlay>(); Outline->SetContent(Overlay);
		Art = WidgetTree->ConstructWidget<UImage>(); Art->SetBrush(ImageBrush);
		auto* ArtSlot = Overlay->AddChildToOverlay(Art);
		ArtSlot->SetHorizontalAlignment(HAlign_Fill); ArtSlot->SetVerticalAlignment(VAlign_Fill);
		auto* Shade = WidgetTree->ConstructWidget<UBorder>(); Shade->SetPadding(FMargin(12)); Shade->SetBrushColor(FLinearColor(0.005f,.015f,.02f,.9f));
		auto* ShadeSlot = Overlay->AddChildToOverlay(Shade);
		ShadeSlot->SetHorizontalAlignment(HAlign_Fill); ShadeSlot->SetVerticalAlignment(VAlign_Bottom);
		auto* Captions = WidgetTree->ConstructWidget<UVerticalBox>(); Shade->SetContent(Captions);
		TitleText = PDStationUI::AddText(*WidgetTree,*Captions,Theme,TitleLabel);
		SubtitleText = PDStationUI::AddText(*WidgetTree,*Captions,Theme,SubtitleLabel,NAME_None,false,true);
	}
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
	if (Outline) Outline->SetBrushColor(bConfirmed ? UPDUITheme::Resolve(this)->Accent : UPDUITheme::Resolve(this)->Line);
}
