// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryContainerPanelWidget.h"

#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"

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
	if (UVerticalBoxSlot* SectionSlot = Cast<UVerticalBoxSlot>(Panel_Sections->AddChild(Section)))
	{
		SectionSlot->SetPadding(FMargin(0.0f, 5.0f));
		SectionSlot->SetHorizontalAlignment(HAlign_Left);
		SectionSlot->SetVerticalAlignment(VAlign_Top);
		SectionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	}
}

void UPDInventoryContainerPanelWidget::ClearSections()
{
	Panel_Sections->ClearChildren();
}
