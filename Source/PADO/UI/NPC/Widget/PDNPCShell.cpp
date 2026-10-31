#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/PDUISettings.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/ScrollBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"

UCommonTextBlock* UPDNPCTradeWidget::AddText(UVerticalBox* Parent, FText Label, bool bMuted, bool bTitle, FName Variant)
{
	return PDNPCDesigner::AddText(this, Parent, TextRowClass, Label, bMuted, bTitle, Variant);
}

UUserWidget* UPDNPCTradeWidget::MountView(TObjectPtr<UUserWidget>& View, TSubclassOf<UUserWidget> Class)
{
	if (!Class || !PendingPage) return nullptr;
	if (!View || View->GetClass() != Class) View = CreateWidget<UUserWidget>(this, Class);
	if (View && View->GetParent() != PendingPage)
	{
		PendingPage->ClearChildren();
		PendingPage->AddChildToVerticalBox(View);
	}
	return View;
}

UPDButtonBase* UPDNPCTradeWidget::AddListEntry(UVerticalBox* Parent, FText Label, FText Hint, TFunction<void()> Action, bool bLocked, bool bCompleted)
{
	UUserWidget* Row = ListEntryClass ? CreateWidget<UUserWidget>(this, ListEntryClass) : nullptr;
	if (!Row || !Parent) return nullptr;
	auto* Button = Cast<UPDButtonBase>(Row->GetWidgetFromName(TEXT("EntryButton")));
	auto* HintText = Cast<UCommonTextBlock>(Row->GetWidgetFromName(TEXT("EntryHint")));
	if (!Button || !HintText) return nullptr;
	Button->SetButtonText(Label);
	Button->OnClicked().AddWeakLambda(this, [Action = MoveTemp(Action)] { Action(); });
	HintText->SetText(Hint);
	HintText->SetVisibility(Hint.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (UWidget* Icon = Row->GetWidgetFromName(TEXT("EntryLockIcon"))) Icon->SetVisibility(bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* Icon = Row->GetWidgetFromName(TEXT("EntryCompleteIcon"))) Icon->SetVisibility(bCompleted ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	Parent->AddChildToVerticalBox(Row);
	return Button;
}

TSharedRef<SWidget> UPDNPCTradeWidget::RebuildWidget()
{
	if (!PDNPCDesigner::InstallLayout(this, ShellViewClass)) return Super::RebuildWidget();
	const bool bBind = CloseButton != PDNPCDesigner::FindWidget(this, TEXT("CloseButton"));
#define NPC_BIND(Type, Field, Name) Field = Cast<Type>(PDNPCDesigner::FindWidget(this, TEXT(Name)))
	NPC_BIND(UImage, ScreenShade, "Image_Dim");
	NPC_BIND(USizeBox, ScreenSize, "ScreenSize");
	NPC_BIND(UBorder, ScreenBorder, "Border_Window");
	NPC_BIND(USizeBox, DialogSize, "DialogSize");
	NPC_BIND(USizeBox, ServiceSize, "ServiceSize");
	NPC_BIND(USizeBox, TradeSize, "TradeSize");
	NPC_BIND(USizeBox, InventoryHost, "InventoryHost");
	NPC_BIND(UVerticalBox, InventoryFallback, "InventoryFallback");
	NPC_BIND(UUniformGridPanel, InventoryGrid, "InventoryGrid");
	NPC_BIND(UVerticalBox, DetailColumn, "TradeDetail");
	NPC_BIND(USizeBox, QuestHost, "QuestHost");
	NPC_BIND(UVerticalBox, QuestFallback, "QuestFallback");
	NPC_BIND(UWidgetSwitcher, ServiceSwitcher, "ServiceSwitcher");
	NPC_BIND(UWidgetSwitcher, TradeSwitcher, "TradeSwitcher");
	NPC_BIND(UUniformGridPanel, OfferGrid, "OfferGrid");
	NPC_BIND(UHorizontalBox, ShopTabRow, "ShopTabs");
	NPC_BIND(UCommonTextBlock, ShopEmptyText, "ShopEmptyText");
	NPC_BIND(USizeBox, SaleHost, "SaleSlotsHost");
	NPC_BIND(UHorizontalBox, TabRow, "ServiceTabs");
	NPC_BIND(UPDInputKeyWidget, PreviousTabHint, "PreviousTabHint");
	NPC_BIND(UPDInputKeyWidget, NextTabHint, "NextTabHint");
	NPC_BIND(UVerticalBox, PendingPage, "PendingPage");
	NPC_BIND(UVerticalBox, DialogPage, "DialogPage");
	NPC_BIND(UHorizontalBox, DialogButtonRow, "DialogButtons");
#define NPC_SELF(Type, Field) NPC_BIND(Type, Field, #Field)
	NPC_SELF(UCommonTextBlock, SelectedName); NPC_SELF(UCommonTextBlock, SelectedDescription);
	NPC_SELF(UCommonTextBlock, QuantityText); NPC_SELF(UCommonTextBlock, QuantityLabel);
	NPC_SELF(UCommonTextBlock, TotalText); NPC_SELF(UCommonTextBlock, CreditsText);
	NPC_SELF(UCommonTextBlock, ShopNameText); NPC_SELF(UCommonTextBlock, StatusLabel);
	NPC_SELF(UCommonTextBlock, SaveLabel); NPC_SELF(UCommonTextBlock, GreetingText);
	NPC_SELF(UCommonTextBlock, DialogLockText); NPC_SELF(UCommonTextBlock, CloseHint);
	NPC_SELF(UImage, SelectedImage);
	NPC_SELF(UPDButtonBase, BuyTab); NPC_SELF(UPDButtonBase, SellTab);
	NPC_SELF(UPDButtonBase, MinusButton); NPC_SELF(UPDButtonBase, PlusButton);
	NPC_SELF(UPDButtonBase, ConfirmButton); NPC_SELF(UPDButtonBase, ResetButton);
	NPC_SELF(UPDButtonBase, CloseButton); NPC_SELF(UPDButtonBase, RetryButton); NPC_SELF(UPDButtonBase, SaveRetryButton);
#undef NPC_SELF
#undef NPC_BIND
	if (!ensureMsgf(ServiceSwitcher && TradeSwitcher && CloseButton && PendingPage && InventoryHost && SelectedName,
		TEXT("NPC shell is missing required controls. Check WBP_NPCShell."))) return Super::RebuildWidget();
	if (bBind)
	{
		AuthoredTabSlots.Reset();
		const auto* Settings = GetDefault<UPDUISettings>();
		PreviousTabHint->SetKey(Settings->NPCPreviousTabKey);
		NextTabHint->SetKey(Settings->NPCNextTabKey);
		TabButtons.Reset(); DesignerDialogButtons.Reset();
		for (EPDServiceTab Tab : {EPDServiceTab::Trade, EPDServiceTab::Craft, EPDServiceTab::Quest, EPDServiceTab::CoreCraft, EPDServiceTab::Upgrade})
		{
			const FString Suffix = StaticEnum<EPDServiceTab>()->GetNameStringByValue(static_cast<int64>(Tab));
			auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, FName(*(TEXT("Tab_") + Suffix))));
			auto* DialogButton = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, FName(*(TEXT("Dialog_") + Suffix))));
			for (auto* Action : {Button, DialogButton}) if (Action) Action->OnClicked().AddWeakLambda(this, [this, Tab] { ShowServiceTab(Tab); });
			TabButtons.Add(Button); DesignerDialogButtons.Add(DialogButton);
		}
		auto* DialogClose = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, TEXT("Dialog_Close")));
		if (DialogClose) DialogClose->OnClicked().AddWeakLambda(this, [this] { CloseScreen(); });
		DesignerDialogButtons.Add(DialogClose);
		ShopTabButtons.Reset();
		for (EPDShopTab Tab : {EPDShopTab::Other, EPDShopTab::Weapon, EPDShopTab::Ammo, EPDShopTab::Gear, EPDShopTab::Consumable})
		{
			const FString Suffix = Tab == EPDShopTab::Other ? TEXT("All") : StaticEnum<EPDShopTab>()->GetNameStringByValue(static_cast<int64>(Tab));
			auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, FName(*(TEXT("ShopFilter_") + Suffix))));
			if (Button) Button->OnClicked().AddWeakLambda(this, [this, Tab] { ShowShopTab(Tab); });
			ShopTabButtons.Add(Button);
		}
		CloseButton->OnClicked().AddWeakLambda(this, [this] { CloseScreen(); });
		BuyTab->OnClicked().AddWeakLambda(this, [this] { DismissOfferPreview(); bShowInventoryInBuy = false; if (ViewModel) ViewModel->SetMode(EPDTradeMode::Buy); });
		SellTab->OnClicked().AddWeakLambda(this, [this] { DismissOfferPreview(); if (ViewModel) ViewModel->SetMode(EPDTradeMode::Sell); });
		if (auto* Toggle = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, TEXT("TradeInventoryToggle"))))
			Toggle->OnClicked().AddWeakLambda(this, [this] { if (IsBusy()) return; DismissOfferPreview(); bShowInventoryInBuy = !bShowInventoryInBuy; Render(); });
		for (const auto& Action : {TPair<const TCHAR*, int32>(TEXT("ContextMinus"), -1), TPair<const TCHAR*, int32>(TEXT("ContextPlus"), 1)})
			if (auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, FName(Action.Key))))
				Button->OnClicked().AddWeakLambda(this, [this, Delta = Action.Value] { if (bOfferPinned) ChangeQuantity(Delta); });
		if (auto* Max = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, TEXT("ContextMax"))))
			Max->OnClicked().AddWeakLambda(this, [this] { if (bOfferPinned && ViewModel && !IsBusy()) ViewModel->SetBuyQuantity(ViewModel->GetMaxBuyQuantity()); });
		if (auto* Confirm = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, TEXT("ContextConfirm"))))
			Confirm->OnClicked().AddWeakLambda(this, [this] { if (bOfferPinned && IsMinimalBuyShown() && ViewModel) ViewModel->ConfirmTrade(); });
		MinusButton->OnClicked().AddWeakLambda(this, [this] { ChangeQuantity(-1); });
		PlusButton->OnClicked().AddWeakLambda(this, [this] { ChangeQuantity(1); });
		ConfirmButton->OnClicked().AddWeakLambda(this, [this] { if (ViewModel) ViewModel->ConfirmTrade(); });
		ResetButton->OnClicked().AddWeakLambda(this, [this] { if (ViewModel) ViewModel->ResetDraft(); });
		RetryButton->OnClicked().AddWeakLambda(this, [this] { if (ServiceViewModel) ServiceViewModel->Retry(); });
		SaveRetryButton->OnClicked().AddWeakLambda(this, [this] { if (ServiceViewModel) ServiceViewModel->RetrySave(); });
		RetryButton->SetButtonText(UPDServiceViewModel::Text(TEXT("Button.Retry")));
		SaveRetryButton->SetButtonText(UPDServiceViewModel::Text(TEXT("Button.SaveRetry")));
		if (const auto GridClass = PDInventoryUI::GetPresentation(this).GridClass.LoadSynchronous())
		{
			SaleGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
			SaleGrid->SetExternalItemHandlers(FPDItemTileDrag::CreateUObject(this, &ThisClass::MakeSaleDrag),
				FPDItemTileAction::CreateUObject(this, &ThisClass::HandleSaleDoubleClick), FPDItemTileAction::CreateUObject(this, &ThisClass::HandleSaleClick));
			Cast<UScrollBox>(SaleHost->GetContent())->AddChild(SaleGrid);
		}
		ApplyServiceTabs();
	}
	return Super::RebuildWidget();
}
