#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/PDServiceNPC.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"

#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"

namespace PDNPCTrade
{
	/** 판매 칸이 처음 보이는 줄 수다. 다 차면 한 줄씩 늘고, 넘치는 줄은 스크롤한다. */
	constexpr int32 SaleVisibleRows = 3;

	/** 판매 칸에 그린 내용(칸·묶음·수량)이 같은지다. 같으면 타일을 다시 만들지 않는다. */
	bool SameEntries(const TArray<FPDItemContainerEntry>& A, const TArray<FPDItemContainerEntry>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (A[Index].SlotIndex != B[Index].SlotIndex || A[Index].Item.InstanceId != B[Index].Item.InstanceId ||
				A[Index].Item.ItemId != B[Index].Item.ItemId || A[Index].Item.Quantity != B[Index].Item.Quantity)
			{
				return false;
			}
		}
		return true;
	}
}

namespace
{
	FText TradeText(const TCHAR* Key) { return UPDTradeViewModel::Text(Key); }
	void FillTradeSlot(UHorizontalBoxSlot* Slot, float Weight, FMargin Padding = FMargin())
	{
		FSlateChildSize Size(ESlateSizeRule::Fill);
		Size.Value = Weight;
		Slot->SetSize(Size);
		Slot->SetPadding(Padding);
	}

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

	/** 잠긴 제작법을 흐리게 보이는 불투명도다. */
	constexpr float LockedRecipeOpacity = .45f;

	/** 이 결과물을 해금하는 의뢰 이름들로 만든 조건 문구다. 해금하는 의뢰가 없으면 "아직 잠겨 있습니다". */
	FText MakeUnlockCondition(const FPDServiceItemData& Row, const UDataTable* Quests)
	{
		TArray<FText> Names;
		if (Quests)
		{
			for (const FName Id : Quests->GetRowNames())
			{
				const FPDServiceQuestData* Quest = Quests->FindRow<FPDServiceQuestData>(Id, TEXT("Craft unlock"), false);
				if (Quest && Quest->UnlockItems.Contains(Row.ItemId.GetTagName()))
				{
					Names.Add(UPDServiceViewModel::Text(*Quest->TitleKey.ToString()));
				}
			}
		}
		return Names.IsEmpty() ? UPDServiceViewModel::Text(TEXT("Reject.Locked"))
			: FText::Format(UPDServiceViewModel::Text(TEXT("Craft.UnlockBy")), FText::Join(UPDServiceViewModel::Text(TEXT("Quest.Or")), Names));
	}

	/** 구매 목록 탭 순서다(UI 문서 §5). */
	const EPDShopTab ShopTabs[] = {EPDShopTab::Weapon, EPDShopTab::Ammo, EPDShopTab::Gear, EPDShopTab::Consumable};

	const TCHAR* ShopTabKey(const EPDShopTab Tab)
	{
		switch (Tab)
		{
		case EPDShopTab::Ammo: return TEXT("Shop.Tab.Ammo");
		case EPDShopTab::Gear: return TEXT("Shop.Tab.Gear");
		case EPDShopTab::Consumable: return TEXT("Shop.Tab.Consumable");
		default: return TEXT("Shop.Tab.Weapon");
		}
	}
}

UPDNPCTradeWidget::UPDNPCTradeWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bIsBackHandler = true;
	InputMode = EPDUIInputMode::Menu;
	ViewModelClass = UPDTradeViewModel::StaticClass();
	// 빈 곳을 눌러도 초점이 창에 남아야 Q·E 탭 이동이 여기로 온다.
	SetIsFocusable(true);
}

UCommonTextBlock* UPDNPCTradeWidget::AddText(UVerticalBox* Parent, FText Label, bool bMuted, bool bTitle)
{
	UCommonTextBlock* Text = MakeText(MoveTemp(Label), bMuted, bTitle);
	Parent->AddChildToVerticalBox(Text)->SetPadding(FMargin(0, 0, 0, 6));
	return Text;
}

UCommonTextBlock* UPDNPCTradeWidget::MakeText(FText Label, bool bMuted, bool bTitle)
{
	const FName BaseName = bMuted ? FName(TEXT("Text_Sub")) : NAME_None;
	auto* Text = WidgetTree->ConstructWidget<UCommonTextBlock>(UCommonTextBlock::StaticClass(),
		MakeUniqueObjectName(WidgetTree, UCommonTextBlock::StaticClass(), BaseName));
	Text->SetText(Label);
	Text->SetAutoWrapText(true);
	const auto* Theme = UPDUITheme::Resolve(this);
	auto Font = Text->GetFont();
	const auto& Family = bTitle && Theme->TitleFont.FontObject ? Theme->TitleFont : Theme->BodyFont;
	if (Family.FontObject)
	{
		Font.FontObject = Family.FontObject;
		Font.TypefaceFontName = Family.TypefaceFontName;
	}
	Font.Size = bTitle ? Theme->TitleFontSize : Theme->BodyFontSize;
	Text->SetFont(Font);
	Text->SetColorAndOpacity(bMuted ? Theme->Muted : Theme->Foreground);
	return Text;
}

UPDButtonBase* UPDNPCTradeWidget::AddButton(UHorizontalBox* Parent, const TCHAR* Key, TFunction<void()> Action)
{
	if (!ButtonClass)
	{
		ButtonClass = LoadClass<UPDButtonBase>(nullptr, TEXT("/Game/PADO/UI/Common/WBP_PDButton.WBP_PDButton_C"));
	}
	if (!ButtonClass) return nullptr;
	auto* Button = CreateWidget<UPDButtonBase>(this, ButtonClass);
	Button->SetButtonText(TradeText(Key));
	Button->OnClicked().AddWeakLambda(this, [Action = MoveTemp(Action)] { Action(); });
	Parent->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0, 0, 8, 0));
	return Button;
}

