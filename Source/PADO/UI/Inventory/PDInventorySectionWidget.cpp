// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventorySectionWidget.h"

#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryUISettings.h"

void UPDInventorySectionWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) return;
	Text_SectionName->RemoveFromParent();
	Panel_Content->RemoveFromParent();
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("InventorySectionLayout"));
	Layout->AddChildToVerticalBox(Text_SectionName)->SetPadding(FMargin(0, 0, 0, PDInventoryUI::GetPresentation(this).SectionSpacing));
	Layout->AddChildToVerticalBox(Panel_Content);
	UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InventorySectionFrame"));
	Frame->SetContent(Layout);
	AssembledFrame.ApplyTo(*Frame);
	WidgetTree->RootWidget = Frame;
}

void UPDInventorySectionWidget::SetSectionTitle(const FText& InTitle)
{
	Text_SectionName->SetText(InTitle);
}

void UPDInventorySectionWidget::SetContent(UWidget* InContent, const bool bFillAvailableHeight)
{
	if (UVerticalBoxSlot* ContentSlot = Cast<UVerticalBoxSlot>(Panel_Content->Slot))
		ContentSlot->SetSize(FSlateChildSize(bFillAvailableHeight ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic));
	// Border·SizeBox처럼 자식을 하나만 받는 패널은 이미 자식이 있으면 넣지 못하므로 먼저 비운다.
	Panel_Content->ClearChildren();
	if (InContent)
	{
		Panel_Content->AddChild(InContent);
	}
}
