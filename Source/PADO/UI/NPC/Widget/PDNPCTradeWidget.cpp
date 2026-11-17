#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCShortcutButton.h"
#include "UI/NPC/Widget/PDNPCTradePage.h"
#include "UI/NPC/Widget/PDNPCServicePages.h"
#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "NPC/PDServiceNPC.h"

#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/Enum/PDQuestMarker.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/PDNPCButtonStyle.h"
#include "UI/NPC/PDNPCPanel.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"
#include "Character/PDPlayerController.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"
#include "InputCoreTypes.h"

namespace
{

	const EPDServiceTab AllServiceTabs[] = {
		EPDServiceTab::Trade, EPDServiceTab::Craft, EPDServiceTab::Quest, EPDServiceTab::CoreCraft, EPDServiceTab::Upgrade};

	/** 화면 전환기 순서다. 제작·코어 제작·연구는 연결 전까지 준비 중 화면 하나를 같이 쓴다. 대화는 NPC를 처음 열 때의 화면이다. */
	constexpr int32 TradePageIndex = 0;
	constexpr int32 QuestPageIndex = 1;
	constexpr int32 PendingPageIndex = 2;
	constexpr int32 DialogPageIndex = 3;

	const TCHAR* TabKey(const EPDServiceTab Tab)
	{
		switch (Tab)
		{
		case EPDServiceTab::Craft:
			return TEXT("Tab.Craft");
		case EPDServiceTab::Quest:
			return TEXT("Tab.Quest");
		case EPDServiceTab::CoreCraft:
			return TEXT("Tab.CoreCraft");
		case EPDServiceTab::Upgrade:
			return TEXT("Tab.Upgrade");
		default:
			return TEXT("Tab.Trade");
		}
	}

}

FPDNPCMenuBookmark UPDNPCTradeWidget::CaptureMenuBookmark() const
{
	FPDNPCMenuBookmark Result;
	Result.ServiceTab = GetActiveTab();
	Result.ShopTab = GetActiveShopTab();
	if (Result.ServiceTab == EPDServiceTab::Quest)
	{
		ServiceQuestPage->CaptureMenuBookmark(Result);
		return Result;
	}
	if (Result.ServiceTab == EPDServiceTab::Upgrade)
	{
		ResearchPage->CaptureMenuBookmark(Result);
		return Result;
	}
	if (Result.ServiceTab == EPDServiceTab::Craft || Result.ServiceTab == EPDServiceTab::CoreCraft)
	{
		CraftPage->CaptureMenuBookmark(Result);
		return Result;
	}
	if (ViewModel)
	{
		Result.Mode = ViewModel->Mode;
		Result.OfferId = ViewModel->SelectedOfferId;
		Result.Quantity = ViewModel->BuyQuantity;
		Result.SellLines = ViewModel->SellLines;
	}
	if (const auto* Scroll = Cast<UScrollBox>(PDNPCDesigner::FindWidget(this, TEXT("OfferScroll"))))
		Result.ScrollOffset = Scroll->GetScrollOffset();
	return Result;
}

void UPDNPCTradeWidget::RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark)
{
	ShowServiceTab(Bookmark.ServiceTab);
	if (Bookmark.ServiceTab == EPDServiceTab::Quest)
	{
		if (GetActiveTab() == Bookmark.ServiceTab) ServiceQuestPage->RestoreMenuBookmark(Bookmark);
		return;
	}
	if (Bookmark.ServiceTab == EPDServiceTab::Upgrade)
	{
		if (GetActiveTab() == Bookmark.ServiceTab) ResearchPage->RestoreMenuBookmark(Bookmark);
		return;
	}
	if (Bookmark.ServiceTab == EPDServiceTab::Craft || Bookmark.ServiceTab == EPDServiceTab::CoreCraft)
	{
		if (GetActiveTab() == Bookmark.ServiceTab) CraftPage->RestoreMenuBookmark(Bookmark);
		return;
	}
	ShowShopTab(Bookmark.ShopTab);
	if (ViewModel && ViewModel->bSnapshotKnown && !ViewModel->bBusy)
	{
		ViewModel->SetMode(Bookmark.Mode);
		if (!Bookmark.OfferId.IsNone() && ViewModel->SelectOffer(Bookmark.OfferId))
		{
			const int32 Maximum = ViewModel->GetMaxBuyQuantity();
			if (Maximum > 0) ViewModel->SetBuyQuantity(FMath::Clamp(Bookmark.Quantity, 1, Maximum));
		}
		for (const auto& Line : Bookmark.SellLines)
			if (const auto* Stack = ViewModel->FindStack(Line.EntryId); Stack && Stack->bCanTrade && Stack->AvailableQuantity > 0)
				RegisterSale(Line.EntryId, FMath::Min(Line.Quantity, Stack->AvailableQuantity));
	}
	if (auto* Scroll = Cast<UScrollBox>(PDNPCDesigner::FindWidget(this, TEXT("OfferScroll"))))
		Scroll->SetScrollOffset(Bookmark.ScrollOffset);
}