TSharedRef<SWidget> UPDNPCTradeWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		const auto* Theme = UPDUITheme::Resolve(this);
		auto* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;
		auto* Dim = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_Dim"));
		Dim->SetColorAndOpacity(Theme->Dim);
		auto* DimSlot = Root->AddChildToOverlay(Dim);
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);
		auto* Scale = WidgetTree->ConstructWidget<UScaleBox>();
		Scale->SetStretch(EStretch::ScaleToFit);
		auto* ScaleSlot = Root->AddChildToOverlay(Scale);
		ScaleSlot->SetHorizontalAlignment(HAlign_Fill);
		ScaleSlot->SetVerticalAlignment(VAlign_Fill);
		auto* Size = WidgetTree->ConstructWidget<USizeBox>();
		Size->SetWidthOverride(WindowDimensions.X);
		Size->SetHeightOverride(WindowDimensions.Y);
		Scale->AddChild(Size);
		auto* Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Window"));
		// Brush tint owns the theme color. BrushColor is a multiplier, not a second tint.
		FSlateBrush Background = Theme->PanelImage;
		if (!Background.GetResourceObject())
		{
			Background.DrawAs = ESlateBrushDrawType::Box;
			Background.TintColor = Theme->Panel;
		}
		Border->SetBrush(Background);
		Border->SetBrushColor(FLinearColor::White);
		Border->SetPadding(Theme->PanelPadding);
		Size->AddChild(Border);
		auto* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Border->AddChild(Body);
		auto* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
		Body->AddChildToVerticalBox(Header)->SetPadding(FMargin(0, 0, 0, 16));
		auto* Identity = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(Header->AddChildToHorizontalBox(Identity), .8f);
		ShopNameText = AddText(Identity, TradeText(TEXT("Title.Shop")), false, true);
		TabRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ServiceTabs"));
		Header->AddChildToHorizontalBox(TabRow);
		const auto* Settings = GetDefault<UPDUISettings>();
		PreviousTabHint = WidgetTree->ConstructWidget<UPDInputKeyWidget>();
		PreviousTabHint->IconHeight = 28.f;
		PreviousTabHint->SetKey(Settings->NPCPreviousTabKey);
		NextTabHint = WidgetTree->ConstructWidget<UPDInputKeyWidget>();
		NextTabHint->IconHeight = 28.f;
		NextTabHint->SetKey(Settings->NPCNextTabKey);
		TabButtons.Reset();
		for (const EPDServiceTab Tab : AllServiceTabs)
		{
			TabButtons.Add(AddButton(TabRow, TabKey(Tab), [this, Tab] { ShowServiceTab(Tab); }));
		}
		auto* Wallet = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(Header->AddChildToHorizontalBox(Wallet), .8f, FMargin(24, 0));
		CreditsText = AddText(Wallet, TradeText(TEXT("Credits.Unknown")));
		CloseButton = AddButton(Header, TEXT("Button.Close"), [this] { CloseScreen(); });
		ServiceSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>();
		UVerticalBoxSlot* SwitcherSlot = Body->AddChildToVerticalBox(ServiceSwitcher);
		SwitcherSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		// 스크롤에 반쯤 걸린 마지막 줄이 아래 안내 문구에 붙어 보이지 않게 띄운다.
		SwitcherSlot->SetPadding(FMargin(0, 0, 0, 12));
		auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TradeColumns"));
		ServiceSwitcher->AddChild(Columns);
		InventoryHost = WidgetTree->ConstructWidget<USizeBox>();
		FillTradeSlot(Columns->AddChildToHorizontalBox(InventoryHost), 1.f, FMargin(12, 0));
		InventoryFallback = WidgetTree->ConstructWidget<UVerticalBox>();
		InventoryHost->AddChild(InventoryFallback);
		auto* Detail = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TradeDetail"));
		FillTradeSlot(Columns->AddChildToHorizontalBox(Detail), 1.f, FMargin(12, 0));
		DetailColumn = Detail;
		auto* ModeTabs = WidgetTree->ConstructWidget<UHorizontalBox>();
		Detail->AddChildToVerticalBox(ModeTabs)->SetPadding(FMargin(0, 0, 0, 12));
		BuyTab = AddButton(ModeTabs, TEXT("Tab.Buy"), [this] { if (ViewModel) ViewModel->SetMode(EPDTradeMode::Buy); });
		SellTab = AddButton(ModeTabs, TEXT("Tab.Sell"), [this] { if (ViewModel) ViewModel->SetMode(EPDTradeMode::Sell); });
		auto* DetailTop = WidgetTree->ConstructWidget<UVerticalBox>();
		Detail->AddChildToVerticalBox(DetailTop)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TradeSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>();
		DetailTop->AddChildToVerticalBox(TradeSwitcher);
		auto* IconSize = WidgetTree->ConstructWidget<USizeBox>();
		IconSize->SetHeightOverride(150);
		TradeSwitcher->AddChild(IconSize);
		SelectedImage = WidgetTree->ConstructWidget<UImage>();
		auto* IconScale = WidgetTree->ConstructWidget<UScaleBox>();
		IconScale->SetStretch(EStretch::ScaleToFit);
		IconSize->AddChild(IconScale);
		IconScale->AddChild(SelectedImage);
		SelectedImage->SetDesiredSizeOverride(FVector2D(140));
		// 판매 칸은 가방과 같은 인벤토리 격자·타일이다(Project Settings > Game > PADO Inventory UI).
		if (const TSubclassOf<UPDInventorySlotGridWidget> GridClass = GetDefault<UPDInventoryUISettings>()->SlotGridWidgetClass.LoadSynchronous())
		{
			SaleGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
			SaleGrid->SetExternalItemHandlers(
				FPDItemTileDrag::CreateUObject(this, &ThisClass::MakeSaleDrag),
				FPDItemTileAction::CreateUObject(this, &ThisClass::HandleSaleDoubleClick),
				FPDItemTileAction::CreateUObject(this, &ThisClass::HandleSaleClick));
			// 처음 보이는 줄 수만큼의 높이에 두고, 칸이 늘면 스크롤한다.
			SaleHost = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SaleSlotsHost"));
			UScrollBox* SaleScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("SaleSlotsScroll"));
			SaleScroll->SetAlwaysShowScrollbar(true);
			SaleHost->AddChild(SaleScroll);
			SaleScroll->AddChild(SaleGrid);
			TradeSwitcher->AddChild(SaleHost);
		}
		else
		{
			// 판매 화면 자리(전환기 1번)는 비워 둔다.
			TradeSwitcher->AddChild(WidgetTree->ConstructWidget<USizeBox>());
		}
		SelectedName = AddText(DetailTop, TradeText(TEXT("Item.Select")), false, true);
		// Only unusually long item descriptions scroll; slots and removal stay in view.
		auto* DescriptionSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ItemDescriptionHost"));
		DescriptionSize->SetHeightOverride(128);
		DetailTop->AddChildToVerticalBox(DescriptionSize)->SetPadding(FMargin(0, 0, 0, 6));
		auto* DescriptionScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ItemDescriptionScroll"));
		DescriptionSize->AddChild(DescriptionScroll);
		auto* DescriptionBox = WidgetTree->ConstructWidget<UVerticalBox>();
		DescriptionScroll->AddChild(DescriptionBox);
		SelectedDescription = AddText(DescriptionBox, TradeText(TEXT("Status.BackendPending")), true);
		// 판매에서 빼기는 판매 타일을 가방·창고로 끌어 놓거나 더블클릭해서 한다(버튼 없음).
		QuantityLabel = AddText(Detail, TradeText(TEXT("Quantity.Buy")), true);
		auto* QuantityRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TradeQuantityRow"));
		Detail->AddChildToVerticalBox(QuantityRow)->SetPadding(FMargin(0, 0, 0, 8));
		MinusButton = AddButton(QuantityRow, TEXT("Quantity.Minus"), [this] { ChangeQuantity(-1); });
		auto* QuantityBox = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(QuantityRow->AddChildToHorizontalBox(QuantityBox), 1, FMargin(12, 0));
		QuantityText = AddText(QuantityBox, FText::AsNumber(1));
		PlusButton = AddButton(QuantityRow, TEXT("Quantity.Plus"), [this] { ChangeQuantity(1); });
		TotalText = AddText(Detail, TradeText(TEXT("Price.Unknown")));
		auto* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TradeActions"));
		Detail->AddChildToVerticalBox(Actions)->SetPadding(FMargin(0, 0, 0, 8));
		ConfirmButton = AddButton(Actions, TEXT("Button.BuyConfirm"), [this] { if (ViewModel) ViewModel->ConfirmTrade(); });
		ResetButton = AddButton(Actions, TEXT("Button.Reset"), [this] { if (ViewModel) ViewModel->ResetDraft(); });
		auto* Shop = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(Columns->AddChildToHorizontalBox(Shop), 1.f, FMargin(12, 0));
		AddText(Shop, TradeText(TEXT("Shop.Items")));
		// 구매 목록 탭: 무기·탄약·장비·소모품. 분류된 품목이 없는 상점에서는 숨긴다.
		ShopTabRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ShopTabs"));
		Shop->AddChildToVerticalBox(ShopTabRow)->SetPadding(FMargin(0, 0, 0, 8));
		ShopTabButtons.Reset();
		for (const EPDShopTab Tab : ShopTabs)
		{
			UPDButtonBase* Button = AddButton(ShopTabRow, ShopTabKey(Tab), [this, Tab] { ShowShopTab(Tab); });
			if (auto* ButtonSlot = Button ? Cast<UHorizontalBoxSlot>(Button->Slot) : nullptr)
			{
				// 네 탭이 상점 칸 너비를 나눠 쓴다.
				ButtonSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				ButtonSlot->SetPadding(FMargin(0, 0, 4, 0));
			}
			ShopTabButtons.Add(Button);
		}
		ShopEmptyText = AddText(Shop, TradeText(TEXT("Shop.TabEmpty")), true);
		auto* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
		Shop->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		OfferGrid = WidgetTree->ConstructWidget<UUniformGridPanel>();
		OfferGrid->SetSlotPadding(FMargin(4));
		Scroll->AddChild(OfferGrid);
		QuestHost = WidgetTree->ConstructWidget<USizeBox>();
		ServiceSwitcher->AddChild(QuestHost);
		QuestFallback = WidgetTree->ConstructWidget<UVerticalBox>();
		QuestHost->AddChild(QuestFallback);
		AddText(QuestFallback, TradeText(TEXT("Tab.Quest")), false, true);
		AddText(QuestFallback, TradeText(TEXT("Quest.Pending")), true);
		PendingPage = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PendingPage"));
		UScrollBox* RecipeScroll = WidgetTree->ConstructWidget<UScrollBox>();
		RecipeScroll->AddChild(PendingPage);
		ServiceSwitcher->AddChild(RecipeScroll);
		// 대화 화면: 인사, 준비 중 안내, 서비스·의뢰·닫기 버튼(ApplyServiceTabs가 채움).
		DialogPage = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DialogPage"));
		ServiceSwitcher->AddChild(DialogPage);
		GreetingText = AddText(DialogPage, FText::GetEmpty());
		DialogLockText = AddText(DialogPage, UPDServiceViewModel::Text(TEXT("Reject.ReadyLocked")), true);
		DialogButtonRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DialogButtons"));
		DialogPage->AddChildToVerticalBox(DialogButtonRow)->SetPadding(FMargin(0, 12, 0, 0));
		// 상태 줄: 요청 결과·거절 사유·저장 상태. 응답이 없으면 오른쪽에 다시 시도 버튼이 보인다.
		auto* StatusRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ServiceStatusRow"));
		Body->AddChildToVerticalBox(StatusRow)->SetPadding(FMargin(0, 0, 0, 6));
		StatusLabel = MakeText(FText::GetEmpty(), true, false);
		UHorizontalBoxSlot* StatusSlot = StatusRow->AddChildToHorizontalBox(StatusLabel);
		StatusSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		StatusSlot->SetVerticalAlignment(VAlign_Center);
		RetryButton = AddButton(StatusRow, TEXT("Button.Close"), [this] { if (ServiceViewModel) ServiceViewModel->Retry(); });
		if (RetryButton) RetryButton->SetButtonText(UPDServiceViewModel::Text(TEXT("Button.Retry")));
		// 저장 줄: 가장 최근 거래의 파일 저장 상태. 저장에 실패하면 오른쪽에 저장 다시 시도(거래는 다시 보내지 않는다).
		auto* SaveRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ServiceSaveRow"));
		Body->AddChildToVerticalBox(SaveRow)->SetPadding(FMargin(0, 0, 0, 6));
		SaveLabel = MakeText(FText::GetEmpty(), true, false);
		UHorizontalBoxSlot* SaveSlot = SaveRow->AddChildToHorizontalBox(SaveLabel);
		SaveSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		SaveSlot->SetVerticalAlignment(VAlign_Center);
		SaveRetryButton = AddButton(SaveRow, TEXT("Button.Close"), [this] { if (ServiceViewModel) ServiceViewModel->RetrySave(); });
		if (SaveRetryButton) SaveRetryButton->SetButtonText(UPDServiceViewModel::Text(TEXT("Button.SaveRetry")));
		AddText(Body, TradeText(TEXT("Hint.Close")), true);
		ApplyServiceTabs();
	}
	return Super::RebuildWidget();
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
	RenderedSnapshotRevision = -1;
	if (InventoryWidget) InventoryHost->SetContent(InventoryWidget);
	if (QuestWidget) QuestHost->SetContent(QuestWidget);
	Render();
}

