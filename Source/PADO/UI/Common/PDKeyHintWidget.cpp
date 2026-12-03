#include "UI/Common/PDKeyHintWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Common/PDUITheme.h"

TSharedRef<SWidget> UPDKeyHintWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget) BuildDefaultLayout();
	return Super::RebuildWidget();
}

void UPDKeyHintWidget::BuildDefaultLayout()
{
	// WBP가 없을 때만 쓰는 최소 모양: 오른쪽 정렬 줄에 [이름 13] [키캡 20], 흰 글자에 그림자.
	auto* Root = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	LabelText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LabelText"));
	FSlateFontInfo Font = UPDUITheme::Get()->BodyFont;
	Font.Size = 13;
	LabelText->SetFont(Font);
	LabelText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	LabelText->SetShadowOffset(FVector2D(0.f, 1.f));
	LabelText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, .7f));
	if (auto* LabelSlot = Root->AddChildToHorizontalBox(LabelText))
	{
		LabelSlot->SetVerticalAlignment(VAlign_Center);
		LabelSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}
	KeyIcon = WidgetTree->ConstructWidget<UPDInputKeyWidget>(UPDInputKeyWidget::StaticClass(), TEXT("KeyIcon"));
	KeyIcon->IconHeight = 20.f;
	if (auto* KeySlot = Root->AddChildToHorizontalBox(KeyIcon)) KeySlot->SetVerticalAlignment(VAlign_Center);
}

void UPDKeyHintWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (IsDesignTime() && !bHasHint)
	{
		DisplayedKey = PreviewKey;
		DisplayedLabel = PreviewLabel;
	}
	ApplyHint();
}

void UPDKeyHintWidget::SetHint(const FKey InKey, const FText& InLabel)
{
	constexpr auto CompareMode = ETextIdenticalModeFlags::DeepCompare | ETextIdenticalModeFlags::LexicalCompareInvariants;
	if (bHasHint && DisplayedKey == InKey && DisplayedLabel.IdenticalTo(InLabel, CompareMode)) return;
	bHasHint = true;
	DisplayedKey = InKey;
	DisplayedLabel = InLabel;
	ApplyHint();
}

void UPDKeyHintWidget::ApplyHint()
{
	if (KeyIcon && KeyIcon->Key != DisplayedKey && DisplayedKey.IsValid()) KeyIcon->SetKey(DisplayedKey);
	if (KeyIcon) KeyIcon->SetVisibility(DisplayedKey.IsValid() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (LabelText)
	{
		LabelText->SetText(DisplayedLabel);
		LabelText->SetVisibility(DisplayedLabel.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}
