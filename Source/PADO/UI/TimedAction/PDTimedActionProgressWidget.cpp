// Copyright PADO. All Rights Reserved.

#include "UI/TimedAction/PDTimedActionProgressWidget.h"

#include "AbilitySystemGlobals.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDTimedActionProgressWidget::NativeOnInitialized()
{
	if (!WidgetTree->RootWidget)
	{
		BuildDefaultTree();
	}

	Super::NativeOnInitialized();

	// 화면 위에 늘 붙어 있으므로 아무 입력도 받지 않는다. 숨길 때도 묶음만 숨겨 Tick은 계속 돈다.
	SetVisibility(ESlateVisibility::HitTestInvisible);
	ShowProgress(false);
}

void UPDTimedActionProgressWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const UPDAbilitySystemComponent* AbilitySystem = Cast<UPDAbilitySystemComponent>(
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwningPlayerPawn()));
	float Remaining = 0.0f;
	float Duration = 0.0f;
	if (!AbilitySystem || !AbilitySystem->GetTimedActionProgress(Remaining, Duration) || Duration <= 0.0f)
	{
		ShowProgress(false);
		return;
	}

	ShowProgress(true);
	if (Bar_Progress)
	{
		Bar_Progress->SetPercent(FMath::Clamp(1.0f - Remaining / Duration, 0.0f, 1.0f));
	}
	if (Text_Remaining)
	{
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 1;
		Format.MaximumFractionalDigits = 1;
		Text_Remaining->SetText(FText::Format(
			PDInventoryUI::GetText(TEXT("TimedAction.Remaining")),
			FText::AsNumber(Remaining, &Format)));
	}
}

void UPDTimedActionProgressWidget::BuildDefaultTree()
{
	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Overlay_Root"));
	WidgetTree->RootWidget = Root;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Panel_Progress"));
	Panel_Progress = Column;
	UOverlaySlot* ColumnSlot = Root->AddChildToOverlay(Column);
	ColumnSlot->SetHorizontalAlignment(HAlign_Center);
	ColumnSlot->SetVerticalAlignment(VAlign_Bottom);
	ColumnSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 180.0f));

	// 글꼴·글자색·막대 색은 UI 테마를 따른다. 게임 화면 위에 바로 뜨므로 글자에 그림자를 둔다.
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	FSlateFontInfo Font = Theme.BodyFont.FontObject ? Theme.BodyFont : FCoreStyle::GetDefaultFontStyle("Bold", PDInventoryUI::GetLabelFontSize(Theme));
	Font.Size = PDInventoryUI::GetLabelFontSize(Theme);

	Text_Remaining = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_Remaining"));
	Text_Remaining->SetFont(Font);
	Text_Remaining->SetColorAndOpacity(FSlateColor(Theme.Foreground));
	Text_Remaining->SetShadowOffset(FVector2D(1.0f, 1.0f));
	Text_Remaining->SetShadowColorAndOpacity(Theme.Dim);
	Column->AddChildToVerticalBox(Text_Remaining)->SetHorizontalAlignment(HAlign_Center);

	USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_Bar"));
	BarBox->SetWidthOverride(260.0f);
	BarBox->SetHeightOverride(10.0f);
	Bar_Progress = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("Bar_Progress"));
	Bar_Progress->SetFillColorAndOpacity(Theme.Accent);
	FProgressBarStyle BarStyle = Bar_Progress->GetWidgetStyle();
	BarStyle.BackgroundImage.TintColor = FSlateColor(Theme.Panel);
	Bar_Progress->SetWidgetStyle(BarStyle);
	BarBox->AddChild(Bar_Progress);
	Column->AddChildToVerticalBox(BarBox)->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));
}

void UPDTimedActionProgressWidget::ShowProgress(bool bVisible)
{
	if (Panel_Progress)
	{
		Panel_Progress->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

