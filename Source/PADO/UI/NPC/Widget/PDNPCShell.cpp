#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCTradePage.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/PDUISettings.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"

UCommonTextBlock* UPDNPCTradeWidget::AddText(UVerticalBox* Parent, FText Label, bool bMuted, bool bTitle, FName Variant)
{
	return PDNPCDesigner::AddText(this, Parent, TextRowClass, Label, bMuted, bTitle, Variant);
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
	NPC_BIND(USizeBox, QuestHost, "QuestHost");
	NPC_BIND(UVerticalBox, QuestFallback, "QuestFallback");
	NPC_BIND(UWidgetSwitcher, ServiceSwitcher, "ServiceSwitcher");
	NPC_BIND(UHorizontalBox, TabRow, "ServiceTabs");
	NPC_BIND(UPDInputKeyWidget, PreviousTabHint, "PreviousTabHint");
	NPC_BIND(UPDInputKeyWidget, NextTabHint, "NextTabHint");
	NPC_BIND(UVerticalBox, PendingPage, "PendingPage");
	NPC_BIND(UVerticalBox, DialogPage, "DialogPage");
	NPC_BIND(UHorizontalBox, DialogButtonRow, "DialogButtons");
#define NPC_SELF(Type, Field) NPC_BIND(Type, Field, #Field)
	NPC_SELF(UCommonTextBlock, CreditsText);
	NPC_SELF(UCommonTextBlock, ShopNameText); NPC_SELF(UCommonTextBlock, StatusLabel);
	NPC_SELF(UCommonTextBlock, SaveLabel); NPC_SELF(UCommonTextBlock, GreetingText);
	NPC_SELF(UCommonTextBlock, DialogLockText); NPC_SELF(UCommonTextBlock, CloseHint);
	NPC_SELF(UPDButtonBase, CloseButton); NPC_SELF(UPDButtonBase, RetryButton); NPC_SELF(UPDButtonBase, SaveRetryButton);
#undef NPC_SELF
#undef NPC_BIND
	if (!ensureMsgf(ServiceSwitcher && CloseButton && PendingPage,
		TEXT("NPC shell is missing required controls. Check WBP_NPCShell."))) return Super::RebuildWidget();
	if (!TradePage->BindLayout(bBind)) return Super::RebuildWidget();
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
		if (DialogClose) DialogClose->OnClicked().AddWeakLambda(this, [this] { RequestBack(); });
		DesignerDialogButtons.Add(DialogClose);
		CloseButton->OnClicked().AddWeakLambda(this, [this] { RequestBack(); });
		RetryButton->OnClicked().AddWeakLambda(this, [this] { if (ServiceViewModel) ServiceViewModel->Retry(); });
		SaveRetryButton->OnClicked().AddWeakLambda(this, [this] { if (ServiceViewModel) ServiceViewModel->RetrySave(); });
		RetryButton->SetButtonText(UPDServiceViewModel::Text(TEXT("Button.Retry")));
		SaveRetryButton->SetButtonText(UPDServiceViewModel::Text(TEXT("Button.SaveRetry")));
		ApplyServiceTabs();
	}
	return Super::RebuildWidget();
}
