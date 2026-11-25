// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryLayout.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryPresentation.h"

UBorder* PDInventoryLayout::MakePanel(UWidgetTree& Tree, UTextBlock& Title, UWidget& Content, const FPDInventoryFrameAppearance& Appearance)
{
	Title.RemoveFromParent();
	Content.RemoveFromParent();
	UBorder* Frame = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InventoryPanelFrame"));
	UVerticalBox* Column = Tree.ConstructWidget<UVerticalBox>();
	Frame->SetContent(Column);
	Column->AddChildToVerticalBox(&Title)->SetPadding(FMargin(0, 0, 0, PDInventoryUI::GetPresentation(Tree.GetOuter()).SectionSpacing));
	UVerticalBoxSlot* Body = Column->AddChildToVerticalBox(&Content);
	Body->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Appearance.ApplyTo(*Frame);
	return Frame;
}

void FPDInventoryFrameAppearance::ApplyTo(UBorder& Frame) const
{
	Frame.SetBrush(Brush);
	Frame.SetBrushColor(BrushColor);
	Frame.SetPadding(Padding);
}
