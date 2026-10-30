// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryLayout.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryPresentation.h"

UBorder* PDInventoryLayout::MakePanel(UWidgetTree& Tree, UTextBlock& Title, UWidget& Content, const UPDUITheme& Theme, const bool bApplyTitleTheme)
{
	Title.RemoveFromParent();
	Content.RemoveFromParent();
	UBorder* Frame = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InventoryPanelFrame"));
	UVerticalBox* Column = Tree.ConstructWidget<UVerticalBox>();
	Frame->SetContent(Column);
	Column->AddChildToVerticalBox(&Title)->SetPadding(FMargin(0, 0, 0, PDInventoryUI::GetPresentation(Tree.GetOuter()).SectionSpacing));
	UVerticalBoxSlot* Body = Column->AddChildToVerticalBox(&Content);
	Body->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ApplyPanelTheme(*Frame, bApplyTitleTheme ? &Title : nullptr, Theme);
	return Frame;
}

void PDInventoryLayout::ApplyPanelTheme(UBorder& Panel, UTextBlock* Title, const UPDUITheme& Theme)
{
	Panel.SetPadding(Theme.PanelPadding);
	FSlateBrush FrameBrush;
	FrameBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	FrameBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	FrameBrush.OutlineSettings.CornerRadii = FVector4(2);
	FrameBrush.OutlineSettings.Width = 1;
	FrameBrush.OutlineSettings.Color = Theme.Line;
	Panel.SetBrush(FrameBrush);
	Panel.SetBrushColor(Theme.Panel.CopyWithNewOpacity(.95f));
	if (!Title) return;
	FSlateFontInfo Font = Theme.TitleFont.FontObject ? Theme.TitleFont : Theme.BodyFont;
	if (!Font.FontObject) Font = FCoreStyle::GetDefaultFontStyle("Bold", Theme.BodyFontSize + 4);
	Font.Size = Theme.BodyFontSize + 4;
	Title->SetFont(Font);
	Title->SetColorAndOpacity(Theme.Foreground);
}