UPDNPCTradeWidget::UPDNPCTradeWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	TradePage = CreateDefaultSubobject<UPDNPCTradePage>(TEXT("TradePage"));
	CraftPage = CreateDefaultSubobject<UPDNPCCraftPage>(TEXT("CraftPage"));
	ServiceQuestPage = CreateDefaultSubobject<UPDNPCQuestPage>(TEXT("ServiceQuestPage"));
	ResearchPage = CreateDefaultSubobject<UPDNPCResearchPage>(TEXT("ResearchPage"));
	bIsBackHandler = true;
	InventoryPresentation = GetDefault<UPDInventoryUISettings>()->TradePresentation;
	bApplyUITheme = false;
	InputMode = EPDUIInputMode::Menu;
	ViewModelClass = UPDTradeViewModel::StaticClass();
	NPCPanelClass = UPDNPCPanel::StaticClass();
	NPCButtonStyle = UPDNPCButtonStyle::StaticClass();
	NPCPrimaryButtonStyle = UPDNPCPrimaryButtonStyle::StaticClass();
	static ConstructorHelpers::FClassFinder<UUserWidget> CraftLayout(TEXT("/Game/PADO/UI/NPC/WBP_NPCCraftView"));
	if (CraftLayout.Succeeded()) CraftViewClass = CraftLayout.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ShellViewClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCShell"));
	if (ShellViewClassAsset.Succeeded()) ShellViewClass = ShellViewClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> QuestViewClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCQuestView"));
	if (QuestViewClassAsset.Succeeded()) QuestViewClass = QuestViewClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ResearchViewClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchView"));
	if (ResearchViewClassAsset.Succeeded()) ResearchViewClass = ResearchViewClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ResearchTrackClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchTrack"));
	if (ResearchTrackClassAsset.Succeeded()) ResearchTrackClass = ResearchTrackClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ResearchStageRowClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchStageRow"));
	if (ResearchStageRowClassAsset.Succeeded()) ResearchStageRowClass = ResearchStageRowClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ListEntryClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCListEntry"));
	if (ListEntryClassAsset.Succeeded()) ListEntryClass = ListEntryClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> TextRowClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCTextRow"));
	if (TextRowClassAsset.Succeeded()) TextRowClass = TextRowClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UPDNPCServiceItemWidget> ServiceItemClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCServiceItem"));
	if (ServiceItemClassAsset.Succeeded()) ServiceItemClass = ServiceItemClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UPDTradeItemButton> TradeItemClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCTradeItem"));
	if (TradeItemClassAsset.Succeeded()) TradeItemClass = TradeItemClassAsset.Class;
	// 빈 곳을 눌러도 초점이 창에 남아야 Q·E 탭 이동이 여기로 온다.
	SetIsFocusable(true);
}

TOptional<FUIInputConfig> UPDNPCTradeWidget::GetDesiredInputConfig() const
{
	FUIInputConfig Config(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
	Config.bIgnoreMoveInput = true;
	Config.bIgnoreLookInput = true;
	return Config;
}

void UPDNPCTradeWidget::NativeConstruct()
{
	Super::NativeConstruct();
	InitializeJournalFeedback();
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			ViewModel = Cast<UPDTradeViewModel>(UI->FindOrCreateViewModel(ViewModelClass));
		}
	}
	if (ViewModel)
	{
		ViewModel->AddFieldValueChangedDelegate(UPDTradeViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleStateChanged));
	}
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			ServiceViewModel = UI->FindOrCreateViewModel<UPDServiceViewModel>();
		}
	}
	if (ServiceViewModel)
	{
		// 창을 새로 열면 앞선 NPC의 결과 문구는 지운다(처리 중이면 남는다).
		ServiceViewModel->ClearStatus();
		ServiceViewModel->AddFieldValueChangedDelegate(UPDServiceViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleStateChanged));
	}
	bServiceLocked = false;
	BindStationNavigation();
	TradePage->OnConstruct();
	if (QuestWidget) QuestHost->SetContent(QuestWidget);
	Render();
}

