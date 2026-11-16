// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryContainerPanelWidget.h"

#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "UI/Inventory/PDInventoryLayout.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDInventoryContainerPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// Current presentations keep their saved WBP. The branch below is an explicit legacy opt-in.
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) return;
	UScrollBox* Sections = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("InventorySectionsScroll"));
	Sections->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
	Sections->SetAllowOverscroll(false);
	Panel_Sections = Sections;
	WidgetTree->RootWidget = PDInventoryLayout::MakePanel(*WidgetTree, *Text_PanelTitle, *Sections, PDInventoryUI::GetTheme(this), bApplyUITheme);
}

void UPDInventoryContainerPanelWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (!bApplyUITheme || PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) return;
	if (UBorder* Frame = Cast<UBorder>(WidgetTree->RootWidget))
		PDInventoryLayout::ApplyPanelTheme(*Frame, Text_PanelTitle, PDInventoryUI::GetTheme(this));
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
}

void UPDInventoryContainerPanelWidget::SetPanelTitle(const FText& InTitle)
{
	Text_PanelTitle->SetText(InTitle);
}

void UPDInventoryContainerPanelWidget::AddSection(UWidget* Section)
{
	if (!Section)
	{
		return;
	}

	// 세로 박스면 간격과 정렬을 맞춘다. 스크롤 박스 등 다른 컨테이너면 그냥 넣는다.
	UPanelSlot* AddedSlot = Panel_Sections->AddChild(Section);
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout)
	{
		if (UVerticalBoxSlot* SectionSlot = Cast<UVerticalBoxSlot>(AddedSlot))
		{
			SectionSlot->SetPadding(FMargin(0, PDInventoryUI::GetPresentation(this).SectionSpacing));
			SectionSlot->SetHorizontalAlignment(HAlign_Left);
			SectionSlot->SetVerticalAlignment(VAlign_Top);
			SectionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		}
		return;
	}
	const float Spacing = PDInventoryUI::GetPresentation(this).SectionSpacing;
	if (UVerticalBoxSlot* SectionSlot = Cast<UVerticalBoxSlot>(AddedSlot))
	{
		SectionSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, Spacing));
		SectionSlot->SetHorizontalAlignment(HAlign_Fill);
		SectionSlot->SetVerticalAlignment(VAlign_Top);
		SectionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	}
	else if (UScrollBoxSlot* ScrollSectionSlot = Cast<UScrollBoxSlot>(AddedSlot))
	{
		ScrollSectionSlot->SetPadding(FMargin(0, 0, 0, Spacing));
		ScrollSectionSlot->SetHorizontalAlignment(HAlign_Fill);
	}
}

void UPDInventoryContainerPanelWidget::ClearSections()
{
	Panel_Sections->ClearChildren();
}

void UPDInventoryContainerPanelWidget::SetFixedContent(UWidget* Content)
{
	// The authored panel keeps a fixed heading and one body host.
	if (UBorder* Body = Cast<UBorder>(Panel_Sections->GetParent()))
	{
		Body->SetContent(Content);
		return;
	}
	UBorder* Frame = CastChecked<UBorder>(WidgetTree->RootWidget);
	UVerticalBox* Column = CastChecked<UVerticalBox>(Frame->GetContent());
	Panel_Sections->RemoveFromParent();
	Content->RemoveFromParent();
	Column->AddChildToVerticalBox(Content)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
}
