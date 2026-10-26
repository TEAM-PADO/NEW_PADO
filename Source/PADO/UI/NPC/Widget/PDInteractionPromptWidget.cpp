// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Widget/PDInteractionPromptWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "Styling/CoreStyle.h"

namespace PDInteractionPromptWidget
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_NPC.ST_NPC");
	const FMargin PanelPadding(8.f, 6.f);
	const FMargin KeyPadding(8.f, 4.f);
	const FMargin ActionPadding(10.f, 0.f, 4.f, 0.f);
	/** 의뢰 표시 색이다(노랑). */
	const FLinearColor MarkerColor(1.f, .8f, .25f);
}

UPDInteractionPromptWidget::UPDInteractionPromptWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 이름 규칙으로 크기를 바꾸지 않고, 아래에서 화면 공간용 본문 크기를 직접 적용한다.
	bApplyUITheme = false;
}

FText UPDInteractionPromptWidget::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDInteractionPromptWidget::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

FName UPDInteractionPromptWidget::GetTableId()
{
	return FName(PDInteractionPromptWidget::TableId);
}

TSharedRef<SWidget> UPDInteractionPromptWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
		UBorder* Panel = WidgetTree->ConstructWidget<UBorder>();
		WidgetTree->RootWidget = Panel;
		Panel->SetBrushColor(Theme.Panel);
		Panel->SetPadding(PDInteractionPromptWidget::PanelPadding);

		UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Panel->AddChild(Body);
		// 의뢰 표시는 이름보다 크고 눈에 띄는 색으로 이름 위에 둔다.
		MarkerText = WidgetTree->ConstructWidget<UCommonTextBlock>();
		MarkerText->SetJustification(ETextJustify::Center);
		MarkerText->SetVisibility(ESlateVisibility::Collapsed);
		Body->AddChildToVerticalBox(MarkerText)->SetHorizontalAlignment(HAlign_Center);
		NameText = WidgetTree->ConstructWidget<UCommonTextBlock>();
		NameText->SetJustification(ETextJustify::Center);
		Body->AddChildToVerticalBox(NameText);

		PromptRow = WidgetTree->ConstructWidget<UHorizontalBox>();
		Body->AddChildToVerticalBox(PromptRow)->SetHorizontalAlignment(HAlign_Center);
		UPDInputKeyWidget* KeyIcon = WidgetTree->ConstructWidget<UPDInputKeyWidget>();
		KeyIcon->IconHeight = 28.f;
		KeyIcon->SetKey(EKeys::E);
		PromptRow->AddChildToHorizontalBox(KeyIcon)->SetVerticalAlignment(VAlign_Center);
		ActionText = WidgetTree->ConstructWidget<UCommonTextBlock>();
		UHorizontalBoxSlot* ActionSlot = PromptRow->AddChildToHorizontalBox(ActionText);
		ActionSlot->SetPadding(PDInteractionPromptWidget::ActionPadding);
		ActionSlot->SetVerticalAlignment(VAlign_Center);

		PromptRow->SetVisibility(ESlateVisibility::Collapsed);
		SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	return Super::RebuildWidget();
}

void UPDInteractionPromptWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	// CommonTextBlock은 Slate 생성 시 기본 스타일을 다시 적용한다. 그 뒤에 카드 테마를
	// 적용해야 이름·행동이 검은 기본 글자로 덮이거나 본문 크기가 초기화되지 않는다.
	const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
	if (MarkerText)
	{
		FSlateFontInfo Font = Theme.TitleFont.HasValidFont() ? Theme.TitleFont : MarkerText->GetFont();
		if (!Font.HasValidFont()) Font = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), Theme.TitleFontSize);
		Font.Size = Theme.TitleFontSize;
		MarkerText->SetFont(Font);
		MarkerText->SetColorAndOpacity(PDInteractionPromptWidget::MarkerColor);
	}
	for (UCommonTextBlock* Line : { ActionText.Get(), NameText.Get() })
	{
		if (!Line) continue;
		FSlateFontInfo Font = Theme.BodyFont.HasValidFont() ? Theme.BodyFont : Line->GetFont();
		if (!Font.HasValidFont()) Font = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), Theme.BodyFontSize);
		Font.Size = Theme.BodyFontSize;
		Line->SetFont(Font);
		Line->SetColorAndOpacity(Theme.Foreground);
	}
}

void UPDInteractionPromptWidget::SetName(const FText& Name)
{
	if (NameText)
	{
		NameText->SetText(Name);
		NameText->SetVisibility(Name.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UPDInteractionPromptWidget::SetMarker(const FText& Marker)
{
	if (MarkerText)
	{
		MarkerText->SetText(Marker);
		MarkerText->SetVisibility(Marker.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

FText UPDInteractionPromptWidget::GetMarker() const
{
	return MarkerText && MarkerText->GetVisibility() != ESlateVisibility::Collapsed ? MarkerText->GetText() : FText::GetEmpty();
}

void UPDInteractionPromptWidget::SetPrompt(const FText& Action, bool bShow)
{
	if (ActionText)
	{
		ActionText->SetText(Action);
	}
	if (PromptRow)
	{
		PromptRow->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

bool UPDInteractionPromptWidget::IsPromptVisible() const
{
	return PromptRow && PromptRow->GetVisibility() != ESlateVisibility::Collapsed;
}