void UPDNPCTradeWidget::NativeDestruct()
{
	ShutdownJournalFeedback();
	PendingConversationNPC.Reset();
	ConversationCamera.Stop();
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = nullptr;
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (ServiceViewModel) ServiceViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UPDNPCTradeWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (const auto* NPC = PendingConversationNPC.Get(); NPC && ServiceBinding)
		ConversationCamera.Start(*this, *NPC);
	PendingConversationNPC.Reset();
}

void UPDNPCTradeWidget::NativeOnDeactivated()
{
	PendingConversationNPC.Reset();
	ConversationCamera.Stop();
	// CommonUI may keep a deactivated widget's Slate tree alive in its pool.
	// Release the local draft before external OnDeactivated handlers can reuse the screen.
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = nullptr;
	Super::NativeOnDeactivated();
}

void UPDNPCTradeWidget::HandleStateChanged(UObject*, UE::FieldNotification::FFieldId)
{
	Render();
}

void UPDNPCTradeWidget::SetInventoryWidget(UUserWidget* Widget)
{
	TradePage->SetInventoryWidget(Widget);
}

void UPDNPCTradeWidget::SetQuestWidget(UUserWidget* Widget)
{
	if (Widget && (Widget == this || Widget->GetOwningLocalPlayer() != GetOwningLocalPlayer())) return;
	QuestWidget = Widget;
	if (QuestHost) QuestHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : QuestFallback.Get());
}

bool UPDNPCTradeWidget::RegisterSale(FName StackId, int32 Quantity)
{
	return TradePage->RegisterSale(StackId, Quantity);
}

bool UPDNPCTradeWidget::SellFromInventory(FName StackId, int32 Quantity, int32 TargetSlot)
{
	return TradePage->SellFromInventory(StackId, Quantity, TargetSlot);
}

int32 UPDNPCTradeWidget::GetSaleColumns() const
{
	return TradePage->GetSaleColumns();
}

void UPDNPCTradeWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	TradePage->UpdateOfferPreviewHover();
	RefreshServiceTrade();
	// 출격 준비 상태는 정거장 상태로 모두에게 복제된다. 바뀌면 서비스 버튼을 잠그거나 푼다.
	const APlayerController* Owner = GetOwningPlayer();
	if (const UPDInventoryCommandComponent* Commands = Owner ? Owner->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr)
	{
		SetServiceLocked(Commands->IsStationServiceLocked());
	}
	TradePage->UpdateSaleGridSize();
	TradePage->UpdateOfferGridSize();
	CraftPage->UpdateRecipeGridSize();
}

bool UPDNPCTradeWidget::ReturnSaleToInventory(const FName StackId)
{
	return TradePage->ReturnSaleToInventory(StackId);
}

bool UPDNPCTradeWidget::MoveSaleSlot(const FName StackId, const int32 TargetSlot)
{
	return TradePage->MoveSaleSlot(StackId, TargetSlot);
}