void UPDNPCTradeWidget::NativeDestruct()
{
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = nullptr;
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (ServiceViewModel) ServiceViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UPDNPCTradeWidget::NativeOnDeactivated()
{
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
	if (Widget && (Widget == this || Widget->GetOwningLocalPlayer() != GetOwningLocalPlayer())) return;
	InventoryWidget = Widget;
	if (InventoryHost) InventoryHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : InventoryFallback.Get());
}

void UPDNPCTradeWidget::SetQuestWidget(UUserWidget* Widget)
{
	if (Widget && (Widget == this || Widget->GetOwningLocalPlayer() != GetOwningLocalPlayer())) return;
	QuestWidget = Widget;
	if (QuestHost) QuestHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : QuestFallback.Get());
}

bool UPDNPCTradeWidget::RegisterSale(FName StackId, int32 Quantity)
{
	if (!ViewModel || IsBusy()) return false;
	SelectedSaleId = StackId;
	return ViewModel->AddSellItem(StackId, Quantity);
}

bool UPDNPCTradeWidget::SellFromInventory(FName StackId, int32 Quantity, int32 TargetSlot)
{
	if (!ViewModel || IsBusy() || !ServiceTabs.Contains(EPDServiceTab::Trade)) return false;
	if (ActiveTab != EPDServiceTab::Trade) ShowServiceTab(EPDServiceTab::Trade);
	if (ViewModel->Mode != EPDTradeMode::Sell) ViewModel->SetMode(EPDTradeMode::Sell);
	// 놓은 판매 칸이 비어 있으면 그 칸에 둔다. 다른 묶음이 있으면 앞의 빈 칸이다.
	const FName* Occupant = TargetSlot != INDEX_NONE ? SaleSlots.FindKey(TargetSlot) : nullptr;
	if (TargetSlot >= 0 && TargetSlot < UPDTradeViewModel::SellSlotCount && (!Occupant || *Occupant == StackId))
	{
		SaleSlots.Add(StackId, TargetSlot);
	}
	// 이미 판매 칸에 있으면 남은 수량만 더한다. 다 올렸으면 그 칸을 고르기만 한다.
	const auto* Stack = ViewModel->FindStack(StackId);
	const auto* Line = ViewModel->SellLines.FindByPredicate([StackId](const auto& Entry) { return Entry.EntryId == StackId; });
	const int32 Remaining = Stack ? Stack->AvailableQuantity - (Line ? Line->Quantity : 0) : Quantity;
	const int32 ToAdd = FMath::Min(Quantity, Remaining);
	if (Line && ToAdd <= 0)
	{
		SelectedSaleId = StackId;
		Render();
		return true;
	}
	return RegisterSale(StackId, FMath::Max(ToAdd, 1));
}

