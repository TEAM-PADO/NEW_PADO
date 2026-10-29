// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryScreenWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDEquipmentPanelWidget.h"
#include "UI/Inventory/PDInventoryContainerPanelWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDInventoryScreenWidget::BuildScreenLayout()
{
	// Authored layout owns dimensions, column spacing and alignment.
	if (GetWidgetFromName(TEXT("InventoryAuthoredLayout")))
	{
		InventoryTitle = Cast<UTextBlock>(GetWidgetFromName(TEXT("InventoryScreenTitle")));
		InventoryFooter = Cast<UTextBlock>(GetWidgetFromName(TEXT("InventoryControlHints")));
		if (InventoryTitle) InventoryTitle->SetText(PDInventoryUI::GetText(TEXT("Inventory.Title")));
		if (InventoryFooter) InventoryFooter->SetText(PDInventoryUI::GetText(TEXT("Screen.Controls")));
		if (auto* Close = Cast<UButton>(GetWidgetFromName(TEXT("InventoryCloseButton")))) Close->OnClicked.AddDynamic(this, &ThisClass::HandleCloseClicked);
		Widget_EquipmentPanel->SetCellSize(GetCellSize());
		ApplyScreenLayoutTheme();
		return;
	}
	const UPDInventoryUISettings* Settings = GetDefault<UPDInventoryUISettings>();
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("InventoryScreenLayout"));
	if (Border_ScreenDim)
	{
		Border_ScreenDim->RemoveFromParent();
		UCanvasPanelSlot* DimSlot = Root->AddChildToCanvas(Border_ScreenDim);
		DimSlot->SetAnchors(FAnchors(0, 0, 1, 1));
		DimSlot->SetOffsets(FMargin(0));
	}
	UScaleBox* Scale = WidgetTree->ConstructWidget<UScaleBox>();
	Scale->SetStretch(EStretch::ScaleToFit);
	UCanvasPanelSlot* ScaleSlot = Root->AddChildToCanvas(Scale);
	ScaleSlot->SetAnchors(FAnchors(0, 0, 1, 1));
	ScaleSlot->SetOffsets(FMargin(24));
	USizeBox* DesignSize = WidgetTree->ConstructWidget<USizeBox>();
	DesignSize->SetWidthOverride(1760);
	DesignSize->SetHeightOverride(990);
	Scale->SetContent(DesignSize);
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	DesignSize->SetContent(Layout);

	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	InventoryTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("InventoryScreenTitle"));
	InventoryTitle->SetText(PDInventoryUI::GetText(TEXT("Inventory.Title")));
	Header->AddChildToHorizontalBox(InventoryTitle)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UButton* CloseButton = WidgetTree->ConstructWidget<UButton>();
	UTextBlock* CloseText = WidgetTree->ConstructWidget<UTextBlock>();
	CloseText->SetText(PDInventoryUI::GetText(TEXT("Screen.Close")));
	CloseButton->SetContent(CloseText);
	CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleCloseClicked);
	Header->AddChildToHorizontalBox(CloseButton)->SetVerticalAlignment(VAlign_Center);
	Layout->AddChildToVerticalBox(Header)->SetPadding(FMargin(0, 0, 0, 16));

	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("InventoryWorkArea"));
	Panel_WorkArea = Columns;
	UVerticalBoxSlot* ColumnsSlot = Layout->AddChildToVerticalBox(Columns);
	ColumnsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	const float PanelPadding = Theme.PanelPadding.Left + Theme.PanelPadding.Right + 16.0f;
	auto AddColumn = [&](UWidget* Widget, const float Width, const bool bFill)
	{
		Widget->RemoveFromParent();
		USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>();
		if (!bFill) Size->SetWidthOverride(Width);
		Size->SetContent(Widget);
		UHorizontalBoxSlot* Slot = Columns->AddChildToHorizontalBox(Size);
		Slot->SetPadding(FMargin(Columns->GetChildrenCount() > 1 ? Settings->SectionSpacing : 0, 0, 0, 0));
		if (bFill) Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	};
	AddColumn(Widget_EquipmentPanel, GetCellSize() * 3 + PanelPadding, false);
	AddColumn(Widget_PlayerInventory, GetCellSize() * Settings->ScreenGridColumns + PanelPadding + 16, false);
	if (Widget_ExternalInventory) AddColumn(Widget_ExternalInventory, 0, true);
	Widget_EquipmentPanel->SetCellSize(GetCellSize());

	InventoryFooter = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("InventoryControlHints"));
	InventoryFooter->SetText(PDInventoryUI::GetText(TEXT("Screen.Controls")));
	InventoryFooter->SetJustification(ETextJustify::Center);
	Layout->AddChildToVerticalBox(InventoryFooter)->SetPadding(FMargin(0, 16, 0, 0));
	if (Text_Status)
	{
		Text_Status->RemoveFromParent();
		Layout->AddChildToVerticalBox(Text_Status)->SetPadding(FMargin(0, 8, 0, 0));
	}
	WidgetTree->RootWidget = Root;
	ApplyScreenLayoutTheme();
}

void UPDInventoryScreenWidget::ApplyScreenLayoutTheme()
{
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	if (InventoryTitle)
	{
		FSlateFontInfo Font = Theme.TitleFont.FontObject ? Theme.TitleFont : Theme.BodyFont;
		if (!Font.FontObject) Font = FCoreStyle::GetDefaultFontStyle("Bold", Theme.TitleFontSize);
		Font.Size = PDInventoryUI::Style::Screen;
		InventoryTitle->SetFont(Font);
		InventoryTitle->SetColorAndOpacity(Theme.Foreground);
	}
	if (InventoryFooter)
	{
		auto Font = InventoryFooter->GetFont();
		Font.Size = PDInventoryUI::Style::Hint;
		Font.TypefaceFontName = TEXT("Regular");
		InventoryFooter->SetFont(Font);
		InventoryFooter->SetColorAndOpacity(Theme.Muted);
	}
}

void UPDInventoryScreenWidget::HandleCloseClicked()
{
	DeactivateWidget();
}
