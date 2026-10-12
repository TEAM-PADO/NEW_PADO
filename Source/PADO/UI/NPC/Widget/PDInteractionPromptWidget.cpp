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

namespace PDInteractionPromptWidget
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_NPC.ST_NPC");
	const FMargin PanelPadding(8.f, 6.f);
	const FMargin KeyPadding(8.f, 4.f);
	const FMargin ActionPadding(10.f, 0.f, 4.f, 0.f);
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
		NameText = WidgetTree->ConstructWidget<UCommonTextBlock>();
		NameText->SetJustification(ETextJustify::Center);
		Body->AddChildToVerticalBox(NameText);

		PromptRow = WidgetTree->ConstructWidget<UHorizontalBox>();
		Body->AddChildToVerticalBox(PromptRow)->SetHorizontalAlignment(HAlign_Center);
		UBorder* KeyBox = WidgetTree->ConstructWidget<UBorder>();
		KeyBox->SetBrushColor(Theme.Accent);
		KeyBox->SetPadding(PDInteractionPromptWidget::KeyPadding);
		PromptRow->AddChildToHorizontalBox(KeyBox);
		UCommonTextBlock* KeyText = WidgetTree->ConstructWidget<UCommonTextBlock>();
		KeyText->SetText(Text(TEXT("Prompt.Key")));
		KeyBox->AddChild(KeyText);
		ActionText = WidgetTree->ConstructWidget<UCommonTextBlock>();
		UHorizontalBoxSlot* ActionSlot = PromptRow->AddChildToHorizontalBox(ActionText);
		ActionSlot->SetPadding(PDInteractionPromptWidget::ActionPadding);
		ActionSlot->SetVerticalAlignment(VAlign_Center);

		for (UCommonTextBlock* Line : { KeyText, ActionText.Get(), NameText.Get() })
		{
			FSlateFontInfo Font = Theme.BodyFont.FontObject ? Theme.BodyFont : Line->GetFont();
			Font.Size = Theme.BodyFontSize;
			Line->SetFont(Font);
			Line->SetColorAndOpacity(Theme.Foreground);
		}
		PromptRow->SetVisibility(ESlateVisibility::Collapsed);
		SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	return Super::RebuildWidget();
}

void UPDInteractionPromptWidget::SetName(const FText& Name)
{
	if (NameText)
	{
		NameText->SetText(Name);
		NameText->SetVisibility(Name.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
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
