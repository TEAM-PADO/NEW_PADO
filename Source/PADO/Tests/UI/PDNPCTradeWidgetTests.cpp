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
#include "Misc/ScopeExit.h"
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
	ON_SCOPE_EXIT
	{
		UWorld* World = Instance->GetWorld();
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	UClass* WidgetClass = UPDNPCTradeWidget::LoadStationScreenClass();
	if (!TestNotNull(TEXT("Production station NPC widget blueprint loads"), WidgetClass)) return false;
	auto* Screen = CreateWidget<UPDNPCTradeWidget>(Instance, WidgetClass);
	if (!TestNotNull(TEXT("Production widget instance"), Screen)) return false;
	TestNotNull(TEXT("Localization table referenced for cooking"), Screen->TradeTextTable.Get());
	Screen->AddToRoot();
	ON_SCOPE_EXIT { Screen->RemoveFromRoot(); };
	auto* VM = NewObject<UPDTradeViewModel>();
	VM->AddToRoot();
	ON_SCOPE_EXIT { VM->DeinitializeViewModel(); VM->RemoveFromRoot(); };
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
	auto* OfferGrid = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("OfferGrid")));
	auto* InventoryGrid = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("InventoryGrid")));
	auto* ShopPanel = PDNPCDesigner::FindWidget(Screen, TEXT("TradeShopPanel"));
	auto* OwnedPanel = PDNPCDesigner::FindWidget(Screen, TEXT("TradeInventoryPanel"));
	auto* DetailsPanel = PDNPCDesigner::FindWidget(Screen, TEXT("TradeDetailsPanel"));
	if (!TestNotNull(TEXT("Station offer grid"), OfferGrid)
		|| !TestNotNull(TEXT("Station inventory fallback grid"), InventoryGrid)
		|| !TestNotNull(TEXT("Station shop panel"), ShopPanel)
		|| !TestNotNull(TEXT("Station owned-item panel"), OwnedPanel)
		|| !TestNotNull(TEXT("Station item details"), DetailsPanel)) return false;
	TestEqual(TEXT("Station offers use the authored grid"), OfferGrid->GetChildrenCount(), State.Offers.Num());
	TestEqual(TEXT("Offscreen station fixture has a fallback tile per owned item"),
		InventoryGrid->GetChildrenCount(), State.SellableStacks.Num());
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
	auto* Offer = Cast<UPDTradeItemButton>(OfferGrid->GetChildAt(1));
	if (!TestNotNull(TEXT("Station shop has selectable offers"), Offer)) return false;
	TestTrue(TEXT("Purchase shows the catalog and hides the owned panel"), ShopPanel->IsVisible() && !OwnedPanel->IsVisible());
	Offer->OnClicked().Broadcast();
	TestTrue(TEXT("Shop selection enters purchase mode"), VM->Mode == EPDTradeMode::Buy);
	TestEqual(TEXT("Purchase selects the clicked offer"), VM->SelectedOfferId, State.Offers[1].EntryId);
	TestTrue(TEXT("Selection exposes station item details"), DetailsPanel->IsVisible());
	TestTrue(TEXT("Owned item can be selected for sale"), Screen->SellFromInventory(State.SellableStacks[0].EntryId, 2));
	TestTrue(TEXT("Owned selection switches to sale"), VM->Mode == EPDTradeMode::Sell);
	TestTrue(TEXT("Selling shows the owned panel and hides the catalog"), OwnedPanel->IsVisible() && !ShopPanel->IsVisible());
	if (!TestEqual(TEXT("One owned item is selected for sale"), VM->SellLines.Num(), 1)) return false;
	TestEqual(TEXT("Requested quantity is preserved"), VM->SellLines[0].Quantity, 2);
	VM->SetMode(EPDTradeMode::Buy);
	TestTrue(TEXT("Returning to buy shows the catalog"), ShopPanel->IsVisible() && !OwnedPanel->IsVisible());
	TestFalse(TEXT("Selecting items never submits a transaction"), VM->bBusy);
	Capture(TEXT("Station-Buy.png"));

	const FPDTradeItem OriginalOffer = State.Offers[1];
	++State.Revision;
	State.Offers[1].UnitsPerPurchase = 30;
	State.Offers[1].UnitPrice = 600;
	State.Offers[1].DisplayName = FText::FromString(TEXT("라이플 일반탄"));
	State.Offers[1].ItemId = TEXT("Item.Id.Ammo.Rifle.Basic");
	VM->SetSnapshot(State);
	auto* Plus = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Screen, TEXT("PlusButton")));
	auto* QuantityLabel = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(Screen, TEXT("QuantityLabel")));
	Offer = Cast<UPDTradeItemButton>(OfferGrid->GetChildAt(1));
	if (!TestNotNull(TEXT("Station offer after refresh"), Offer)
		|| !TestNotNull(TEXT("Station quantity increment"), Plus)
		|| !TestNotNull(TEXT("Station quantity label"), QuantityLabel)) return false;
	Offer->OnClicked().Broadcast();
	Plus->OnClicked().Broadcast();
	TestEqual(TEXT("Actual shop increment counts bundles"), VM->BuyQuantity, 2);
	TestTrue(TEXT("Actual controls expose rounds and bundle count"),
		QuantityLabel->GetText().EqualTo(UPDTradeViewModel::DescribeQuantity(&State.Offers[1], 2)));
	Capture(TEXT("Station-AmmoBundles.png"));

	State.Offers[1] = OriginalOffer;
	State.SellableStacks[0].AvailableQuantity = 1;
	++State.Revision;
	VM->SetSnapshot(State);
	TestTrue(TEXT("Singleton item can be selected for sale"), Screen->SellFromInventory(State.SellableStacks[0].EntryId, 1));
	TestEqual(TEXT("Singleton sale hides quantity controls"), Plus->GetVisibility(), ESlateVisibility::Collapsed);
	Capture(TEXT("Station-SingletonSale.png"));
	State.SellableStacks[0].AvailableQuantity = 20;
	++State.Revision;
	VM->SetSnapshot(State);
	VM->ResetDraft();
	VM->SetMode(EPDTradeMode::Sell);
	// Sale slots start at three rows and grow by a row once the last row fills (there is always a free slot).
	Screen->ShowTradeTab();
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
	Capture(TEXT("Sell.png"));
	const auto CheckSellLayout = [this, Screen, OwnedPanel]
	{
		const UWidget* DetailBounds = PDNPCDesigner::FindWidget(Screen, TEXT("StationDetailBounds"));
		TestTrue(TEXT("Sale inventory and detail share the authored columns"),
			DetailBounds && OwnedPanel->GetParent() == DetailBounds->GetParent());
		TestNull(TEXT("Sale removal row removed"), PDNPCDesigner::FindWidget(Screen, TEXT("SaleRemoveRow")));
		if (!FApp::CanEverRender() || !DetailBounds) return;
		const auto& Left = OwnedPanel->GetCachedGeometry();
		const auto& Right = DetailBounds->GetCachedGeometry();
		TestTrue(TEXT("Visible sale columns retain usable width"), Left.GetLocalSize().X > 0 && Right.GetLocalSize().X > 0);
		TestTrue(TEXT("Visible sale columns do not overlap"),
			Left.LocalToAbsolute(Left.GetLocalSize()).X <= Right.GetAbsolutePosition().X + 1.f);
	};
	CheckSellLayout();
	Capture(TEXT("Sell-720p.png"), FVector2D(1280, 720));
	CheckSellLayout();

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
	CheckSellLayout();
	Screen->ShowQuestTab();
	const auto* ServiceSwitcher = Cast<UWidgetSwitcher>(PDNPCDesigner::FindWidget(Screen, TEXT("ServiceSwitcher")));
	const UWidget* PendingPage = PDNPCDesigner::FindWidget(Screen, TEXT("PendingPage"));
	TestTrue(TEXT("Quest tab switches to the station service host"),
		ServiceSwitcher && PendingPage && ServiceSwitcher->GetActiveWidget() == PendingPage);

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
	return true;
}
#endif
