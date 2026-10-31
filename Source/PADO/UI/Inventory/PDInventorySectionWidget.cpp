// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventorySectionWidget.h"

#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryUISettings.h"

namespace
{
	void PaintGeneratedFrame(UBorder& Frame, const UPDUITheme& Theme)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		Brush.OutlineSettings.CornerRadii = FVector4(2);
		Brush.OutlineSettings.Width = 1;
		Brush.OutlineSettings.Color = Theme.Line;
		Frame.SetBrush(Brush);
		Frame.SetBrushColor(PDInventoryUI::GetBodyColor(Theme));
	}
}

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
	Frame->SetPadding(FMargin(8));
	Frame->SetContent(Layout);
	// This frame is generated here; the authored title and content keep their own design.
	PaintGeneratedFrame(*Frame, PDInventoryUI::GetTheme(this));
	WidgetTree->RootWidget = Frame;
}

void UPDInventorySectionWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (!bApplyUITheme || PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) return;
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	auto Font = Text_SectionName->GetFont();
	Font.Size = Theme.BodyFontSize;
	Text_SectionName->SetFont(Font);
	Text_SectionName->SetColorAndOpacity(Theme.Foreground);
	if (UBorder* Frame = Cast<UBorder>(WidgetTree->RootWidget))
	{
		PaintGeneratedFrame(*Frame, Theme);
	}
	if (UBorder* Content = Cast<UBorder>(Panel_Content))
	{
		Content->SetPadding(FMargin(0));
		Content->SetBrushColor(FLinearColor::Transparent);
	}
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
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
