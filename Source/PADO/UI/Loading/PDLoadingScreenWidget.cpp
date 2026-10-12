// Copyright PADO. All Rights Reserved.

#include "UI/Loading/PDLoadingScreenWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/CircularThrobber.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Engine/Texture2D.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Station/PDStationWidgetHelpers.h"

namespace PDLoadingScreenWidget
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_Loading.ST_Loading");
	constexpr float PanelWidth = 720.f;
	constexpr float ScreenMargin = 64.f;
	constexpr float ThrobberSize = 48.f;
	constexpr float ThrobberGap = 24.f;
}

FText UPDLoadingScreenWidget::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDLoadingScreenWidget::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

void UPDLoadingScreenWidget::SetDestinationText(const FText& InText)
{
	DestinationText = InText;
	if (TitleText)
	{
		TitleText->SetText(InText);
	}
}

TSharedRef<SWidget> UPDLoadingScreenWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;

		// 화면 전체 배경이다. 보이는 이미지라 로딩 중 클릭이 뒤로 전달되지 않는다.
		UImage* Background = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_Background"));
		if (UTexture2D* Texture = Theme.LoadingBackground.LoadSynchronous())
		{
			Background->SetBrushFromTexture(Texture);
		}
		else if (UTexture2D* MenuTexture = Theme.MenuBackground.LoadSynchronous())
		{
			Background->SetBrushFromTexture(MenuTexture);
		}
		else
		{
			Background->SetColorAndOpacity(Theme.Surface);
		}
		UOverlaySlot* BackgroundSlot = Root->AddChildToOverlay(Background);
		BackgroundSlot->SetHorizontalAlignment(HAlign_Fill);
		BackgroundSlot->SetVerticalAlignment(VAlign_Fill);

		// 왼쪽 아래 안내 패널이다. 팁 문구나 그림은 이 패널 위쪽에 추가한다.
		USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>();
		PanelSize->SetWidthOverride(PDLoadingScreenWidget::PanelWidth);
		UOverlaySlot* PanelSlot = Root->AddChildToOverlay(PanelSize);
		PanelSlot->SetHorizontalAlignment(HAlign_Left);
		PanelSlot->SetVerticalAlignment(VAlign_Bottom);
		PanelSlot->SetPadding(FMargin(PDLoadingScreenWidget::ScreenMargin));

		UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Window"));
		Panel->SetPadding(Theme.PanelPadding);
		PanelSize->AddChild(Panel);

		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Panel->AddChild(Row);

		USizeBox* ThrobberBox = WidgetTree->ConstructWidget<USizeBox>();
		ThrobberBox->SetWidthOverride(PDLoadingScreenWidget::ThrobberSize);
		ThrobberBox->SetHeightOverride(PDLoadingScreenWidget::ThrobberSize);
		UCircularThrobber* Throbber = WidgetTree->ConstructWidget<UCircularThrobber>();
		FSlateBrush ThrobberBrush = Throbber->GetImage();
		ThrobberBrush.TintColor = FSlateColor(Theme.Accent);
		Throbber->SetImage(ThrobberBrush);
		ThrobberBox->AddChild(Throbber);
		UHorizontalBoxSlot* ThrobberSlot = Row->AddChildToHorizontalBox(ThrobberBox);
		ThrobberSlot->SetVerticalAlignment(VAlign_Center);
		ThrobberSlot->SetPadding(FMargin(0.f, 0.f, PDLoadingScreenWidget::ThrobberGap, 0.f));

		UVerticalBox* Texts = WidgetTree->ConstructWidget<UVerticalBox>();
		UHorizontalBoxSlot* TextsSlot = Row->AddChildToHorizontalBox(Texts);
		TextsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TextsSlot->SetVerticalAlignment(VAlign_Center);
		TitleText = PDStationUI::AddText(*WidgetTree, *Texts, Theme,
			DestinationText.IsEmpty() ? Text(TEXT("Loading.Default")) : DestinationText, TEXT("Text_Title"), true);
		PDStationUI::AddText(*WidgetTree, *Texts, Theme, Text(TEXT("Loading.Wait")), TEXT("Text_Sub"), false, true);
	}
	return Super::RebuildWidget();
}