void UPDNPCTradeWidget::NativeOnDragEnter(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	Super::NativeOnDragEnter(Geometry, Event, Operation);
	// 가방에서 끌기 시작하면 판매 칸이 보이게 판매로 바꾼다.
	if (Cast<UPDTradeDragDropOperation>(Operation) && ActiveTab == EPDServiceTab::Trade && ViewModel && !IsBusy() &&
		ViewModel->Mode != EPDTradeMode::Sell)
	{
		ViewModel->SetMode(EPDTradeMode::Sell);
	}
}

void UPDNPCTradeWidget::BuildInventoryFallback()
{
	if (!InventoryFallback || InventoryWidget) return;
	InventoryFallback->ClearChildren();
	AddText(InventoryFallback, TradeText(TEXT("Inventory.Title")));
	AddText(InventoryFallback, TradeText(TEXT("Inventory.Pending")), true);
	if (!ViewModel || !ViewModel->bSnapshotKnown) return;
	// Basic adapter-backed list until the dedicated inventory widget is supplied.
	AddText(InventoryFallback, TradeText(TEXT("Inventory.SellHint")), true);
	auto* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	InventoryFallback->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	auto* Grid = WidgetTree->ConstructWidget<UUniformGridPanel>();
	Grid->SetSlotPadding(FMargin(4));
	Scroll->AddChild(Grid);
	int32 Index = 0;
	for (const auto& Stack : ViewModel->Snapshot.SellableStacks)
	{
		auto* Tile = CreateWidget<UPDTradeItemButton>(this);
		Tile->SetEntry(Stack, Stack.AvailableQuantity, true);
		Tile->SetIsEnabled(!IsBusy() && ViewModel->Mode == EPDTradeMode::Sell && Stack.bCanTrade && Stack.AvailableQuantity > 0);
		Tile->OnClicked().AddWeakLambda(this, [this, Id = Stack.EntryId] { RegisterSale(Id); });
		Grid->AddChildToUniformGrid(Tile, Index / 2, Index % 2);
		++Index;
	}
}

