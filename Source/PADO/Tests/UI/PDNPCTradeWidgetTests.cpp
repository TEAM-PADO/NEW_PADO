#if WITH_DEV_AUTOMATION_TESTS
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "Misc/AutomationTest.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISettings.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Components/UniformGridPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/VerticalBox.h"
#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/SizeBox.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Input/Events.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCTradeCompositionTest, "PADO.UI.Trade.WidgetComposition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDNPCTradeCompositionTest::RunTest(const FString&)
{
	// No live local player in this offscreen test: initialize CommonUI's input assets explicitly.
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	auto* WidgetClass = LoadClass<UPDNPCTradeWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCTrade.WBP_NPCTrade_C"));
	if (!TestNotNull(TEXT("NPC widget blueprint loads"), WidgetClass))
	{
		UWorld* World = Instance->GetWorld();
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
		return false;
	}
	auto* Screen = CreateWidget<UPDNPCTradeWidget>(Instance, WidgetClass);
	TestNotNull(TEXT("Localization table referenced for cooking"), Screen->TradeTextTable.Get());
	Screen->AddToRoot();
	auto* VM = NewObject<UPDTradeViewModel>();
	VM->AddToRoot();
	VM->OnNativeRequest.AddLambda([](const FPDTradeRequest&) {});
	Screen->ViewModel = VM; // NativeConstruct binds the same presentation notifications as the live screen.
	const auto SlateWidget = Screen->TakeWidget();
	TestNotNull(TEXT("Native screen composition exists for WBP child"), Screen->GetRootWidget());
	const auto* Window = Cast<UBorder>(PDNPCDesigner::FindWidget(Screen, TEXT("Border_Window")));
	if (TestNotNull(TEXT("Theme window exists"), Window))
	{
		TestTrue(TEXT("Theme color is not multiplied twice"), Window->GetBrushColor().Equals(FLinearColor::White));
		const auto* Theme = UPDUITheme::Resolve(Screen);
		AddInfo(FString::Printf(TEXT("Resolved theme: %s, panel RGB %.4f %.4f %.4f"),
			*Theme->GetPathName(), Theme->Panel.R, Theme->Panel.G, Theme->Panel.B));
	}
	FPDTradeSnapshot State;
	State.ShopId = TEXT("CompositionShop");
	State.ShopName = UPDTradeViewModel::Text(TEXT("Title.Shop"));
	State.Credits = 2450;
	State.Revision = 1;
	for (int32 Index = 0; Index < 18; ++Index)
	{
		FPDTradeItem Item;
		Item.EntryId = FName(*FString::Printf(TEXT("Entry%d"), Index));
		Item.ItemId = TEXT("TestMaterial");
		Item.DisplayName = FText::FromString(FString::Printf(TEXT("Test item %d"), Index + 1));
		Item.Description = FText::FromString(TEXT("Test item description. Actual item data is supplied by the inventory/shop owner."));
		Item.AvailableQuantity = 20;
		Item.UnitPrice = 120;
		State.Offers.Add(Item);
		State.SellableStacks.Add(Item);
	}
	VM->SetSnapshot(State);
	Screen->ShowTradeTab();
	TArray<UWidget*> Widgets;
	PDNPCDesigner::GetLayout(Screen)->WidgetTree->GetAllWidgets(Widgets);
	int32 TileCount = 0;
	for (auto* Child : Widgets) if (Cast<UPDTradeItemButton>(Child)) ++TileCount;
	TestEqual(TEXT("18 offers and 18 owned stacks composed (sale slots use inventory tiles)"), TileCount, 36);
	const auto Capture = [this, &SlateWidget](const TCHAR* Name, FVector2D DrawSize = FVector2D(1600, 900))
	{
		if (!FApp::CanEverRender()) return;
		// PNG export applies sRGB encoding; avoid applying display gamma a second time.
		FWidgetRenderer Renderer(false);
		auto* Target = Renderer.DrawWidget(SlateWidget, DrawSize);
		if (!Target) { AddInfo(TEXT("Render target unavailable; screenshot skipped.")); return; }
		// Auto-wrapped text resolves against its arranged width after the first paint.
		Renderer.DrawWidget(Target, SlateWidget, DrawSize, 0.f);
		FBufferArchive Bytes;
		if (TestTrue(TEXT("Widget render target exported"), FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)))
		{
			const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/NPCTradeScreens");
			IFileManager::Get().MakeDirectory(*Directory, true);
			TestTrue(TEXT("Screenshot saved"), FFileHelper::SaveArrayToFile(Bytes, *(Directory / Name)));
		}
	};
	Capture(TEXT("Buy.png"));
	auto* Popover = PDNPCDesigner::FindWidget(Screen, TEXT("TradePopover"));
	auto* ContextActions = PDNPCDesigner::FindWidget(Screen, TEXT("ContextActions"));
	auto* Offers = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("OfferGrid")));
	auto* FirstOffer = Offers && Offers->GetChildrenCount() > 0 ? Cast<UPDTradeItemButton>(Offers->GetChildAt(0)) : nullptr;
	auto* SecondOffer = Offers && Offers->GetChildrenCount() > 1 ? Cast<UPDTradeItemButton>(Offers->GetChildAt(1)) : nullptr;
	const bool bCombined = PDNPCDesigner::FindWidget(Screen, TEXT("TradeCombinedBody")) != nullptr;
	if (bCombined && TestNotNull(TEXT("Shop has selectable offers"), SecondOffer))
	{
		TestTrue(TEXT("Inventory and shop coexist without a mode toggle"), PDNPCDesigner::FindWidget(Screen, TEXT("ModeTabs"))->GetVisibility() == ESlateVisibility::Collapsed);
		SecondOffer->OnClicked().Broadcast();
		TestTrue(TEXT("Shop selection enters purchase mode"), VM->Mode == EPDTradeMode::Buy);
		TestEqual(TEXT("Purchase selects the clicked offer"), VM->SelectedOfferId, State.Offers[1].EntryId);
		TestTrue(TEXT("Selection exposes shared transaction controls"), PDNPCDesigner::FindWidget(Screen, TEXT("TradeDetailsPanel"))->IsVisible());
		TestTrue(TEXT("Owned item can be selected for sale"), Screen->SellFromInventory(State.SellableStacks[0].EntryId,2));
		TestTrue(TEXT("Owned selection switches to sale"), VM->Mode == EPDTradeMode::Sell);
		TestEqual(TEXT("Shared transaction has one selected sale"), VM->SellLines.Num(),1);
		TestEqual(TEXT("Requested quantity is preserved"), VM->SellLines[0].Quantity,2);
		Offers = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("OfferGrid")));
		FirstOffer = Cast<UPDTradeItemButton>(Offers->GetChildAt(0));
		TestTrue(TEXT("Shop stays interactive during sale selection"), FirstOffer->GetIsEnabled());
		FirstOffer->OnClicked().Broadcast();
		TestTrue(TEXT("Shop can be selected directly from sale mode"), VM->Mode == EPDTradeMode::Buy);
		TestTrue(TEXT("Switching source clears the previous sale draft"), VM->SellLines.IsEmpty());
		TestFalse(TEXT("Selecting items never submits a transaction"), VM->bBusy);
		Capture(TEXT("Combined-Buy.png"));
		const auto OriginalOffer=State.Offers[1];
		++State.Revision;State.Offers[1].UnitsPerPurchase=30;State.Offers[1].UnitPrice=600;
		State.Offers[1].DisplayName=FText::FromString(TEXT("라이플 일반탄"));State.Offers[1].ItemId=TEXT("Item.Id.Ammo.Rifle.Basic");
		VM->SetSnapshot(State);
		Offers=Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen,TEXT("OfferGrid")));
		CastChecked<UPDTradeItemButton>(Offers->GetChildAt(1))->OnClicked().Broadcast();
		CastChecked<UPDButtonBase>(PDNPCDesigner::FindWidget(Screen,TEXT("PlusButton")))->OnClicked().Broadcast();
		TestEqual(TEXT("Actual shop increment counts bundles"),VM->BuyQuantity,2);
		TestTrue(TEXT("Actual shared controls expose rounds as well as bundle count"),CastChecked<UCommonTextBlock>(PDNPCDesigner::FindWidget(Screen,TEXT("QuantityLabel")))->GetText().EqualTo(UPDTradeViewModel::DescribeQuantity(&State.Offers[1],2)));
		Capture(TEXT("Combined-AmmoBundles.png"));
		State.Offers[1]=OriginalOffer;State.SellableStacks[0].AvailableQuantity=1;++State.Revision;VM->SetSnapshot(State);
		TestTrue(TEXT("Singleton item can be selected for sale"),Screen->SellFromInventory(State.SellableStacks[0].EntryId,1));
		TestEqual(TEXT("Singleton shop sale hides quantity controls"),PDNPCDesigner::FindWidget(Screen,TEXT("PlusButton"))->GetVisibility(),ESlateVisibility::Collapsed);
		Capture(TEXT("Combined-SingletonSale.png"));
		State.SellableStacks[0].AvailableQuantity=20;++State.Revision;VM->SetSnapshot(State);VM->ResetDraft();
	}
	else if (TestNotNull(TEXT("Context card exists"), Popover) && TestNotNull(TEXT("Shop has hoverable offers"), SecondOffer))
	{
		TestTrue(TEXT("Idle shop has no permanent information card"), Popover->GetVisibility() == ESlateVisibility::Collapsed);
		TestTrue(TEXT("Idle shop hides the old detail column"), PDNPCDesigner::FindWidget(Screen, TEXT("TradeDetailsPanel"))->GetVisibility() == ESlateVisibility::Collapsed);
		const FName BeforeHover = VM->SelectedOfferId;
		SecondOffer->OnHovered().Broadcast();
		TestTrue(TEXT("Hover opens item information"), Popover->IsVisible());
		TestEqual(TEXT("Hover never changes the purchase draft"), VM->SelectedOfferId, BeforeHover);
		TestTrue(TEXT("Hover has no purchase controls"), ContextActions && ContextActions->GetVisibility() == ESlateVisibility::Collapsed);
		SecondOffer->OnClicked().Broadcast();
		TestEqual(TEXT("Click pins the intended offer"), VM->SelectedOfferId, State.Offers[1].EntryId);
		TestTrue(TEXT("Pinned card exposes purchase controls"), ContextActions && ContextActions->IsVisible());
		FirstOffer->OnHovered().Broadcast();
		const auto* ContextName = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(Screen, TEXT("ContextName")));
		TestTrue(TEXT("Hovering another offer cannot replace a pinned purchase"), ContextName && ContextName->GetText().EqualTo(State.Offers[1].DisplayName));
		Capture(TEXT("Buy-Pinned.png"));
		++State.Revision;State.Offers[1].UnitsPerPurchase=30;State.Offers[1].UnitPrice=600;
		VM->SetSnapshot(State);VM->SetBuyQuantity(2);
		const auto* BundleQuantity=Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(Screen,TEXT("ContextQuantity")));
		if(BundleQuantity && BundleQuantity->IsVisible())
		{
			TestTrue(TEXT("Real purchase card identifies bundles and actual rounds"),BundleQuantity->GetText().EqualTo(UPDTradeViewModel::DescribeQuantity(&State.Offers[1],2)));
			Capture(TEXT("Buy-AmmoBundles.png"));
		}
		auto* Maximum = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Screen, TEXT("ContextMax")));
		if (TestNotNull(TEXT("Pinned purchase supports maximum quantity"), Maximum)) Maximum->OnClicked().Broadcast();
		TestEqual(TEXT("Maximum respects available credits and quantity"), VM->BuyQuantity, VM->GetMaxBuyQuantity());
		TestFalse(TEXT("Preview, selection and quantity changes never send a purchase"), VM->bBusy);
		const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
		SlateWidget->OnPreviewKeyDown(Screen->GetCachedGeometry(), Escape);
		TestTrue(TEXT("Escape dismisses the card before leaving the shop"), Popover->GetVisibility() == ESlateVisibility::Collapsed);
		TestTrue(TEXT("Escape keeps the trade page active"), Screen->GetActiveTab() == EPDServiceTab::Trade && !Screen->IsDialogShown());
		VM->ResetDraft();
	}
	auto* Sources = Cast<UWidgetSwitcher>(PDNPCDesigner::FindWidget(Screen, TEXT("TradeSources")));
	auto* InventoryToggle = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Screen, TEXT("TradeInventoryToggle")));
	if (!bCombined && TestNotNull(TEXT("Trade source switcher exists"), Sources) && TestNotNull(TEXT("Buy mode can inspect the bag"), InventoryToggle))
	{
		TestEqual(TEXT("Buy starts with shop visible"), Sources->GetActiveWidgetIndex(), 0);
		TestTrue(TEXT("Bag toggle has a click handler"), InventoryToggle->OnClicked().IsBound());
		InventoryToggle->OnClicked().Broadcast();
		TestEqual(TEXT("Bag opens without switching to sell"), Sources->GetActiveWidgetIndex(), 1);
		TestTrue(TEXT("Inspecting bag keeps buy mode"), VM->Mode == EPDTradeMode::Buy);
		auto* InventoryGrid = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("InventoryGrid")));
		auto* PreviewTile = InventoryGrid && InventoryGrid->GetChildrenCount() ? Cast<UPDTradeItemButton>(InventoryGrid->GetChildAt(0)) : nullptr;
		if (TestNotNull(TEXT("Bag preview has an item"), PreviewTile))
		{
			TestTrue(TEXT("Bag preview keeps item text readable"), PreviewTile->GetIsEnabled());
			TestFalse(TEXT("Bag preview cannot submit a sale"), PreviewTile->IsInteractionEnabled());
		}
		InventoryToggle->OnClicked().Broadcast();
		TestEqual(TEXT("Second click returns to shop"), Sources->GetActiveWidgetIndex(), 0);
	}
	VM->SetMode(EPDTradeMode::Sell);
	// Sale slots start at three rows and grow by a row once the last row fills (there is always a free slot).
	Screen->ShowTradeTab();
	if (Sources && !bCombined) TestEqual(TEXT("Sell mode shows inventory"), Sources->GetActiveWidgetIndex(), 1);
	const int32 Columns = Screen->GetSaleColumns();
	const int32 StartSlots = Screen->GetSaleSlotCount();
	TestEqual(TEXT("Sale slots start at three rows"), StartSlots, 3 * Columns);
	const int32 FillCount = FMath::Min(StartSlots, State.SellableStacks.Num());
	for (int32 Index = 0; Index < FillCount; ++Index) Screen->RegisterSale(State.SellableStacks[Index].EntryId, 1);
	Screen->ShowTradeTab();
	if (FillCount == StartSlots)
	{
		TestEqual(TEXT("A full last row adds one more row"), Screen->GetSaleSlotCount(), StartSlots + Columns);
		Capture(TEXT("Sale-Grow.png"));
	}
	VM->ResetDraft();
	for (int32 Index = 0; Index < 3; ++Index) Screen->RegisterSale(State.SellableStacks[Index].EntryId, Index + 1);
	Screen->ShowTradeTab();
	// Layout can refit the number of columns after the first paint; compare to the current width.
	TestEqual(TEXT("Sale slots shrink back to three rows"), Screen->GetSaleSlotCount(), 3 * Screen->GetSaleColumns());
	TestEqual(TEXT("UI registers three distinct owned stacks"), VM->SellLines.Num(), 3);
	Widgets.Reset();
	PDNPCDesigner::GetLayout(Screen)->WidgetTree->GetAllWidgets(Widgets);
	int32 SelectedTabs = 0;
	for (auto* Child : Widgets)
	{
		if (const auto* Button = Cast<UPDButtonBase>(Child))
		{
			if (!Cast<UPDTradeItemButton>(Child) && Button->GetSelected()) ++SelectedTabs;
		}
	}
	TestEqual(TEXT("Exactly one service tab and one trade mode selected"), SelectedTabs, 2);
	Capture(TEXT("Sell.png"));
	const auto CheckLayout = [this, Screen, bCombined]
	{
		const auto* Columns = Cast<UHorizontalBox>(PDNPCDesigner::FindWidget(Screen, TEXT("TradeColumns")));
		if (!TestNotNull(TEXT("Trade columns exist"), Columns)) return;
		if (!TestEqual(TEXT("Trade has two content columns"), Columns->GetChildrenCount(), 2)) return;
		const auto& Left = Columns->GetChildAt(0)->GetCachedGeometry();
		const auto& Right = Columns->GetChildAt(1)->GetCachedGeometry();
		TestTrue(TEXT("Two columns retain usable width"), Left.GetLocalSize().X > 0 && Right.GetLocalSize().X > 0);
		TestTrue(TEXT("Trade columns do not overlap"), Left.LocalToAbsolute(Left.GetLocalSize()).X <= Right.GetAbsolutePosition().X + 1.f);
		// The sale-removal button is gone (drag or double-click a sale tile back instead). Sale slots scroll inside their host.
		TestNull(TEXT("Sale removal row removed"), PDNPCDesigner::FindWidget(Screen, TEXT("SaleRemoveRow")));
		const auto* Quantity = PDNPCDesigner::FindWidget(Screen, TEXT("TradeQuantityRow"));
		const auto* SaleHost = PDNPCDesigner::FindWidget(Screen, TEXT("SaleSlotsHost"));
		if (!bCombined && SaleHost && TestNotNull(TEXT("Quantity row exists"), Quantity))
		{
			const auto& HostGeometry = SaleHost->GetCachedGeometry();
			TestTrue(TEXT("Sale slots stay above quantity"),
				HostGeometry.LocalToAbsolute(HostGeometry.GetLocalSize()).Y <= Quantity->GetCachedGeometry().GetAbsolutePosition().Y + 1.f);
		}
	};
	CheckLayout();
	Capture(TEXT("Sell-720p.png"), FVector2D(1280, 720));
	CheckLayout();

	// 분류된 상점: 무기·탄약·장비·소모품 탭으로 나뉘고 고른 탭의 품목만 보인다. 분류 없는 상점(위)은 탭 없이 모두 보인다.
	const auto CountTiles = [&Screen]()
	{
		TArray<UWidget*> All;
		PDNPCDesigner::GetLayout(Screen)->WidgetTree->GetAllWidgets(All);
		int32 Count = 0;
		for (auto* Child : All) if (Cast<UPDTradeItemButton>(Child)) ++Count;
		return Count;
	};
	TestFalse(TEXT("Unclassified offers show without shop tabs"), Screen->HasShopTabs());
	FPDTradeSnapshot Classified = State;
	Classified.ShopId = TEXT("ClassifiedShop");
	Classified.Offers.Reset();
	Classified.SellableStacks.Reset();
	for (const EPDShopTab Tab : {EPDShopTab::Weapon, EPDShopTab::Weapon, EPDShopTab::Ammo, EPDShopTab::Consumable})
	{
		FPDTradeItem Item = State.Offers[0];
		Item.EntryId = FName(*FString::Printf(TEXT("Classified%d"), Classified.Offers.Num()));
		Item.ShopTab = Tab;
		Classified.Offers.Add(Item);
	}
	VM->SetMode(EPDTradeMode::Buy);
	VM->SetSnapshot(Classified);
	Screen->ShowTradeTab();
	TestTrue(TEXT("Classified offers show shop tabs"), Screen->HasShopTabs());
	TestTrue(TEXT("All categories open first"), Screen->GetActiveShopTab() == EPDShopTab::Other);
	TestEqual(TEXT("All tab lists every classified offer"), CountTiles(), 4);
	auto* CatalogGrid = CastChecked<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("OfferGrid")));
	auto* WeaponTile = CastChecked<UPDTradeItemButton>(CatalogGrid->GetChildAt(0));
	const TWeakPtr<SWidget> WeaponSlate = WeaponTile->GetCachedWidget();
	auto* AmmoTile = CastChecked<UPDTradeItemButton>(CatalogGrid->GetChildAt(2));
	Screen->ShowShopTab(EPDShopTab::Weapon);
	TestEqual(TEXT("Weapon tab lists only weapons"), CountTiles(), 2);
	TestTrue(TEXT("Filtering keeps the existing weapon tile"), CatalogGrid->GetChildAt(0) == WeaponTile);
	Capture(TEXT("Shop-Tabs.png"));
	Screen->ShowShopTab(EPDShopTab::Ammo);
	TestEqual(TEXT("Ammo tab lists only ammo"), CountTiles(), 1);
	TestTrue(TEXT("Switching tabs selects an item of that tab"), VM->SelectedOfferId == FName(TEXT("Classified2")));
	TestTrue(TEXT("Ammo tab reuses its tile from the full catalog"), CatalogGrid->GetChildAt(0) == AmmoTile);
	WeaponTile->OnClicked().Broadcast();
	TestEqual(TEXT("A detached tile cannot change the visible selection"), VM->SelectedOfferId, Classified.Offers[2].EntryId);
	++Classified.Revision;
	Classified.Offers[0].UnitPrice = 315;
	VM->SetSnapshot(Classified);
	TestTrue(TEXT("Refreshing inventory leaves the visible offer attached"), CatalogGrid->GetChildAt(0) == AmmoTile);
	Screen->ShowShopTab(EPDShopTab::Weapon);
	TestTrue(TEXT("Returning to a tab reuses its tile and its Slate tree"),
		CatalogGrid->GetChildAt(0) == WeaponTile && WeaponSlate.IsValid() && WeaponTile->GetCachedWidget() == WeaponSlate.Pin());
	const auto* UpdatedPrice = Cast<UCommonTextBlock>(WeaponTile->GetWidgetFromName(TEXT("ItemPrice")));
	if (TestNotNull(TEXT("Reused offer has an authored price label"), UpdatedPrice))
		TestTrue(TEXT("A detached offer picks up its new price when shown again"),
			UpdatedPrice->GetText().ToString().Contains(FText::AsNumber(315).ToString()));
	Screen->ShowShopTab(EPDShopTab::Gear);
	TestEqual(TEXT("Chosen empty tab stays open and lists nothing"), CountTiles(), 0);
	TestTrue(TEXT("An empty tab leaves nothing selected to buy"), VM->SelectedOfferId.IsNone());
	TArray<UWidget*> TextWidgets;
	PDNPCDesigner::GetLayout(Screen)->WidgetTree->GetAllWidgets(TextWidgets);
	const FString EmptyNotice = UPDTradeViewModel::Text(TEXT("Shop.TabEmpty")).ToString();
	TestTrue(TEXT("Empty tab explains itself"), TextWidgets.ContainsByPredicate([&EmptyNotice](const UWidget* Child)
	{
		const auto* Text = Cast<UCommonTextBlock>(Child);
		return Text && Text->GetText().ToString() == EmptyNotice && Text->GetVisibility() != ESlateVisibility::Collapsed;
	}));
	Screen->ShowShopTab(EPDShopTab::Weapon);

	VM->ClearShop();
	VM->SetMode(EPDTradeMode::Sell);
	Screen->ShowTradeTab();
	Capture(TEXT("Sell-Empty.png"));
	CheckLayout();
	Screen->ShowQuestTab();
	Widgets.Reset();
	PDNPCDesigner::GetLayout(Screen)->WidgetTree->GetAllWidgets(Widgets);
	const auto* ServiceSwitcher = Cast<UWidgetSwitcher>(PDNPCDesigner::FindWidget(Screen, TEXT("ServiceSwitcher")));
	bool bQuestShown = bCombined && ServiceSwitcher && ServiceSwitcher->GetActiveWidgetIndex() == 1;
	for (auto* Child : Widgets)
	{
		if (const auto* Switcher = Cast<UWidgetSwitcher>(Child))
		{
			if (Switcher->GetChildrenCount() >= 2 && Cast<UHorizontalBox>(Switcher->GetChildAt(0)))
				bQuestShown = Switcher->GetActiveWidgetIndex() == 1;
		}
	}
	TestTrue(TEXT("Quest tab switches to integration host"), bQuestShown);

	// Station service NPCs show only their role's tabs in order; unconnected tabs share the pending page.
	Screen->SetServiceTitle(FText::FromString(TEXT("Blacksmith")));
	Screen->SetTabLines(EPDServiceTab::Trade, {FText::FromString(TEXT("Trade description line."))});
	Screen->SetTabLines(EPDServiceTab::Craft, {FText::FromString(TEXT("Craft description line."))});
	Screen->SetServiceTabs({EPDServiceTab::Trade, EPDServiceTab::Craft, EPDServiceTab::Quest});
	TestTrue(TEXT("First service tab opens"), Screen->GetActiveTab() == EPDServiceTab::Trade);
	const auto* TabRow = Cast<UHorizontalBox>(PDNPCDesigner::FindWidget(Screen, TEXT("ServiceTabs")));
	if (TestNotNull(TEXT("Tab row exists"), TabRow))
	{
		int32 TabCount = 0;
		for (int32 Index = 0; Index < TabRow->GetChildrenCount(); ++Index)
		{
			if (Cast<UPDButtonBase>(TabRow->GetChildAt(Index))) ++TabCount;
		}
		TestEqual(TEXT("Only the role's tabs are shown"), TabCount, 3);
		TestEqual(TEXT("Previous/next key hints sit at both ends"), TabRow->GetChildrenCount(), 5);
	}
	Capture(TEXT("Service-Trade.png"));
	Screen->ShowServiceTab(EPDServiceTab::Upgrade);
	TestTrue(TEXT("A tab the role lacks does not open"), Screen->GetActiveTab() == EPDServiceTab::Trade);
	// Q/E move between the visible tabs and wrap at both ends.
	Screen->MoveServiceTab(1);
	TestTrue(TEXT("Next tab"), Screen->GetActiveTab() == EPDServiceTab::Craft);
	Screen->MoveServiceTab(-1);
	Screen->MoveServiceTab(-1);
	TestTrue(TEXT("Previous from the first tab wraps to the last"), Screen->GetActiveTab() == EPDServiceTab::Quest);
	Screen->MoveServiceTab(1);
	TestTrue(TEXT("Next from the last tab wraps to the first"), Screen->GetActiveTab() == EPDServiceTab::Trade);
	TestTrue(TEXT("Default tab keys are Q and E"), GetDefault<UPDUISettings>()->NPCPreviousTabKey == EKeys::Q &&
		GetDefault<UPDUISettings>()->NPCNextTabKey == EKeys::E);
	TestEqual(TEXT("Quest tab is labeled 의뢰"), UPDTradeViewModel::Text(TEXT("Tab.Quest")).ToString(), FString(TEXT("의뢰")));
	Screen->ShowServiceTab(EPDServiceTab::Craft);
	const auto* Pending = Cast<UVerticalBox>(PDNPCDesigner::FindWidget(Screen, TEXT("PendingPage")));
	if (TestNotNull(TEXT("Pending page exists"), Pending))
	{
		TestEqual(TEXT("Craft tab shows title, description and pending note"), Pending->GetChildrenCount(), 3);
	}
	Capture(TEXT("Service-Craft.png"));

	// NPC 대화 화면: 인사와 탭과 같은 순서의 버튼(끝은 닫기). Q/E로 탭에 들어간다.
	Screen->SetGreeting(FText::FromString(TEXT("필요한 게 있으면 말해.")));
	Screen->ShowDialog();
	TestTrue(TEXT("Dialog page is shown"), Screen->IsDialogShown());
	const auto* DialogButtons = Cast<UHorizontalBox>(PDNPCDesigner::FindWidget(Screen, TEXT("DialogButtons")));
	if (TestNotNull(TEXT("Dialog buttons exist"), DialogButtons))
	{
		TestEqual(TEXT("One button per tab plus close"), DialogButtons->GetChildrenCount(), 4);
	}
	Capture(TEXT("Service-Dialog.png"));
	Screen->MoveServiceTab(1);
	TestTrue(TEXT("Next from the dialog opens the first tab"), !Screen->IsDialogShown() && Screen->GetActiveTab() == EPDServiceTab::Trade);
	Screen->ShowDialog();
	Screen->MoveServiceTab(-1);
	TestTrue(TEXT("Previous from the dialog opens the last tab"), !Screen->IsDialogShown() && Screen->GetActiveTab() == EPDServiceTab::Quest);

	// 출격 준비 중: 거래·제작은 잠기고(대화 화면으로 돌아가 이유를 보인다) 의뢰만 볼 수 있다.
	Screen->ShowServiceTab(EPDServiceTab::Trade);
	Screen->SetServiceLocked(true);
	TestTrue(TEXT("Locking while on a service tab returns to the dialog"), Screen->IsDialogShown());
	TestTrue(TEXT("Service tabs lock"), Screen->IsTabLocked(EPDServiceTab::Trade) && Screen->IsTabLocked(EPDServiceTab::Craft));
	TestFalse(TEXT("Quests stay viewable"), Screen->IsTabLocked(EPDServiceTab::Quest));
	Screen->ShowServiceTab(EPDServiceTab::Trade);
	TestTrue(TEXT("A locked tab does not open"), Screen->IsDialogShown());
	Screen->MoveServiceTab(1);
	TestTrue(TEXT("Q/E skip locked tabs"), !Screen->IsDialogShown() && Screen->GetActiveTab() == EPDServiceTab::Quest);
	Screen->ShowDialog();
	Capture(TEXT("Service-DialogLocked.png"));
	Screen->SetServiceLocked(false);
	Screen->SetServiceTabs({EPDServiceTab::Trade});
	TestTrue(TEXT("A single tab hides the tab row"), TabRow && TabRow->GetVisibility() == ESlateVisibility::Collapsed);
	VM->DeinitializeViewModel();
	VM->RemoveFromRoot();
	Screen->RemoveFromRoot();
	UWorld* World = Instance->GetWorld();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	return true;
}
#endif
