// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDStashPageTabsWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

namespace PDStashPageTabs
{
	/** 탭 버튼 높이에 맞춘 키 안내 크기다. */
	constexpr float KeyHintHeight = 24.0f;
	constexpr float TabSpacing = 4.0f;
	constexpr float KeyHintSpacing = 8.0f;

	int32 GetPageSize()
	{
		return FMath::Max(GetDefault<UPDInventoryUISettings>()->StashPageSize, 1);
	}

	/** 탭 버튼을 테마 색으로 칠한다. 고른 탭은 강조색이다. */
	void PaintTab(UButton& Button, const UPDUITheme& Theme, const bool bSelected)
	{
		FButtonStyle Style = Button.GetStyle();
		Style.Normal.TintColor = FSlateColor(bSelected ? Theme.Accent : Theme.Surface);
		Style.Hovered.TintColor = FSlateColor(Theme.Accent);
		Style.Pressed.TintColor = FSlateColor(Theme.Accent);
		Button.SetStyle(Style);
	}
}

int32 UPDStashPageTabsWidget::GetPageCount(const UPDInventoryComponent& Inventory)
{
	return FMath::Max(FMath::DivideAndRoundUp(Inventory.GetStashSlotCapacity(), PDStashPageTabs::GetPageSize()), 1);
}

void UPDStashPageTabsWidget::GetPageRange(const UPDInventoryComponent& Inventory, const int32 Page, int32& OutFirstSlot, int32& OutCount)
{
	const int32 PageSize = PDStashPageTabs::GetPageSize();
	const int32 Clamped = FMath::Clamp(Page, 0, GetPageCount(Inventory) - 1);
	OutFirstSlot = Clamped * PageSize;
	OutCount = FMath::Clamp(Inventory.GetStashSlotCapacity() - OutFirstSlot, 1, PageSize);
}

TSharedRef<SWidget> UPDStashPageTabsWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("StashPageRow"));
		WidgetTree->RootWidget = Row;
		PreviousHint = WidgetTree->ConstructWidget<UPDInputKeyWidget>();
		PreviousHint->IconHeight = PDStashPageTabs::KeyHintHeight;
		UHorizontalBoxSlot* PreviousSlot = Row->AddChildToHorizontalBox(PreviousHint);
		PreviousSlot->SetPadding(FMargin(0.0f, 0.0f, PDStashPageTabs::KeyHintSpacing, 0.0f));
		PreviousSlot->SetVerticalAlignment(VAlign_Center);
		TabRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("StashPageTabs"));
		Row->AddChildToHorizontalBox(TabRow)->SetVerticalAlignment(VAlign_Center);
		NextHint = WidgetTree->ConstructWidget<UPDInputKeyWidget>();
		NextHint->IconHeight = PDStashPageTabs::KeyHintHeight;
		UHorizontalBoxSlot* NextSlot = Row->AddChildToHorizontalBox(NextHint);
		NextSlot->SetPadding(FMargin(PDStashPageTabs::KeyHintSpacing - PDStashPageTabs::TabSpacing, 0.0f, 0.0f, 0.0f));
		NextSlot->SetVerticalAlignment(VAlign_Center);
	}
	Apply();
	return Super::RebuildWidget();
}

void UPDStashPageTabsWidget::SetKeyHints(const FKey& InPreviousKey, const FKey& InNextKey)
{
	PreviousKey = InPreviousKey;
	NextKey = InNextKey;
	Apply();
}

void UPDStashPageTabsWidget::SetPages(const int32 InPageCount, const int32 InSelectedPage)
{
	PageCount = FMath::Max(InPageCount, 1);
	SelectedPage = FMath::Clamp(InSelectedPage, 0, PageCount - 1);
	Apply();
}

void UPDStashPageTabsWidget::SetTabsEnabled(const bool bEnabled)
{
	if (bTabsEnabled != bEnabled)
	{
		bTabsEnabled = bEnabled;
		Apply();
	}
}

void UPDStashPageTabsWidget::HandleTabClicked()
{
	// 버튼 클릭에는 어느 버튼인지가 없다. 눌린 순간 커서가 올라가 있는 탭이다.
	for (int32 Index = 0; Index < Tabs.Num(); ++Index)
	{
		if (Tabs[Index] && Tabs[Index]->IsHovered())
		{
			OnPageChosen.Broadcast(Index);
			return;
		}
	}
}

void UPDStashPageTabsWidget::Apply()
{
	if (!TabRow)
	{
		return;
	}
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	if (Tabs.Num() != PageCount)
	{
		TabRow->ClearChildren();
		Tabs.Reset();
		for (int32 Index = 0; Index < PageCount; ++Index)
		{
			UButton* Tab = WidgetTree->ConstructWidget<UButton>();
			UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
			Label->SetText(FText::AsNumber(Index + 1));
			FSlateFontInfo Font = Label->GetFont();
			Font.Size = PDInventoryUI::GetLabelFontSize(Theme);
			Label->SetFont(Font);
			Label->SetColorAndOpacity(Theme.Foreground);
			Tab->SetContent(Label);
			Tab->OnClicked.AddDynamic(this, &ThisClass::HandleTabClicked);
			TabRow->AddChildToHorizontalBox(Tab)->SetPadding(FMargin(0.0f, 0.0f, PDStashPageTabs::TabSpacing, 0.0f));
			Tabs.Add(Tab);
		}
	}
	for (int32 Index = 0; Index < Tabs.Num(); ++Index)
	{
		Tabs[Index]->SetIsEnabled(bTabsEnabled);
		PDStashPageTabs::PaintTab(*Tabs[Index], Theme, bTabsEnabled && Index == SelectedPage);
	}

	const auto ShowHint = [](UPDInputKeyWidget* Hint, const FKey& Key)
	{
		if (Hint)
		{
			Hint->SetKey(Key);
			Hint->SetVisibility(Key.IsValid() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	};
	ShowHint(PreviousHint, PreviousKey);
	ShowHint(NextHint, NextKey);
	SetVisibility(PageCount > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}