void UPDNPCTradeWidget::BuildItemLists()
{
	if (!OfferGrid) return;
	if (!ViewModel || !ViewModel->bSnapshotKnown)
	{
		OfferGrid->ClearChildren();
		RenderedOfferIndices.Reset();
		RenderedSnapshotRevision = -1;
		BuildInventoryFallback();
	}
	else if (RenderedSnapshotRevision != ViewModel->Snapshot.Revision || RenderedShopId != ViewModel->Snapshot.ShopId || RenderedMode != ViewModel->Mode
		|| RenderedShopTab != ActiveShopTab)
	{
		const TArray<FPDTradeItem>& Offers = ViewModel->Snapshot.Offers;
		const bool bTabs = HasShopTabs();
		const auto HasTab = [&Offers](EPDShopTab Tab) { return Offers.ContainsByPredicate([Tab](const FPDTradeItem& Offer) { return Offer.ShopTab == Tab; }); };
		if (bTabs && RenderedShopId != ViewModel->Snapshot.ShopId && !HasTab(ActiveShopTab))
		{
			// 상점을 처음 열 때 고른 탭이 비어 있으면 품목이 있는 첫 탭을 연다. 직접 고른 빈 탭은 그대로 둔다.
			for (const EPDShopTab Tab : ShopTabs) if (HasTab(Tab)) { ActiveShopTab = Tab; break; }
		}
		OfferGrid->ClearChildren();
		RenderedOfferIndices.Reset();
		for (int32 OfferIndex = 0; OfferIndex < Offers.Num(); ++OfferIndex)
		{
			const FPDTradeItem& Offer = Offers[OfferIndex];
			if (bTabs && Offer.ShopTab != ActiveShopTab) continue;
			auto* Tile = CreateWidget<UPDTradeItemButton>(this);
			Tile->SetEntry(Offer, Offer.AvailableQuantity);
			Tile->OnClicked().AddWeakLambda(this, [this, Id = Offer.EntryId] { if (ViewModel) ViewModel->SelectOffer(Id); });
			const int32 Index = RenderedOfferIndices.Add(OfferIndex);
			OfferGrid->AddChildToUniformGrid(Tile, Index / 3, Index % 3);
		}
		RenderedSnapshotRevision = ViewModel->Snapshot.Revision;
		RenderedShopId = ViewModel->Snapshot.ShopId;
		RenderedMode = ViewModel->Mode;
		RenderedShopTab = ActiveShopTab;
		BuildInventoryFallback();
	}
	const bool bShopTabs = HasShopTabs();
	if (bShopTabs && !bReconcilingShopSelection && ViewModel && !IsBusy())
	{
		// 고른 품목이 지금 탭에 없으면 탭의 첫 품목을 고르고, 빈 탭이면 비운다. 보이지 않는 품목을 사지 않게 한다.
		const FPDTradeItem* Selected = ViewModel->FindOffer(ViewModel->SelectedOfferId);
		if (!Selected || Selected->ShopTab != ActiveShopTab)
		{
			TGuardValue<bool> Guard(bReconcilingShopSelection, true);
			if (RenderedOfferIndices.IsEmpty()) ViewModel->ClearSelectedOffer();
			else ViewModel->SelectOffer(ViewModel->Snapshot.Offers[RenderedOfferIndices[0]].EntryId);
		}
	}
	if (ShopTabRow) ShopTabRow->SetVisibility(bShopTabs ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (ShopEmptyText) ShopEmptyText->SetVisibility(bShopTabs && RenderedOfferIndices.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	for (int32 Index = 0; Index < OfferGrid->GetChildrenCount(); ++Index)
	{
		auto* Tile = Cast<UPDTradeItemButton>(OfferGrid->GetChildAt(Index));
		const int32 OfferIndex = RenderedOfferIndices.IsValidIndex(Index) ? RenderedOfferIndices[Index] : INDEX_NONE;
		if (!Tile || !ViewModel || !ViewModel->Snapshot.Offers.IsValidIndex(OfferIndex)) continue;
		const auto& Offer = ViewModel->Snapshot.Offers[OfferIndex];
		Tile->SetIsSelected(Offer.EntryId == ViewModel->SelectedOfferId, false);
		Tile->SetIsEnabled(!IsBusy() && ViewModel->Mode == EPDTradeMode::Buy);
	}
	if (ViewModel && !ViewModel->SellLines.ContainsByPredicate([this](const auto& Line) { return Line.EntryId == SelectedSaleId; }))
	{
		SelectedSaleId = ViewModel->SellLines.IsEmpty() ? NAME_None : ViewModel->SellLines[0].EntryId;
	}
	// 판매 줄은 놓은 칸에 그린다. 칸을 고르지 않은 줄은 앞의 빈 칸이다.
	AssignSaleSlots();
	if (!SaleGrid) return;
	TArray<FPDItemContainerEntry> SaleEntries;
	if (ViewModel)
	{
		for (const TPair<FName, int32>& Pair : SaleSlots)
		{
			const FName StackId = Pair.Key;
			const FPDTradeLine* Line = ViewModel->SellLines.FindByPredicate([StackId](const FPDTradeLine& Entry) { return Entry.EntryId == StackId; });
			const FPDTradeItem* Stack = ViewModel->FindStack(StackId);
			if (!Line || !Stack) continue;
			FPDItemContainerEntry& Entry = SaleEntries.AddDefaulted_GetRef();
			Entry.SlotIndex = Pair.Value;
			Entry.Item = Stack->Item;
			if (!Entry.Item.ItemId.IsValid())
			{
				Entry.Item.ItemId = FGameplayTag::RequestGameplayTag(Stack->ItemId, false);
			}
			Entry.Item.Quantity = Line->Quantity;
		}
		SaleEntries.Sort([](const FPDItemContainerEntry& A, const FPDItemContainerEntry& B) { return A.SlotIndex < B.SlotIndex; });
	}
	// 처음에는 SaleVisibleRows줄이고, 마지막 줄까지 차면 한 줄씩 늘린다(늘 빈 칸이 하나 이상 있다). 넘치면 스크롤한다.
	const float CellSize = SaleCellSize > 0.f ? SaleCellSize : GetDefault<UPDInventoryUISettings>()->CellSize;
	const int32 Columns = FMath::Max(SaleColumns > 0 ? SaleColumns : GetDefault<UPDInventoryUISettings>()->GridColumns, 1);
	const int32 HighestSlot = SaleEntries.IsEmpty() ? INDEX_NONE : SaleEntries.Last().SlotIndex;
	const int32 Rows = FMath::Max(PDNPCTrade::SaleVisibleRows, FMath::DivideAndRoundUp(HighestSlot + 2, Columns));
	const int32 DisplaySlots = FMath::Min(Rows * Columns, UPDTradeViewModel::SellSlotCount);
	// 판매 줄·칸 크기·칸 수가 바뀔 때만 타일을 다시 만든다. 누르는 동안 다시 만들면 끌기가 끊긴다.
	if (!PDNPCTrade::SameEntries(SaleEntries, RenderedSaleEntries) || !FMath::IsNearlyEqual(CellSize, RenderedSaleCellSize) ||
		DisplaySlots != RenderedSaleSlots)
	{
		RenderedSaleEntries = SaleEntries;
		RenderedSaleCellSize = CellSize;
		RenderedSaleSlots = DisplaySlots;
		SaleGrid->SetColumnOverride(Columns);
		SaleGrid->RefreshEntries(SaleEntries, DisplaySlots, CellSize);
		if (SaleHost) SaleHost->SetHeightOverride(PDNPCTrade::SaleVisibleRows * CellSize);
	}
	const int32* SelectedSlot = SaleSlots.Find(SelectedSaleId);
	SaleGrid->SetExternalSelection(SelectedSlot ? *SelectedSlot : INDEX_NONE);
}

int32 UPDNPCTradeWidget::GetSaleColumns() const
{
	return FMath::Max(SaleColumns > 0 ? SaleColumns : GetDefault<UPDInventoryUISettings>()->GridColumns, 1);
}

void UPDNPCTradeWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	RefreshServiceTrade();
	// 출격 준비 상태는 정거장 상태로 모두에게 복제된다. 바뀌면 서비스 버튼을 잠그거나 푼다.
	const APlayerController* Owner = GetOwningPlayer();
	if (const UPDInventoryCommandComponent* Commands = Owner ? Owner->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr)
	{
		SetServiceLocked(Commands->IsStationServiceLocked());
	}
	// 판매 칸을 가방과 같은 규칙(설정 칸 크기에 가까운 칸으로 빈틈없이)으로 가운데 칸 너비에 맞춘다. 너비가 바뀔 때만 다시 잰다.
	// 스크롤 막대는 늘 자리를 차지하므로 그 너비를 뺀다.
	const UScrollBox* SaleScroll = SaleHost ? Cast<UScrollBox>(SaleHost->GetContent()) : nullptr;
	const float ScrollbarWidth = SaleScroll
		? SaleScroll->GetScrollbarThickness().X + SaleScroll->GetScrollbarPadding().Left + SaleScroll->GetScrollbarPadding().Right : 0.f;
	const float Width = DetailColumn ? DetailColumn->GetCachedGeometry().GetLocalSize().X - ScrollbarWidth : 0.f;
	int32 Columns = 0;
	float Cell = 0.f;
	if (Width > 1.f && !FMath::IsNearlyEqual(Width, SaleFittedWidth, 1.f) && PDInventoryUI::FitCellsToWidth(Width, Columns, Cell))
	{
		SaleFittedWidth = Width;
		SaleColumns = Columns;
		SaleCellSize = Cell;
		Render();
	}
}

UDragDropOperation* UPDNPCTradeWidget::MakeSaleDrag(const FPDItemInstance& Item, const int32 SaleSlot)
{
	const FName* StackId = SaleSlots.FindKey(SaleSlot);
	if (!StackId || !ViewModel || IsBusy()) return nullptr;
	auto* Operation = NewObject<UPDTradeDragDropOperation>(this);
	Operation->StackId = *StackId;
	Operation->Quantity = FMath::Max(Item.Quantity, 1);
	Operation->Source = EPDTradeDragSource::Sale;
	Operation->Pivot = EDragPivot::CenterCenter;
	if (const TSubclassOf<UPDInventoryItemWidget> ItemClass = GetDefault<UPDInventoryUISettings>()->ItemWidgetClass.LoadSynchronous())
	{
		auto* Visual = CreateWidget<UPDInventoryItemWidget>(this, ItemClass);
		Visual->Setup(nullptr, Item, SaleSlot, RenderedSaleCellSize > 0.f ? RenderedSaleCellSize : GetDefault<UPDInventoryUISettings>()->CellSize);
		Visual->MakeHitTestInvisibleRecursive();
		Operation->DefaultDragVisual = Visual;
	}
	return Operation;
}

void UPDNPCTradeWidget::HandleSaleClick(const FPDItemInstance& Item, const int32 SaleSlot)
{
	// 타일은 그대로 두고 선택과 설명만 바꾼다(판매 줄이 같으면 Render가 타일을 다시 만들지 않는다).
	if (const FName* StackId = SaleSlots.FindKey(SaleSlot))
	{
		SelectedSaleId = *StackId;
		Render();
	}
}

void UPDNPCTradeWidget::HandleSaleDoubleClick(const FPDItemInstance& Item, const int32 SaleSlot)
{
	if (const FName* StackId = SaleSlots.FindKey(SaleSlot))
	{
		ReturnSaleToInventory(*StackId);
	}
}

bool UPDNPCTradeWidget::ReturnSaleToInventory(const FName StackId)
{
	// 판매 목록에서만 뺀다. 가방에서 빠져 보이던 수량이 돌아온다.
	return ViewModel && !IsBusy() && ViewModel->RemoveSellItem(StackId);
}

bool UPDNPCTradeWidget::MoveSaleSlot(const FName StackId, const int32 TargetSlot)
{
	const int32* From = SaleSlots.Find(StackId);
	if (!From || !ViewModel || IsBusy() || TargetSlot < 0 || TargetSlot >= UPDTradeViewModel::SellSlotCount) return false;
	const int32 FromSlot = *From;
	// 다른 묶음이 있으면 서로 자리를 바꾼다.
	if (const FName* Occupant = SaleSlots.FindKey(TargetSlot); Occupant && *Occupant != StackId)
	{
		const FName Other = *Occupant;
		SaleSlots.Add(Other, FromSlot);
	}
	SaleSlots.Add(StackId, TargetSlot);
	SelectedSaleId = StackId;
	Render();
	return true;
}

void UPDNPCTradeWidget::AssignSaleSlots()
{
	// 화면에서만 쓰는 칸 번호다. 판매 목록에서 빠진 줄과 겹친 칸은 지우고, 새 줄은 앞의 빈 칸에 둔다.
	TSet<int32> Used;
	for (auto It = SaleSlots.CreateIterator(); It; ++It)
	{
		const FName StackId = It.Key();
		const bool bListed = ViewModel && ViewModel->SellLines.ContainsByPredicate([StackId](const FPDTradeLine& Line) { return Line.EntryId == StackId; });
		if (!bListed || It.Value() < 0 || It.Value() >= UPDTradeViewModel::SellSlotCount || Used.Contains(It.Value()))
		{
			It.RemoveCurrent();
			continue;
		}
		Used.Add(It.Value());
	}
	if (!ViewModel) return;
	for (const FPDTradeLine& Line : ViewModel->SellLines)
	{
		if (SaleSlots.Contains(Line.EntryId)) continue;
		int32 Free = 0;
		while (Used.Contains(Free)) ++Free;
		SaleSlots.Add(Line.EntryId, Free);
		Used.Add(Free);
	}
}

int32 UPDNPCTradeWidget::FindSaleSlotAt(const FVector2D& ScreenPosition) const
{
	return SaleGrid && SaleGrid->IsVisible() ? SaleGrid->GetSlotAtScreenPosition(ScreenPosition) : INDEX_NONE;
}

void UPDNPCTradeWidget::Render()
{
	if (!ServiceSwitcher || !TradeSwitcher) return;
	const bool bBusy = IsBusy();
	const bool bSell = ViewModel && ViewModel->Mode == EPDTradeMode::Sell;
	BuildItemLists();
	const int32 PageIndex = bDialogShown ? DialogPageIndex : ActiveTab == EPDServiceTab::Trade ? TradePageIndex :
		ActiveTab == EPDServiceTab::Quest && !ServiceBinding ? QuestPageIndex : PendingPageIndex;
	ServiceSwitcher->SetActiveWidgetIndex(PageIndex);
	if (PageIndex == PendingPageIndex) BuildPendingPage();
	TradeSwitcher->SetActiveWidgetIndex(bSell ? 1 : 0);
	UpdateTabSelection();
	const auto* Item = ViewModel ? (bSell ? ViewModel->FindStack(SelectedSaleId) : ViewModel->FindOffer(ViewModel->SelectedOfferId)) : nullptr;
	SelectedName->SetText(Item ? Item->DisplayName : TradeText(bSell ? TEXT("Sell.Title") : TEXT("Item.Select")));
	// 아이템을 고르기 전에는 NPC가 무엇을 파는지 설명한다.
	const TArray<FText>* TradeLines = TabLines.Find(EPDServiceTab::Trade);
	SelectedDescription->SetText(Item ? Item->Description : bSell ? TradeText(TEXT("Sell.Hint")) :
		TradeLines && !TradeLines->IsEmpty() ? FText::Join(FText::FromString(TEXT("\n")), *TradeLines) : TradeText(TEXT("Shop.Empty")));
	if (!bSell)
	{
		if (auto* Texture = Item ? Item->Icon.LoadSynchronous() : nullptr)
		{
			SelectedImage->SetBrushFromTexture(Texture);
			SelectedImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else SelectedImage->SetVisibility(ESlateVisibility::Hidden);
	}
	int32 Quantity = ViewModel ? ViewModel->BuyQuantity : 1;
	int32 MaxQuantity = ViewModel ? ViewModel->GetMaxBuyQuantity() : 0;
	if (bSell)
	{
		const auto* Line = ViewModel->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; });
		Quantity = Line ? Line->Quantity : 0;
		MaxQuantity = Item ? Item->AvailableQuantity : 0;
	}
	QuantityLabel->SetText(TradeText(bSell ? TEXT("Quantity.Sell") : TEXT("Quantity.Buy")));
	QuantityText->SetText(FText::AsNumber(Quantity));
	int64 Total = 0;
	// 미리보기(거래 연결 전)는 가격·크레딧이 없다. 0으로 보이지 않게 "확인 필요"로 둔다.
	const bool bPricesKnown = ViewModel && ViewModel->bSnapshotKnown && !ViewModel->Snapshot.bPreviewOnly;
	const bool bHasTotal = bPricesKnown && ViewModel->GetTotalPrice(Total);
	TotalText->SetText(bHasTotal ? FText::Format(TradeText(bSell ? TEXT("Price.Sell") : TEXT("Price.Buy")), FText::AsNumber(Total)) : TradeText(TEXT("Price.Unknown")));
	CreditsText->SetText(bPricesKnown ? FText::Format(TradeText(TEXT("Credits.Format")), FText::AsNumber(ViewModel->Snapshot.Credits)) : TradeText(TEXT("Credits.Unknown")));
	const bool bResearchPage = ServiceBinding && !bDialogShown && ActiveTab == EPDServiceTab::Upgrade;
	CreditsText->SetVisibility(bResearchPage ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	ShopNameText->SetText(ViewModel && ViewModel->bSnapshotKnown && !ViewModel->Snapshot.ShopName.IsEmpty() ? ViewModel->Snapshot.ShopName :
		!ServiceTitle.IsEmpty() ? ServiceTitle : TradeText(TEXT("Title.Shop")));
	if (bResearchPage) ShopNameText->SetText(UPDServiceViewModel::Text(TEXT("Research.UI.Title")));
	const bool bBackendConnected = ViewModel && (ViewModel->OnNativeRequest.IsBound() || ViewModel->OnRequest.IsBound());
	// 서비스 요청 결과(거절 사유·들어간 곳·저장 상태)가 있으면 그것을 먼저 보인다. 대화 화면에는 서비스 결과만 보인다.
	const FText ServiceStatus = ServiceViewModel ? ServiceViewModel->StatusText : FText::GetEmpty();
	StatusLabel->SetText(!ServiceStatus.IsEmpty() || bDialogShown ? ServiceStatus : ViewModel && !ViewModel->StatusText.IsEmpty() ? ViewModel->StatusText :
		(ViewModel && ViewModel->bSnapshotKnown && bBackendConnected ? FText::GetEmpty() : TradeText(TEXT("Status.BackendPending"))));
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
	if (MinusButton) MinusButton->SetIsEnabled(!bBusy && Quantity > 1);
	if (PlusButton) PlusButton->SetIsEnabled(!bBusy && Quantity < MaxQuantity);
	if (ConfirmButton)
	{
		ConfirmButton->SetButtonText(TradeText(bSell ? TEXT("Button.SellConfirm") : TEXT("Button.BuyConfirm")));
		ConfirmButton->SetIsEnabled(ViewModel && ViewModel->CanConfirm());
		if (UPDUITheme::Resolve(this)->AccentButtonStyle) ConfirmButton->SetStyle(UPDUITheme::Resolve(this)->AccentButtonStyle);
	}
	if (ResetButton) ResetButton->SetIsEnabled(!bBusy);
	if (CloseButton) CloseButton->SetIsEnabled(!bBusy);
	for (int32 Index = 0; Index < TabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Tab = TabButtons[Index]) Tab->SetIsEnabled(!bBusy && !IsTabLocked(static_cast<EPDServiceTab>(Index)));
	}
	if (BuyTab) BuyTab->SetIsEnabled(!bBusy);
	if (SellTab) SellTab->SetIsEnabled(!bBusy);
	// The temporary inventory list must also lock while a request is in flight.
	if (InventoryFallback) InventoryFallback->SetIsEnabled(!bBusy);
	OnPresentationChanged();
}

