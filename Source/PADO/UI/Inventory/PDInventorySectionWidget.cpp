// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventorySectionWidget.h"

#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"

void UPDInventorySectionWidget::SetSectionTitle(const FText& InTitle)
{
	Text_SectionName->SetText(InTitle);
}

void UPDInventorySectionWidget::SetContent(UWidget* InContent)
{
	// Border·SizeBox처럼 자식을 하나만 받는 패널은 이미 자식이 있으면 넣지 못하므로 먼저 비운다.
	Panel_Content->ClearChildren();
	if (InContent)
	{
		Panel_Content->AddChild(InContent);
	}
}