void UPDNPCTradeWidget::Render()
{
	if (!ServiceSwitcher) return;
	UpdateArtisanLayout();
	const bool bBusy = IsBusy();
	const bool bTradeShown = !bDialogShown && ActiveTab == EPDServiceTab::Trade;
	const bool bMinimalBuy = TradePage->IsMinimalBuyShown();
	if (ScreenBorder)
	{
		const bool bCraftFrame = !bDialogShown && (ActiveTab == EPDServiceTab::Craft || ActiveTab == EPDServiceTab::CoreCraft)
			&& PDNPCDesigner::FindWidget(this, TEXT("CraftFrameStyle"));
		const auto* Style = Cast<UBorder>(PDNPCDesigner::FindWidget(this, bCraftFrame ? TEXT("CraftFrameStyle") : bMinimalBuy ? TEXT("TradeFrameStyle") : TEXT("ServiceFrameStyle")));
		if (Style) { ScreenBorder->SetBrush(Style->Background); ScreenBorder->SetPadding(Style->GetPadding()); }
	}
	if (UWidget* Header = PDNPCDesigner::FindWidget(this, TEXT("Header"))) Header->SetVisibility(bMinimalBuy ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* NavigationRowWidget = PDNPCDesigner::FindWidget(this, TEXT("NavigationRow"))) NavigationRowWidget->SetVisibility(bDialogShown ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	const int32 PageIndex = bDialogShown ? DialogPageIndex : ActiveTab == EPDServiceTab::Trade ? TradePageIndex :
		ActiveTab == EPDServiceTab::Quest && !ServiceBinding ? QuestPageIndex : PendingPageIndex;
	ServiceSwitcher->SetActiveWidgetIndex(PageIndex);
	if (PageIndex == PendingPageIndex) BuildPendingPage();
	UpdateTabSelection();
	TradePage->Refresh();
	const bool bPricesKnown = ViewModel && ViewModel->bSnapshotKnown && !ViewModel->Snapshot.bPreviewOnly;
	CreditsText->SetText(bPricesKnown ? FText::Format(UPDTradeViewModel::Text(TEXT("Credits.Format")), FText::AsNumber(ViewModel->Snapshot.Credits)) : UPDTradeViewModel::Text(TEXT("Credits.Unknown")));
	if ((bMinimalBuy || PDNPCDesigner::FindWidget(this, TEXT("StationCatalogLayout"))) && bPricesKnown)
		CreditsText->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CompactCredits", "◇ {0}"), FText::AsNumber(ViewModel->Snapshot.Credits)));
	const bool bResearchPage = ServiceBinding && !bDialogShown && ActiveTab == EPDServiceTab::Upgrade;
	CreditsText->SetVisibility(bResearchPage || bArtisanLayout ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	ShopNameText->SetText(ViewModel && ViewModel->bSnapshotKnown && !ViewModel->Snapshot.ShopName.IsEmpty() ? ViewModel->Snapshot.ShopName :
		!ServiceTitle.IsEmpty() ? ServiceTitle : UPDTradeViewModel::Text(TEXT("Title.Shop")));
	if (bResearchPage && !PDNPCDesigner::FindWidget(this, TEXT("StationCatalogLayout")))
		ShopNameText->SetText(UPDServiceViewModel::Text(TEXT("Research.UI.Title")));
	if (auto* Identity = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("WorldShopName"))))
	{
		Identity->SetText(ShopNameText->GetText());
		Identity->SetVisibility(bTradeShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	const bool bBackendConnected = ViewModel && (ViewModel->OnNativeRequest.IsBound() || ViewModel->OnRequest.IsBound());
	// 서비스 요청 결과(거절 사유·들어간 곳·저장 상태)가 있으면 그것을 먼저 보인다. 대화 화면에는 서비스 결과만 보인다.
	const FText ServiceStatus = ServiceViewModel ? ServiceViewModel->StatusText : FText::GetEmpty();
	StatusLabel->SetText(!ServiceStatus.IsEmpty() || bDialogShown ? ServiceStatus : ViewModel && !ViewModel->StatusText.IsEmpty() ? ViewModel->StatusText :
		(ViewModel && ViewModel->bSnapshotKnown && bBackendConnected ? FText::GetEmpty() : UPDTradeViewModel::Text(TEXT("Status.BackendPending"))));
	StatusLabel->SetVisibility(StatusLabel->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (RetryButton)
	{
		RetryButton->SetVisibility(ServiceViewModel && ServiceViewModel->bCanRetry ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (SaveLabel)
	{
		const FText Save = ServiceViewModel ? ServiceViewModel->SaveText : FText::GetEmpty();
		SaveLabel->SetText(Save);
		SaveLabel->SetVisibility(Save.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (SaveRetryButton)
	{
		SaveRetryButton->SetVisibility(ServiceViewModel && ServiceViewModel->bCanRetrySave ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (GreetingText)
	{
		GreetingText->SetText(Greeting);
		GreetingText->SetVisibility(Greeting.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (DialogLockText)
	{
		DialogLockText->SetVisibility(bServiceLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	for (int32 Index = 0; Index < DialogButtons.Num(); ++Index)
	{
		// 마지막 버튼은 닫기다.
		if (UPDButtonBase* Button = DialogButtons[Index])
		{
			Button->SetIsEnabled(!bBusy && (!ServiceTabs.IsValidIndex(Index) || !IsTabLocked(ServiceTabs[Index])));
		}
	}
	if (CloseButton) CloseButton->SetIsEnabled(!bBusy);
	for (int32 Index = 0; Index < TabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Tab = TabButtons[Index]) Tab->SetIsEnabled(!bBusy && !IsTabLocked(static_cast<EPDServiceTab>(Index)));
	}
	OnPresentationChanged();
}

void UPDNPCTradeWidget::UpdateTabSelection()
{
	for (int32 Index = 0; Index < TabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Button = TabButtons[Index])
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(!bDialogShown && Index == static_cast<int32>(ActiveTab), false);
		}
	}
	if (auto* QuestButton = FindTabButton(EPDServiceTab::Quest))
	{
		const auto* NPC = ServiceBinding ? ServiceBinding->GetNPC() : nullptr;
		const auto* Service = ServiceBinding ? ServiceBinding->GetService() : nullptr;
		QuestButton->SetQuestNotification(NPC && Service
			? PDServiceNPCUI::GetQuestMarker(*NPC, *Service, ServiceBinding->GetInventory()) : EPDQuestMarker::None);
	}
}

void UPDNPCTradeWidget::ShowShopTab(const EPDShopTab Tab)
{
	TradePage->ShowShopTab(Tab);
}

bool UPDNPCTradeWidget::HasShopTabs() const
{
	return TradePage->HasShopTabs();
}

void UPDNPCTradeWidget::ShowTradeTab()
{
	ShowServiceTab(EPDServiceTab::Trade);
}

void UPDNPCTradeWidget::ShowQuestTab()
{
	ShowServiceTab(EPDServiceTab::Quest);
}

void UPDNPCTradeWidget::ShowServiceTab(const EPDServiceTab Tab)
{
	if (IsBusy() || !ServiceTabs.Contains(Tab) || IsTabLocked(Tab)) return;
	TradePage->DismissOfferPreview();
	bDialogShown = false;
	ActiveTab = Tab;
	ResearchPage->ClearConfirmation();
	if (Tab == EPDServiceTab::Quest) OnQuestTabRequested();
	Render();
	// 숨겨진 탭 안의 버튼에 초점이 남으면 키 입력이 창에 오지 않는다. 창 자신이 초점을 받는다.
	if (IsActivated()) SetFocus();
}

void UPDNPCTradeWidget::MoveServiceTab(const int32 Step)
{
	const int32 Count = ServiceTabs.Num();
	if (Count == 0 || Step == 0) return;
	// 대화 화면에서는 다음이 첫 탭, 이전이 마지막 탭이다. 출격 준비 중 잠긴 탭은 건너뛴다.
	int32 Index = bDialogShown ? (Step > 0 ? Count - 1 : 0) : ServiceTabs.IndexOfByKey(ActiveTab);
	if (!bDialogShown && (Index == INDEX_NONE || Count < 2)) return;
	const int32 Direction = Step > 0 ? 1 : -1;
	for (int32 Tried = 0; Tried < Count; ++Tried)
	{
		Index = ((Index + Direction) % Count + Count) % Count;
		if (!IsTabLocked(ServiceTabs[Index]))
		{
			ShowServiceTab(ServiceTabs[Index]);
			return;
		}
	}
}

void UPDNPCTradeWidget::ShowDialog()
{
	if (IsBusy()) return;
	ServiceQuestPage->ResetSelection();
	bDialogShown = true;
	Render();
	if (IsActivated()) SetFocus();
}

void UPDNPCTradeWidget::SetGreeting(FText InGreeting)
{
	Greeting = MoveTemp(InGreeting);
	Render();
}

void UPDNPCTradeWidget::SetServiceLocked(const bool bLocked)
{
	if (bServiceLocked == bLocked) return;
	bServiceLocked = bLocked;
	// 잠긴 서비스 탭을 보고 있었으면 대화 화면으로 돌아가 이유를 보인다.
	if (bServiceLocked && !bDialogShown && IsTabLocked(ActiveTab))
	{
		ShowDialog();
		return;
	}
	Render();
}

bool UPDNPCTradeWidget::IsBusy() const
{
	// 거래 요청이나 NPC 서비스 요청을 기다리는 동안은 탭과 버튼을 잠근다.
	return (ViewModel && ViewModel->bBusy) || (ServiceViewModel && ServiceViewModel->bBusy);
}

bool UPDNPCTradeWidget::IsTabLocked(const EPDServiceTab Tab) const
{
	// 출격 준비 중에는 의뢰를 보는 것만 된다. 거래·제작·코어 제작·연구는 서버가 거절하므로 미리 막는다.
	return bServiceLocked && Tab != EPDServiceTab::Quest;
}

FReply UPDNPCTradeWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if(auto* Player=GetOwningLocalPlayer())if(auto* UI=Player->GetSubsystem<UPDUISubsystem>())if(UI->HandleJournalShortcut(Event.GetKey()))return FReply::Handled();
	// 버튼에 초점이 있으면 Tab은 초점 이동으로 먼저 쓰인다. 창의 키는 버튼까지 내려가기 전에 받는다.
	// 메뉴 입력 모드라 게임 입력(E 상호작용·Tab 인벤토리)은 오지 않는다. 키를 누르고 있어도 한 번만 처리한다.
	const auto* Settings = GetDefault<UPDUISettings>();
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Tab && PDNPCDesigner::FindWidget(this, TEXT("StationCatalogLayout")))
	{
		if (!Event.IsRepeat())
			if (auto* Player = GetOwningLocalPlayer())
				if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenInventoryFromStationService(*this);
		return FReply::Handled();
	}
	if (Key == EKeys::Escape && PDNPCDesigner::FindWidget(this, TEXT("StationCatalogLayout")))
	{
		if (!Event.IsRepeat()) CloseScreen();
		return FReply::Handled();
	}
	if (Key == EKeys::Escape && TradePage->HasOfferPreview())
	{
		if (!Event.IsRepeat()) { TradePage->DismissOfferPreview(); if (IsActivated()) SetFocus(); }
		return FReply::Handled();
	}
	if (Key == Settings->NPCCloseKey)
	{
		if (!Event.IsRepeat()) CloseScreen();
		return FReply::Handled();
	}
	const int32 Step = Key == Settings->NPCPreviousTabKey ? -1 : Key == Settings->NPCNextTabKey ? 1 : 0;
	if (Step != 0)
	{
		if (!Event.IsRepeat()) MoveServiceTab(Step);
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UPDNPCTradeWidget::SetServiceTabs(const TArray<EPDServiceTab>& Tabs)
{
	if (Tabs.IsEmpty() || IsBusy()) return;
	ServiceTabs = Tabs;
	ApplyServiceTabs();
	ShowServiceTab(ServiceTabs[0]);
}

void UPDNPCTradeWidget::SetServiceTitle(FText Title)
{
	ServiceTitle = MoveTemp(Title);
	Render();
}

void UPDNPCTradeWidget::SetTabLines(const EPDServiceTab Tab, TArray<FText> Lines)
{
	TabLines.Add(Tab, MoveTemp(Lines));
	Render();
}

UPDButtonBase* UPDNPCTradeWidget::FindTabButton(const EPDServiceTab Tab) const
{
	const int32 Index = static_cast<int32>(Tab);
	return TabButtons.IsValidIndex(Index) ? TabButtons[Index].Get() : nullptr;
}

void UPDNPCTradeWidget::ApplyServiceTabs()
{
	if (!TabRow || !DialogButtonRow) return;
	// Save slots from the visible authored instance before removing role-specific tabs.
	for (UHorizontalBox* Row : {TabRow.Get(), DialogButtonRow.Get()})
		for (UWidget* Child : Row->GetAllChildren())
			if (const auto* AuthoredSlot = Cast<UHorizontalBoxSlot>(Child->Slot))
				AuthoredTabSlots.Add(Child->GetFName(), {AuthoredSlot->GetSize(), AuthoredSlot->GetPadding(), AuthoredSlot->GetHorizontalAlignment(), AuthoredSlot->GetVerticalAlignment()});
	const auto Attach = [this](UHorizontalBox* Parent, UWidget* Child)
	{
		if (!Child) return;
		auto* Slot = Parent->AddChildToHorizontalBox(Child);
		if (const auto* Source = AuthoredTabSlots.Find(Child->GetFName()))
		{
			Slot->SetSize(Source->Size); Slot->SetPadding(Source->Padding);
			Slot->SetHorizontalAlignment(Source->Horizontal); Slot->SetVerticalAlignment(Source->Vertical);
		}
	};
	TabRow->ClearChildren(); DialogButtonRow->ClearChildren(); DialogButtons.Reset();
	Attach(TabRow, PreviousTabHint);
	for (EPDServiceTab Tab : ServiceTabs)
	{
		Attach(TabRow, FindTabButton(Tab));
		const int32 Index = static_cast<int32>(Tab);
		if (DesignerDialogButtons.IsValidIndex(Index))
		{
			auto* Button = DesignerDialogButtons[Index].Get();
			Attach(DialogButtonRow, Button); DialogButtons.Add(Button);
		}
	}
	Attach(TabRow, NextTabHint);
	if (DesignerDialogButtons.Num() > 5) { Attach(DialogButtonRow, DesignerDialogButtons.Last()); DialogButtons.Add(DesignerDialogButtons.Last()); }
	TabRow->SetVisibility(ServiceTabs.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UPDNPCTradeWidget::BuildPendingPage()
{
	if (!PendingPage) return;
	if (ServiceBinding && ActiveTab == EPDServiceTab::Quest) { ServiceQuestPage->Refresh(); return; }
	if (ServiceBinding && ActiveTab == EPDServiceTab::Upgrade) { ResearchPage->Refresh(); return; }
	if (ServiceBinding && (ActiveTab == EPDServiceTab::Craft || ActiveTab == EPDServiceTab::CoreCraft)) { CraftPage->Refresh(); return; }
	PendingPage->ClearChildren();
	AddText(PendingPage, UPDTradeViewModel::Text(TabKey(ActiveTab)), false, true);
	if (const TArray<FText>* Lines = TabLines.Find(ActiveTab)) for (const FText& Line : *Lines) AddText(PendingPage, Line);
	AddText(PendingPage, UPDTradeViewModel::Text(TEXT("Service.Pending")), true);
}

void UPDNPCTradeWidget::UpdateArtisanLayout()
{
	// The authored guides share the station's NPC and detail proportions while
	// keeping each service's inner composition editable in its WBP.
	const bool bResearchComposition = !bDialogShown && ActiveTab == EPDServiceTab::Upgrade;
	const bool bTradeComposition = !bDialogShown && ActiveTab == EPDServiceTab::Trade
		&& PDNPCDesigner::FindWidget(this, TEXT("TradeGuide_ScreenSize"));
	const bool bCraftComposition = !bDialogShown && (ActiveTab == EPDServiceTab::Craft || ActiveTab == EPDServiceTab::CoreCraft)
		&& PDNPCDesigner::FindWidget(this, TEXT("CraftGuide_ScreenSize"));
	if (UWidget* CraftBackdrop = PDNPCDesigner::FindWidget(this, TEXT("CraftBackdropLayer")))
	{
		CraftBackdrop->SetVisibility(bCraftComposition ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		for (const TCHAR* Name : {TEXT("StationRightBackdrop"), TEXT("StationScreenEdge")})
			if (UWidget* Backdrop = PDNPCDesigner::FindWidget(this, Name))
				Backdrop->SetVisibility(bCraftComposition ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	const TCHAR* GuidePrefix = bCraftComposition ? TEXT("CraftGuide_") : bResearchComposition ? TEXT("ResearchGuide_")
		: bTradeComposition ? TEXT("TradeGuide_") : TEXT("DefaultGuide_");
	for (const TCHAR* Name : {TEXT("ScreenSize"), TEXT("StationRightBackdrop"), TEXT("StationScreenEdge"), TEXT("NavigationRow"), TEXT("Header")})
	{
		UWidget* Target = PDNPCDesigner::FindWidget(this, Name);
		UWidget* Guide = PDNPCDesigner::FindWidget(this, *(FString(GuidePrefix) + Name));
		auto* TargetSlot = Target ? Cast<UCanvasPanelSlot>(Target->Slot) : nullptr;
		const auto* GuideSlot = Guide ? Cast<UCanvasPanelSlot>(Guide->Slot) : nullptr;
		if (TargetSlot && GuideSlot) TargetSlot->SetLayout(GuideSlot->GetLayout());
	}
	const USizeBox* BuySize = Cast<USizeBox>(PDNPCDesigner::FindWidget(this, TEXT("TradeBuySize")));
	const USizeBox* Dimensions = TradePage->IsMinimalBuyShown() && BuySize ? BuySize : bDialogShown ? DialogSize.Get() : ActiveTab == EPDServiceTab::Trade ? TradeSize.Get() : ServiceSize.Get();
	if (ScreenSize && Dimensions && !PDNPCDesigner::FindWidget(this, TEXT("StationResponsiveLayout")))
	{
		ScreenSize->SetWidthOverride(Dimensions->GetWidthOverride());
		ScreenSize->SetHeightOverride(Dimensions->GetHeightOverride());
	}
	if (TabRow) TabRow->SetVisibility(!bDialogShown && ServiceTabs.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (CloseHint) CloseHint->SetText(bArtisanLayout && !bDialogShown ? NSLOCTEXT("PADO.NPC", "ArtisanBackHint", "Tab 닫기 · Esc 대화로") : UPDTradeViewModel::Text(TEXT("Hint.Close")));
	if (CloseHint && TradePage->IsMinimalBuyShown()) CloseHint->SetText(!TradePage->HasOfferPreview()
		? NSLOCTEXT("PADO.NPC", "MinimalTradeClose", "Esc 대화 종료")
		: NSLOCTEXT("PADO.NPC", "MinimalPreviewClose", "Esc 아이템 닫기"));
	if (CloseHint && PDNPCDesigner::FindWidget(this, TEXT("StationCatalogLayout")))
		CloseHint->SetText(NSLOCTEXT("PADO.NPC", "StationNavigationHint", "ESC 뒤로     TAB 인벤토리"));
}

void UPDNPCTradeWidget::BindNPCService(const APDServiceNPC& NPC)
{
	const TPair<const TCHAR*, FName> Shortcuts[] = {
		{TEXT("StationSupplierShortcut"), TEXT("NPC_Supplier")},
		{TEXT("StationBlacksmithShortcut"), TEXT("NPC_Blacksmith")},
		{TEXT("StationResearchShortcut"), TEXT("NPC_CoreSpecialist")}};
	for (const auto& Shortcut : Shortcuts)
		if (auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, Shortcut.Key)))
		{
			const bool bCurrentNPC = NPC.GetDataHandle().RowName == Shortcut.Value;
			if (auto* Portrait = Cast<UPDNPCShortcutButton>(Button)) Portrait->SetNPCSelected(bCurrentNPC);
			else Button->SetIsSelected(bCurrentNPC, false);
		}
	TradePage->ResetPreview();
	bArtisanLayout = NPC.GetServiceRole() == EPDServiceNPCRole::Blacksmith;
	CraftPage->ResetSelection();
	UpdateArtisanLayout();
	ServiceQuestPage->ResetSelection();
	ResearchPage->ResetSelection();
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = NewObject<UPDServiceTradeBinding>(this);
	if (!ServiceBinding->Initialize(const_cast<APDServiceNPC*>(&NPC), GetOwningPlayer(), ViewModel)) ServiceBinding = nullptr;
	PendingConversationNPC = ServiceBinding ? &NPC : nullptr;
	if (ServiceBinding && IsActivated())
	{
		ConversationCamera.Start(*this, NPC);
		PendingConversationNPC.Reset();
	}
	if (auto* Layout = PDNPCDesigner::GetLayout(this)) PDUIAuthored::PlayMotion(*Layout, TEXT("ScreenEnter"));
}

bool UPDNPCTradeWidget::RefreshServiceTrade()
{
	return ServiceBinding && ServiceBinding->Refresh();
}

bool UPDNPCTradeWidget::CanAcceptInventoryDrag(const UPDTradeDragDropOperation& Drag) const
{
	return TradePage->CanAcceptInventoryDrag(Drag);
}

void UPDNPCTradeWidget::CloseScreen()
{
	if (IsBusy()) return;
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->RemoveWidget(this);
			return;
		}
	}
	DeactivateWidget();
}

bool UPDNPCTradeWidget::NativeOnHandleBackAction()
{
	if (IsBusy()) return true;
	if (PDNPCDesigner::FindWidget(this, TEXT("StationCatalogLayout"))) { CloseScreen(); return true; }
	if (TradePage->DismissOfferPreview()) { if (IsActivated()) SetFocus(); return true; }
	if (bArtisanLayout && !bDialogShown) ShowDialog();
	else CloseScreen();
	return true;
}

UWidget* UPDNPCTradeWidget::NativeGetDesiredFocusTarget() const
{
	if (TradePage->IsMinimalBuyShown()) return const_cast<UPDNPCTradeWidget*>(this);
	if (ServiceBinding && !bDialogShown && ActiveTab == EPDServiceTab::Upgrade && ResearchPage->GetFocusTarget()) return ResearchPage->GetFocusTarget();
	if (UWidget* Focus = TradePage->GetFocusTarget()) return Focus;
	return CloseButton.Get();
}
void UPDNPCTradeWidget::NativeOnDragEnter(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	Super::NativeOnDragEnter(Geometry, Event, Operation);
	TradePage->OnDragEnter(Operation);
}

bool UPDNPCTradeWidget::NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	const TOptional<bool> Result = TradePage->OnDrop(Event, Operation);
	return Result.IsSet() ? Result.GetValue() : Super::NativeOnDrop(Geometry, Event, Operation);
}

FReply UPDNPCTradeWidget::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton()==EKeys::LeftMouseButton)
		if(auto* Player=GetOwningLocalPlayer())if(auto* UI=Player->GetSubsystem<UPDUISubsystem>())UI->DismissQuestNotice();
	TradePage->OnPreviewMouseButtonDown(Event);
	return Super::NativeOnPreviewMouseButtonDown(Geometry, Event);
}

EPDShopTab UPDNPCTradeWidget::GetActiveShopTab() const
{
	return TradePage->GetActiveShopTab();
}

int32 UPDNPCTradeWidget::GetSaleSlotCount() const
{
	return TradePage->GetSaleSlotCount();
}