void UPDNPCTradeWidget::ChangeQuantity(int32 Delta)
{
	if (!ViewModel || IsBusy()) return;
	if (ViewModel->Mode == EPDTradeMode::Buy)
	{
		if (Delta > 0 && ViewModel->BuyQuantity >= ViewModel->GetMaxBuyQuantity()) return;
		ViewModel->SetBuyQuantity(ViewModel->BuyQuantity + Delta);
	}
	else if (const auto* Line = ViewModel->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; }))
	{
		const auto* Stack = ViewModel->FindStack(SelectedSaleId);
		if (!Stack || (Delta > 0 && Line->Quantity >= Stack->AvailableQuantity)) return;
		ViewModel->SetSellQuantity(SelectedSaleId, Line->Quantity + Delta);
	}
}

void UPDNPCTradeWidget::UpdateTabSelection()
{
	for (auto* Button : {BuyTab.Get(), SellTab.Get()})
	{
		if (Button)
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
		}
	}
	for (int32 Index = 0; Index < TabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Button = TabButtons[Index])
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(!bDialogShown && Index == static_cast<int32>(ActiveTab), false);
		}
	}
	if (BuyTab) BuyTab->SetIsSelected(!ViewModel || ViewModel->Mode == EPDTradeMode::Buy, false);
	if (SellTab) SellTab->SetIsSelected(ViewModel && ViewModel->Mode == EPDTradeMode::Sell, false);
	// 탭 줄이 숨겨진 상점(분류 없음)에서는 어떤 상점 탭도 선택 상태로 두지 않는다.
	const bool bShopTabs = HasShopTabs();
	for (int32 Index = 0; Index < ShopTabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Button = ShopTabButtons[Index])
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(bShopTabs && ShopTabs[Index] == ActiveShopTab, false);
			Button->SetIsEnabled(!IsBusy());
		}
	}
}

void UPDNPCTradeWidget::ShowShopTab(const EPDShopTab Tab)
{
	if (IsBusy() || Tab == EPDShopTab::Other || !HasShopTabs()) return;
	ActiveShopTab = Tab;
	Render();
}

bool UPDNPCTradeWidget::HasShopTabs() const
{
	return ViewModel && ViewModel->bSnapshotKnown
		&& ViewModel->Snapshot.Offers.ContainsByPredicate([](const FPDTradeItem& Offer) { return Offer.ShopTab != EPDShopTab::Other; });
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
	bDialogShown = false;
	ActiveTab = Tab;
	ConfirmResearch = NAME_None;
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
	// 버튼에 초점이 있으면 Tab은 초점 이동으로 먼저 쓰인다. 창의 키는 버튼까지 내려가기 전에 받는다.
	// 메뉴 입력 모드라 게임 입력(E 상호작용·Tab 인벤토리)은 오지 않는다. 키를 누르고 있어도 한 번만 처리한다.
	const auto* Settings = GetDefault<UPDUISettings>();
	const FKey Key = Event.GetKey();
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
	if (!TabRow) return;
	// 버튼은 TabButtons가 붙잡고 있다. 탭 줄에는 보일 탭만 순서대로 다시 붙인다. 양끝은 Q·E 안내다.
	TabRow->ClearChildren();
	const auto AddHint = [this](UWidget* Hint, const FMargin& HintPadding)
	{
		if (!Hint) return;
		UHorizontalBoxSlot* HintSlot = TabRow->AddChildToHorizontalBox(Hint);
		HintSlot->SetVerticalAlignment(VAlign_Center);
		HintSlot->SetPadding(HintPadding);
	};
	AddHint(PreviousTabHint, FMargin(0, 0, 12, 0));
	for (const EPDServiceTab Tab : ServiceTabs)
	{
		if (UPDButtonBase* Button = FindTabButton(Tab))
		{
			TabRow->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0, 0, 8, 0));
		}
	}
	AddHint(NextTabHint, FMargin(4, 0, 0, 0));
	TabRow->SetVisibility(ServiceTabs.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	// 대화 화면 버튼은 탭과 같은 순서다. 끝은 닫기다.
	if (DialogButtonRow)
	{
		DialogButtonRow->ClearChildren();
		DialogButtons.Reset();
		for (const EPDServiceTab Tab : ServiceTabs)
		{
			DialogButtons.Add(AddButton(DialogButtonRow, TabKey(Tab), [this, Tab] { ShowServiceTab(Tab); }));
		}
		DialogButtons.Add(AddButton(DialogButtonRow, TEXT("Button.Close"), [this] { CloseScreen(); }));
	}
}

void UPDNPCTradeWidget::BuildPendingPage()
{
	if (!PendingPage) return;
	if (ServiceBinding && ActiveTab == EPDServiceTab::Quest) { BuildQuestPage(); return; }
	if (ServiceBinding && ActiveTab == EPDServiceTab::Upgrade) { BuildResearchPage(); return; }
	PendingPage->ClearChildren();
	AddText(PendingPage, TradeText(TabKey(ActiveTab)), false, true);
	if (const TArray<FText>* Lines = TabLines.Find(ActiveTab))
	{
		for (const FText& Line : *Lines) AddText(PendingPage, Line);
	}
	if (ServiceBinding && (ActiveTab == EPDServiceTab::Craft || ActiveTab == EPDServiceTab::CoreCraft))
	{
		UPDServiceComponent* Service = ServiceBinding->GetService();
		UPDInventoryComponent* Inventory = ServiceBinding->GetInventory();
		const UDataTable* Items = Service ? Service->GetServiceItems() : nullptr;
		const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
		int32 Recipes = 0;
		if (Items && Catalog && ServiceBinding->GetNPC())
		{
			// 해금된 제작법을 위에, 잠긴 제작법은 아래에 흐리게 두고 해금 조건을 보인다(UI 문서 §6).
			TArray<const FPDServiceItemData*> Rows;
			for (const FName Name : Items->GetRowNames())
			{
				const FPDServiceItemData* Row = Items->FindRow<FPDServiceItemData>(Name, TEXT("Craft UI"), false);
				if (!Row || !Catalog->FindDefinition(Row->ItemId) || Row->CraftYield <= 0 || Row->CraftNPC != ServiceBinding->GetNPC()->GetDataHandle().RowName) continue;
				Rows.Add(Row);
			}
			Rows.StableSort([this](const FPDServiceItemData& A, const FPDServiceItemData& B) { return ServiceBinding->IsUnlocked(A) && !ServiceBinding->IsUnlocked(B); });
			const UDataTable* Quests = Service ? Service->GetServiceQuests() : nullptr;
			for (const FPDServiceItemData* Row : Rows)
			{
				const UPDItemDefinition* Definition = Catalog->FindDefinition(Row->ItemId);
				const bool bUnlocked = ServiceBinding->IsUnlocked(*Row);
				++Recipes;
				UVerticalBox* Recipe = WidgetTree->ConstructWidget<UVerticalBox>();
				PendingPage->AddChildToVerticalBox(Recipe)->SetPadding(FMargin(0, 0, 0, 10));
				if (!bUnlocked) Recipe->SetRenderOpacity(LockedRecipeOpacity);
				AddText(Recipe, FText::Format(UPDServiceViewModel::Text(TEXT("Craft.Output")), Definition->DisplayName, FText::AsNumber(Row->CraftYield)), false, true);
				bool bCanCraft = bUnlocked && !IsBusy();
				if (!bUnlocked) AddText(Recipe, MakeUnlockCondition(*Row, Quests), true);
				for (const FPDServiceIngredient& Material : Row->Materials)
				{
					const UPDItemDefinition* MaterialDef = Catalog->FindDefinition(Material.ItemId);
					const int32 Bag = Inventory->CountByItemId(Material.ItemId);
					const int32 Stash = Inventory->CountInStash(Material.ItemId);
					bCanCraft &= MaterialDef && static_cast<int64>(Bag) + Stash >= Material.Count;
					AddText(Recipe, FText::Format(UPDServiceViewModel::Text(TEXT("Craft.Material")), MaterialDef ? MaterialDef->DisplayName : FText::FromName(Material.ItemId.GetTagName()),
						FText::AsNumber(Bag), FText::AsNumber(Stash), FText::AsNumber(Material.Count)), true);
				}
				UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>();
				Recipe->AddChild(Buttons);
				const FGameplayTag ItemId = Row->ItemId;
				const bool bCore = ActiveTab == EPDServiceTab::CoreCraft;
				UPDButtonBase* Button = AddButton(Buttons, TEXT("Button.BuyConfirm"), [this, ItemId, bCore] { if (ServiceBinding) ServiceBinding->Craft(ItemId, bCore); });
				if (Button)
				{
					Button->SetButtonText(UPDServiceViewModel::Text(TEXT("Craft.Confirm")));
					Button->SetIsEnabled(bCanCraft);
				}
			}
		}
		if (Recipes == 0) AddText(PendingPage, UPDServiceViewModel::Text(TEXT("Craft.Unavailable")), true);
		AddText(PendingPage, UPDServiceViewModel::Text(TEXT("Status.RuntimeOnly")), true);
	}
	else AddText(PendingPage, TradeText(TEXT("Service.Pending")), true);
}

void UPDNPCTradeWidget::BindNPCService(const APDServiceNPC& NPC)
{
	SelectedServiceQuest = NAME_None;
	SelectedResearch = NAME_None;
	SelectedResearchStage = 0;
	bResearchFollowNext = true;
	ResearchProgressRevision = -1;
	ResearchInventoryRevision = -1;
	ConfirmResearch = NAME_None;
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = NewObject<UPDServiceTradeBinding>(this);
	if (!ServiceBinding->Initialize(const_cast<APDServiceNPC*>(&NPC), GetOwningPlayer(), ViewModel)) ServiceBinding = nullptr;
}

bool UPDNPCTradeWidget::RefreshServiceTrade()
{
	return ServiceBinding && ServiceBinding->Refresh();
}

bool UPDNPCTradeWidget::NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	const auto* TradeDrag = Cast<UPDTradeDragDropOperation>(Operation);
	const FVector2D Position = Event.GetScreenSpacePosition();
	if (ActiveTab == EPDServiceTab::Trade && ViewModel && TradeDrag)
	{
		if (TradeDrag->Source == EPDTradeDragSource::Sale)
		{
			// 판매 칸에서 끌었다. 가방·창고 칸 위는 왼쪽 칸(UPDTradeInventoryPanel)이 받는다. 왼쪽 칸 빈 곳이면 판매에서만 빼고,
			// 다른 판매 칸에 놓으면 자리를 옮긴다.
			if (InventoryHost && InventoryHost->GetCachedGeometry().IsUnderLocation(Position))
			{
				return ReturnSaleToInventory(TradeDrag->StackId);
			}
			const int32 TargetSlot = FindSaleSlotAt(Position);
			return TargetSlot != INDEX_NONE && MoveSaleSlot(TradeDrag->StackId, TargetSlot);
		}
		// 가방·창고에서 끌었다. 판매 칸이나 가운데 상세 칸 어디에 놓아도 판매 칸에 올린다.
		if (DetailColumn && DetailColumn->GetCachedGeometry().IsUnderLocation(Position))
		{
			return SellFromInventory(TradeDrag->StackId, TradeDrag->Quantity, FindSaleSlotAt(Position));
		}
	}
	return Super::NativeOnDrop(Geometry, Event, Operation);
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
	CloseScreen();
	return true;
}

UWidget* UPDNPCTradeWidget::NativeGetDesiredFocusTarget() const
{
	if (ServiceBinding && !bDialogShown && ActiveTab == EPDServiceTab::Upgrade && ResearchFocusTarget) return ResearchFocusTarget;
	return ConfirmButton && ConfirmButton->GetIsEnabled() ? static_cast<UWidget*>(ConfirmButton.Get()) : CloseButton.Get();
}
