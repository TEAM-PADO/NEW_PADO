// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
#include "CommonTextBlock.h"
#include "AssetCompilingManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/Inventory/PDQuantityDialogWidget.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "Slate/WidgetRenderer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Misc/App.h"
#include "Input/Events.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/SNullWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/HittestGrid.h"
#include "Materials/MaterialRenderProxy.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"

namespace PDInventoryControlsTests
{
	struct FContext
	{
		UGameInstance* Instance;
		FContext()
		{
			ICommonInputModule::GetSettings().LoadData();
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->AddToRoot();
			Instance->InitializeStandalone();
		}
		~FContext()
		{
			UWorld* World = Instance->GetWorld();
			Instance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			Instance->RemoveFromRoot();
		}
	};

	bool Capture(const TSharedRef<SWidget>& Slate, const TCHAR* Name, FVector2D Size, float DeltaSeconds)
	{
		if (!FApp::CanEverRender()) return true;
		auto* PanelCache=IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.EnableInvalidationPanels"));
		const int32 PreviousCache=PanelCache ? PanelCache->GetInt() : 0;
		if(PanelCache)PanelCache->Set(0,ECVF_SetByCode);
		ON_SCOPE_EXIT {if(PanelCache)PanelCache->Set(PreviousCache,ECVF_SetByCode);};
		FAssetCompilingManager::Get().FinishAllCompilation();
		FWidgetRenderer Renderer(false, true);
		auto* Target=NewObject<UTextureRenderTarget2D>();
		Target->ClearColor=FLinearColor::Transparent; Target->TargetGamma=1.f;
		Target->InitCustomFormat(FMath::RoundToInt(Size.X),FMath::RoundToInt(Size.Y),PF_FloatRGBA,true);
		Target->UpdateResourceImmediate(true);
		const auto PreviousParent=Slate->GetParentWidget();
		const auto Window=SNew(SVirtualWindow).Size(Size);
		Window->SetAllowFastUpdate(false); Window->SetContent(Slate);
		FSlateApplication::Get().RegisterVirtualWindow(Window);
		FHittestGrid Grid;
		for(int32 Pass=0;Pass<3;++Pass)
		{
			FSlateApplication::Get().InvalidateAllWidgets(true);
			Window->InvalidateRootChildOrder(); Window->InvalidateRootLayout(); Window->ProcessWindowInvalidation();
			ENQUEUE_RENDER_COMMAND(PDInventoryCaptureUniforms)([](FRHICommandListImmediate& Commands)
			{FMaterialRenderProxy::UpdateDeferredCachedUniformExpressions(Commands);});
			Renderer.DrawWindow(Target,Grid,Window,1.f,Size,Pass==0 ? DeltaSeconds : 0.f,false);
			FlushRenderingCommands();
			if(Pass==0)FAssetCompilingManager::Get().FinishAllCompilation();
		}
		Window->SetContent(SNullWidget::NullWidget);
		FSlateApplication::Get().UnregisterVirtualWindow(Window);
		if(PreviousParent.IsValid())Slate->AssignParentWidget(PreviousParent);
		const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/InventoryControls");
		IFileManager::Get().MakeDirectory(*Directory, true);
		FImage Image; TArray64<uint8> Bytes;
		if(!FImageUtils::GetRenderTargetImage(Target,Image))return false;
		TArray64<FColor> Pixels;
		if(Image.Format!=ERawImageFormat::RGBA16F)return false;
		Pixels.Reserve(Image.GetNumPixels());
		for(const auto& Pixel:Image.AsRGBA16F())Pixels.Add(Pixel.GetFloats().ToFColorSRGB());
		return FImageUtils::CompressImage(Bytes,TEXT("PNG"),FImageView(Pixels.GetData(),Image.SizeX,Image.SizeY)) && FFileHelper::SaveArrayToFile(Bytes,*(Directory/Name));
	}

	bool Capture(const TSharedRef<SWidget>& Slate, const TCHAR* Name, FVector2D Size)
	{
		return Capture(Slate,Name,Size,0.f);
	}

	void Capture(UUserWidget& Widget, const TCHAR* Name, FVector2D Size)
	{
		Capture(Widget.TakeWidget(),Name,Size);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSharedPurchaseInventoryAppearanceTest, "PADO.UI.Inventory.SharedPurchaseAppearance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDSharedPurchaseInventoryAppearanceTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	const auto NPCClass = UPDNPCTradeWidget::LoadStationScreenClass();
	const auto InventoryClass = LoadClass<UPDInventoryScreenWidget>(nullptr, TEXT("/Game/PADO/UI/Inventory/WBP_InventoryScreen.WBP_InventoryScreen_C"));
	auto* Theme = const_cast<UPDUITheme*>(UPDUITheme::Get());
	auto* Selection = Theme->ChromeColors.Find(EPDUIChromeColor::SelectionOutline);
	if (!TestNotNull(TEXT("Station purchase WBP"), NPCClass) || !TestNotNull(TEXT("Inventory WBP"), InventoryClass) ||
		!TestNotNull(TEXT("Project theme owns the shared selection outline"), Selection)) return false;

	const auto VerifyScreens = [this, &Context, NPCClass, InventoryClass](const FLinearColor& Expected)
	{
		auto* NPC = CreateWidget<UPDNPCTradeWidget>(Context.Instance, NPCClass);
		NPC->ViewModel = NewObject<UPDTradeViewModel>(NPC);
		const auto NPCSlate = NPC->TakeWidget();
		FPDTradeSnapshot Snapshot;
		Snapshot.ShopId = TEXT("ThemeShop");
		Snapshot.Revision = 1;
		auto& Entry = Snapshot.Offers.AddDefaulted_GetRef();
		Entry.EntryId = TEXT("ThemeOffer");
		Entry.ItemId = TEXT("Item.Id.Ammo.Rifle.Basic");
		Entry.UnitPrice = 100;
		Entry.AvailableQuantity = 1;
		Entry.bAffordable = false;
		NPC->ViewModel->SetSnapshot(Snapshot);
		NPC->ShowTradeTab();
		auto* Grid = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(NPC, TEXT("OfferGrid")));
		auto* Offer = Grid ? Cast<UPDTradeItemButton>(Grid->GetChildAt(0)) : nullptr;
		if (!TestNotNull(TEXT("Purchase screen builds offer via its usual grid"), Offer)) return;
		Offer->SetIsSelected(true, false);
		auto* Edge = Cast<UImage>(Offer->GetWidgetFromName(TEXT("CatalogSelectedFill")));
		if (TestNotNull(TEXT("Station offer uses its WBP selection brush"), Edge))
		{
			const FLinearColor Actual = Edge->GetBrush().OutlineSettings.Color.GetSpecifiedColor();
			TestTrue(TEXT("Selected offer outline reads the shared value"), Actual.Equals(Expected.CopyWithNewOpacity(Actual.A)));
		}
		auto* Price = Cast<UCommonTextBlock>(Offer->GetWidgetFromName(TEXT("ItemPrice")));
		const auto* Lock = Offer->GetWidgetFromName(TEXT("LockBadge"));
		const auto* Icon = Offer->GetWidgetFromName(TEXT("ItemImage"));
		if (TestNotNull(TEXT("Offer price"), Price) && TestNotNull(TEXT("Offer lock"), Lock) && TestNotNull(TEXT("Offer icon"), Icon))
		{
			const float AvailableOpacity = Icon->GetRenderOpacity();
			TestTrue(TEXT("Insufficient credits use the common negative ink and warning mark"),
				Price->GetColorAndOpacity().GetSpecifiedColor().Equals(UPDUITheme::Resolve(Offer)->Negative)
				&& Price->GetText().ToString().Contains(TEXT("!")) && !Lock->IsVisible());
			FPDTradeItem Status = Entry;
			Status.bLocked = true;
			Offer->SetCatalogOffer(Status);
			TestTrue(TEXT("Lock takes precedence over the credits warning"), Lock->IsVisible() && Icon->GetRenderOpacity() < AvailableOpacity
				&& !Price->GetText().ToString().Contains(TEXT("!"))
				&& Price->GetColorAndOpacity().GetSpecifiedColor().Equals(FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::SecondaryText, FLinearColor::White, Offer)));
			Status.bLocked = false;
			Status.bAffordable = true;
			Offer->SetCatalogOffer(Status);
			TestTrue(TEXT("Available prices use the ordinary ink and full icon opacity"), !Lock->IsVisible()
				&& FMath::IsNearlyEqual(Icon->GetRenderOpacity(), AvailableOpacity) && !Price->GetText().ToString().Contains(TEXT("!"))
				&& Price->GetColorAndOpacity().GetSpecifiedColor().Equals(FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::Text, FLinearColor::White, Offer)));
		}

		auto* Inventory = CreateWidget<UPDInventoryScreenWidget>(Context.Instance, InventoryClass);
		const auto TileClass = PDInventoryUI::GetPresentation(Inventory).ItemClass.LoadSynchronous();
		if (!TestNotNull(TEXT("Inventory uses the configured item WBP"), TileClass)) return;
		auto* Tile = CreateWidget<UPDInventoryItemWidget>(Inventory, TileClass);
		Tile->SetSelected(true);
		auto* Border = Cast<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")));
		if (!TestNotNull(TEXT("Inventory uses its WBP item border"), Border)) return;
		TestTrue(TEXT("Selected inventory outline reads the same value"), Border->Background.OutlineSettings.Color.GetSpecifiedColor().Equals(Expected));

		auto* Property = FindFProperty<FStructProperty>(TileClass, TEXT("SelectionOutline"));
		if (!TestNotNull(TEXT("The item WBP exposes a local selection outline"), Property)) return;
		auto& Local = *Property->ContainerPtrToValuePtr<FPDUIChromeSelection>(Tile);
		Local.bOverrideColor = true;
		Local.Color = FLinearColor::Blue;
		Tile->SetSelected(false);
		Tile->SetSelected(true);
		TestTrue(TEXT("An explicit WBP override retains its own outline"), Border->Background.OutlineSettings.Color.GetSpecifiedColor().Equals(Local.Color));
	};
	VerifyScreens(*Selection);
	const TGuardValue<FLinearColor> ChangeSharedSelection(*Selection, FLinearColor::Green);
	const TGuardValue<FLinearColor> ChangeNegativeInk(Theme->Negative, FLinearColor::Red);
	VerifyScreens(FLinearColor::Green);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSharedSlotSurfaceTest, "PADO.UI.Inventory.SharedSlotSurface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDSharedSlotSurfaceTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	auto* Theme = const_cast<UPDUITheme*>(UPDUITheme::Get());
	auto* SlotColor = Theme->ChromeColors.Find(EPDUIChromeColor::Slot);
	const auto TileClass = LoadClass<UPDInventoryItemWidget>(nullptr,
		TEXT("/Game/PADO/UI/Inventory/WBP_InventoryItem.WBP_InventoryItem_C"));
	const auto MenuClass = LoadClass<UPDFrontEndWidget>(nullptr, TEXT("/Game/PADO/UI/FrontEnd/WBP_FrontEnd.WBP_FrontEnd_C"));
	const auto RaidClass = LoadClass<UPDRaidHUDWidget>(nullptr, TEXT("/Game/PADO/UI/Raid/WBP_RaidHUD.WBP_RaidHUD_C"));
	if (!TestNotNull(TEXT("The common theme has a Slot color"), SlotColor)
		|| !TestNotNull(TEXT("Inventory item WBP"), TileClass)
		|| !TestNotNull(TEXT("Front-end WBP"), MenuClass)
		|| !TestNotNull(TEXT("Raid HUD WBP"), RaidClass)) return false;

	const auto* TileTree = CastChecked<UWidgetBlueprintGeneratedClass>(TileClass)->GetWidgetTreeArchetype();
	const auto* Template = Cast<UBorder>(TileTree->FindWidget(TEXT("Border_Background")));
	if (!TestNotNull(TEXT("The WBP owns the original slot brush"), Template)) return false;
	const FSlateBrush Authored = Template->Background;
	const FLinearColor TestColor(.18f, .49f, .63f);
	const TGuardValue<FLinearColor> TemporarySlotColor(*SlotColor, TestColor);
	const auto CheckFill = [this, TestColor](const TCHAR* What, const FSlateBrush& Brush)
	{
		const FLinearColor Tint = Brush.TintColor.GetSpecifiedColor();
		TestTrue(What, Tint.Equals(TestColor.CopyWithNewOpacity(Tint.A)));
	};

	for (const TCHAR* PresentationPath : {
		TEXT("/Game/PADO/UI/Inventory/DA_InventoryPresentation"),
		TEXT("/Game/PADO/UI/NPC/DA_TradeInventoryPresentation"),
		TEXT("/Game/PADO/UI/NPC/DA_StationCatalogPresentation"),
		TEXT("/Game/PADO/UI/NPC/Crafting/DA_CraftPresentation") })
	{
		auto* Presentation = LoadObject<UPDInventoryPresentation>(nullptr, PresentationPath);
		if (!TestNotNull(PresentationPath, Presentation)) continue;
		auto* Tile = CreateWidget<UPDInventoryItemWidget>(Context.Instance, TileClass);
		Tile->InventoryPresentation = Presentation;
		const auto Slate = Tile->TakeWidget();
		Tile->SetSelected(true);
		Tile->SetSelected(false);
		auto* Border = Cast<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")));
		if (!TestNotNull(TEXT("The real tile retains Border_Background"), Border)) continue;
		CheckFill(PresentationPath, Border->Background);
		TestTrue(TEXT("The common fill leaves authored slot geometry and opacity intact"),
			Border->Background.ImageSize == Authored.ImageSize &&
			Border->Background.OutlineSettings == Authored.OutlineSettings &&
			Border->Background.TintColor.GetSpecifiedColor().A == Authored.TintColor.GetSpecifiedColor().A);
		Tile->SetContainerState(true, false, false);
		TestTrue(TEXT("Undiscovered loot still uses its original fill and status tint"),
			Border->Background.TintColor == Authored.TintColor && Border->GetBrushColor() == PDInventoryUI::GetUnrevealedItemColor(Tile));
	}

	auto* Menu = CreateWidget<UPDFrontEndWidget>(Context.Instance, MenuClass);
	const auto MenuSlate = Menu->TakeWidget();
	if (const auto* RoomName = Cast<UEditableTextBox>(Menu->GetWidgetFromName(TEXT("RoomName"))); TestNotNull(TEXT("Room name input"), RoomName))
		CheckFill(TEXT("The same Slot color reaches the front-end input"), RoomName->GetWidgetStyle().BackgroundImageNormal);

	auto* Raid = CreateWidget<UPDRaidHUDWidget>(Context.Instance, RaidClass);
	const auto RaidSlate = Raid->TakeWidget();
	const auto* Quick = Cast<UUserWidget>(Raid->GetWidgetFromName(TEXT("Quick_0")));
	const auto* Frame = Quick ? Cast<UBorder>(Quick->GetWidgetFromName(TEXT("Frame_Default"))) : nullptr;
	if (TestNotNull(TEXT("The raid quickslot retains the authored idle frame"), Frame))
		CheckFill(TEXT("The same Slot color reaches the raid HUD"), Frame->Background);

	auto* Property = FindFProperty<FEnumProperty>(TileClass, TEXT("BackgroundFill"));
	if (!TestNotNull(TEXT("Slot fill is editable on the WBP"), Property)) return false;
	auto* DefaultTile = TileClass->GetDefaultObject<UPDInventoryItemWidget>();
	auto& Role = *Property->ContainerPtrToValuePtr<EPDUIChromeColor>(DefaultTile);
	TestEqual(TEXT("The WBP selects the project Slot role"), Role, EPDUIChromeColor::Slot);
	const TGuardValue<EPDUIChromeColor> LocalOverride(Role, EPDUIChromeColor::None);
	auto* LocalTile = CreateWidget<UPDInventoryItemWidget>(Context.Instance, TileClass);
	const auto LocalSlate = LocalTile->TakeWidget();
	LocalTile->SetSelected(true);
	LocalTile->SetSelected(false);
	if (const auto* Border = Cast<UBorder>(LocalTile->GetWidgetFromName(TEXT("Border_Background"))); TestNotNull(TEXT("Local slot border"), Border))
		TestTrue(TEXT("A WBP may keep the designer brush by leaving the fill role unset"), Border->Background == Authored);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryStashControlsTest, "PADO.UI.Inventory.StashControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryStashControlsTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	auto Class = GetDefault<UPDInventoryUISettings>()->StashControlsClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Shared stash controls WBP is configured and loadable"), Class)) return false;
	auto* Controls = CreateWidget<UPDStashPageTabsWidget>(Context.Instance, Class);
	Controls->TakeWidget();
	Controls->SetSearchEnabled(true);
	auto* Input = CastChecked<UEditableTextBox>(Controls->GetWidgetFromName(TEXT("SearchBox")));
	auto* Sort = CastChecked<UPDButtonBase>(Controls->GetWidgetFromName(TEXT("SortButton")));
	TestTrue(TEXT("Real sort instance uses the shared mouse/navigation focus rule"), Sort->bAccentNavigationFocusOnly);
	const auto SearchStyle = Input->GetWidgetStyle();
	FString Query;
	int32 SortRequests = 0;
	Controls->OnSearchChanged.AddLambda([&](const FText& Text) { Query = Text.ToString(); });
	Controls->OnSortRequested.AddLambda([&]() { ++SortRequests; });
	Controls->SetSearchText(FText::FromString(TEXT("ammo")));
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestEqual(TEXT("Search change reaches the owning screen"), Query, FString(TEXT("ammo")));
	Sort->OnClicked().Broadcast();
	TestEqual(TEXT("Sort is forwarded once"), SortRequests, 1);
	TestNull(TEXT("There is no pagination row in the stash layout"), Controls->GetWidgetFromName(TEXT("PageRow")));
	TestNull(TEXT("There is no previous page hint"), Controls->GetWidgetFromName(TEXT("PreviousHint")));
	TestNull(TEXT("There is no next page hint"), Controls->GetWidgetFromName(TEXT("NextHint")));
	TestTrue(TEXT("Search font survives updates"), Input->GetWidgetStyle().TextStyle.Font == SearchStyle.TextStyle.Font);
	TestEqual(TEXT("Search color survives updates"), Input->GetWidgetStyle().ForegroundColor, SearchStyle.ForegroundColor);
	Controls->SetGridContent(NewObject<USizeBox>(Controls));
	PDInventoryControlsTests::Capture(*Controls, TEXT("StashControls.png"), FVector2D(520, 140));
	// The capture renderer's temporary window is gone; verify the row's authored state,
	// rather than Slate's inherited visibility for an unmounted test widget.
	TestEqual(TEXT("Search remains visible for the scrolling stash"), Controls->GetWidgetFromName(TEXT("SearchRow"))->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	Controls->SetSearchEnabled(false);
	TestEqual(TEXT("NPC use hides the search row"), Controls->GetWidgetFromName(TEXT("SearchRow"))->GetVisibility(), ESlateVisibility::Collapsed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDepartureInventoryTest, "PADO.UI.Inventory.DepartureReview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDDepartureInventoryTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	const auto Class = GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Inventory review uses the configured inventory screen"), Class)) return false;
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(Context.Instance, Class);
	const auto Slate = Screen->TakeWidget();
	const auto Find = [Screen](const TCHAR* Name) { return Screen->GetWidgetFromName(Name); };
	const auto* Header = Cast<UTextBlock>(Find(TEXT("InventoryTitle1080")));
	const auto* Panel = Find(TEXT("InventoryLoadoutPanel"));
	const auto* Bar = Find(TEXT("DepartureReviewBar"));
	const auto* Ready = Cast<UPDButtonBase>(Find(TEXT("DepartureReadyButton")));
	if (!TestTrue(TEXT("Inventory review widgets are authored"), Header && Panel && Bar && Ready)) return false;
	TestEqual(TEXT("The outer header titles the regular inventory"), Header->GetText().ToString(), FString(TEXT("인벤토리")));
	TestNull(TEXT("The inventory panel has no duplicate heading"), Find(TEXT("InventoryLoadoutTitle")));
	TestEqual(TEXT("Regular inventory has no review footer"), Bar->GetVisibility(), ESlateVisibility::Collapsed);
	Screen->ConfigureDepartureReview(FSimpleDelegate());
	Screen->SetDepartureReviewAction(FText::FromString(TEXT("준비")), true, FText::GetEmpty());
	TestEqual(TEXT("The departure heading says inventory review"), Header->GetText().ToString(), FString(TEXT("인벤토리 확인")));
	const auto Style = FPDUIChromeBindings::ResolveButton(*Ready, EPDUIChromeButton::StationPrimary);
	TestTrue(TEXT("Ready uses the shared primary action style"), Style && Ready->GetStyle() == Style.GetDefaultObject());
	if (!FApp::CanEverRender()) return true;
	for (const FVector2D Size : {FVector2D(1280, 720), FVector2D(1920, 1080)})
	{
		const FString Name = FString::Printf(TEXT("DepartureInventory-%dx%d.png"), int32(Size.X), int32(Size.Y));
		TestTrue(TEXT("Departure inventory captured"), PDInventoryControlsTests::Capture(Slate, *Name, Size));
		const auto& PanelGeometry = Panel->GetCachedGeometry();
		const auto& ButtonGeometry = Ready->GetCachedGeometry();
		const FVector2D PanelBottomRight = PanelGeometry.LocalToAbsolute(PanelGeometry.GetLocalSize());
		const FVector2D ButtonTopRight = ButtonGeometry.LocalToAbsolute(FVector2D(ButtonGeometry.GetLocalSize().X, 0));
		TestTrue(TEXT("The ready button is below the panel with a visible gap"), ButtonTopRight.Y - PanelBottomRight.Y >= 8.0);
		TestTrue(TEXT("The button and inventory panel align on the right"), FMath::IsNearlyEqual(ButtonTopRight.X, PanelBottomRight.X, 1.0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryQuantityDialogTest, "PADO.UI.Inventory.QuantityDialog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryQuantityDialogTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	auto Class = GetDefault<UPDInventoryUISettings>()->QuantityDialogClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Quantity WBP is configured and loadable"), Class)) return false;
	auto* Dialog = CreateWidget<UPDQuantityDialogWidget>(Context.Instance, Class);
	Dialog->TakeWidget();
	const auto* Panel = Cast<UBorder>(Dialog->GetWidgetFromName(TEXT("Border_Dialog")));
	if (TestNotNull(TEXT("Quantity dialog keeps its authored panel"), Panel))
	{
		const FLinearColor Fill = Panel->Background.TintColor.GetSpecifiedColor();
		const FLinearColor SharedFill = FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::LightPanel, FLinearColor::Transparent);
		TestTrue(TEXT("Quantity dialog reads the shared light surface"), Fill.Equals(SharedFill.CopyWithNewOpacity(Fill.A)));
	}
	auto* Input = CastChecked<UEditableTextBox>(Dialog->GetWidgetFromName(TEXT("Input_Quantity")));
	auto Button = [Dialog](const TCHAR* Name) { return CastChecked<UPDButtonBase>(Dialog->GetWidgetFromName(Name)); };
	int32 Quantity = 0;
	int32 Confirmations = 0;
	int32 Cancellations = 0;
	auto Setup = [&]() { Dialog->Setup(FText::FromString(TEXT("수량 선택")), FText::FromString(TEXT("탄약")), 2, 10, 4,
		[&](int32 Value) { Quantity = Value; ++Confirmations; }, [&]() { ++Cancellations; }); };
	Setup();
	Button(TEXT("Button_Increase"))->OnClicked().Broadcast();
	TestEqual(TEXT("Increase"), Input->GetText().ToString(), FString(TEXT("5")));
	Button(TEXT("Button_Decrease"))->OnClicked().Broadcast();
	TestEqual(TEXT("Decrease"), Input->GetText().ToString(), FString(TEXT("4")));
	Button(TEXT("Button_Max"))->OnClicked().Broadcast();
	TestEqual(TEXT("Maximum"), Input->GetText().ToString(), FString(TEXT("10")));
	TestFalse(TEXT("Increase is disabled at maximum"), Button(TEXT("Button_Increase"))->GetIsEnabled());
	TestFalse(TEXT("Max is disabled at maximum"), Button(TEXT("Button_Max"))->GetIsEnabled());
	Input->SetText(FText::FromString(TEXT("4x2")));
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestEqual(TEXT("Input filters non-digits"), Input->GetText().ToString(), FString(TEXT("42")));
	Input->SetText(FText::GetEmpty());
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestFalse(TEXT("Empty input disables confirmation outside sale mode too"), Button(TEXT("Button_Confirm"))->GetIsEnabled());
	Button(TEXT("Button_Confirm"))->OnClicked().Broadcast();
	TestEqual(TEXT("Empty input does not submit"), Confirmations, 0);
	Input->SetText(FText::FromString(TEXT("99")));
	Button(TEXT("Button_Confirm"))->OnClicked().Broadcast();
	Button(TEXT("Button_Confirm"))->OnClicked().Broadcast();
	TestEqual(TEXT("Confirmation clamps to the allowed maximum"), Quantity, 10);
	TestEqual(TEXT("Confirmation is delivered once"), Confirmations, 1);
	TestEqual(TEXT("Confirmation does not invoke cancellation"), Cancellations, 0);
	Setup();
	Dialog->Cancel();
	Dialog->Cancel();
	TestEqual(TEXT("Cancel does not submit"), Confirmations, 1);
	TestEqual(TEXT("Cancel is delivered once to the model owner"), Cancellations, 1);
	Setup();
	Input->SetText(FText::FromString(TEXT("7")));
	Input->OnTextCommitted.Broadcast(Input->GetText(), ETextCommit::OnEnter);
	TestEqual(TEXT("Enter confirms the current quantity"), Quantity, 7);
	TestEqual(TEXT("Enter produces one further confirmation"), Confirmations, 2);
	Setup();
	PDInventoryControlsTests::Capture(*Dialog, TEXT("QuantityDialog.png"), FVector2D(1280, 720));
	Dialog->Cancel();
	Setup();
	Input->SetText(FText::FromString(TEXT("0")));
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestFalse(TEXT("Decrease is disabled at the effective minimum"), Button(TEXT("Button_Decrease"))->GetIsEnabled());
	Button(TEXT("Button_Confirm"))->OnClicked().Broadcast();
	TestEqual(TEXT("Lower-bound confirmation is consistent"), Quantity, 2);
	Dialog->Setup(FText::GetEmpty(), FText::GetEmpty(), 1, MAX_int32, 1, [&](int32 Value) { Quantity = Value; });
	Input->SetText(FText::FromString(TEXT("99999999999999999999999999999999999999")));
	Button(TEXT("Button_Confirm"))->OnClicked().Broadcast();
	TestEqual(TEXT("Very large pasted input saturates without wrapping or losing the leading digit"), Quantity, MAX_int32);
	Dialog->Setup(FText::GetEmpty(), FText::GetEmpty(), 1, 0, 1, [&](int32) { ++Confirmations; });
	TestFalse(TEXT("An unavailable range cannot confirm a fabricated item"), Button(TEXT("Button_Confirm"))->GetIsEnabled());
	const int32 BeforeUnavailable = Confirmations;
	Input->OnTextCommitted.Broadcast(Input->GetText(), ETextCommit::OnEnter);
	TestEqual(TEXT("Unavailable range blocks Enter"), Confirmations, BeforeUnavailable);
	Dialog->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryTooltipContextTest, "PADO.UI.Inventory.Tooltip.SourceContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryTooltipContextTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	const auto Class = PDInventoryUI::GetPresentation(Context.Instance).TooltipClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Actual tooltip class"), Class)) return false;
	auto* Tooltip = CreateWidget<UPDItemTooltipWidget>(Context.Instance, Class);
	Tooltip->TakeWidget();
	const auto* Panel = Cast<UBorder>(Tooltip->GetWidgetFromName(TEXT("Border_Tooltip")));
	if (TestNotNull(TEXT("Tooltip keeps its authored panel"), Panel))
	{
		const FLinearColor Fill = Panel->Background.TintColor.GetSpecifiedColor();
		const FLinearColor SharedFill = FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::LightPanel, FLinearColor::Transparent);
		TestTrue(TEXT("Tooltip reads the shared light surface"), Fill.Equals(SharedFill.CopyWithNewOpacity(Fill.A)));
	}
	const auto* Heal = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Heal"));
	if (!TestNotNull(TEXT("Real consumable definition"), Heal)) return false;
	const auto Item = FPDItemInstance::MakeNew(Heal->ItemId, 5);
	const EPDInventoryLocation Locations[] = {EPDInventoryLocation::Inventory, EPDInventoryLocation::Equipment,
		EPDInventoryLocation::Stash, EPDInventoryLocation::LootContainer, EPDInventoryLocation::LootContainer, EPDInventoryLocation::SafePocket};
	const TCHAR* Sources[] = {TEXT("가방"), TEXT("장비창"), TEXT("개인 창고"), TEXT("외부 시체"), TEXT("외부 상자"), TEXT("안전 주머니")};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Locations); ++Index)
	{
		Tooltip->ConfigureForLocation(Item, Locations[Index], 1, FText::FromString(Sources[Index]));
		const auto Data = PDItemPresentation::MakeTooltipForLocation(Context.Instance, Item, Locations[Index], 1, nullptr, FText::FromString(Sources[Index]));
		const auto* Category = CastChecked<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("Text_Rarity")));
		const auto* Hint = CastChecked<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("TooltipHintLabel")));
		TestFalse(TEXT("Tooltip header does not name where the item sits"), Category->GetText().ToString().Contains(Sources[Index]));
		TestTrue(TEXT("Tooltip header keeps the item category"), Category->GetText().ToString().StartsWith(PDInventoryUI::GetText(TEXT("Tooltip.CategoryConsumable")).ToString()));
		TestTrue(TEXT("Footer is produced by the common context data"), Hint->GetText().EqualTo(Data.ContextHint));
		PDInventoryControlsTests::Capture(*Tooltip, *FString::Printf(TEXT("TooltipSource-%d.png"), Index), FVector2D(430, 480));
		if (Index >= 2 && Index <= 4)
		{
			TestFalse(TEXT("External consumables do not promise immediate use"), Hint->GetText().ToString().Contains(PDInventoryUI::GetText(TEXT("Action.Use")).ToString()));
			TestFalse(TEXT("External copies do not inherit a bag quickslot"), Data.Category.ToString().Contains(PDInventoryUI::GetQuickslotKeyText(1).ToString()));
		}
	}
	Tooltip->Configure(Item, INDEX_NONE, false);
	TestEqual(TEXT("Trade preview reuse removes inventory instructions"), Tooltip->GetWidgetFromName(TEXT("TooltipHint"))->GetVisibility(), ESlateVisibility::Collapsed);
	PDInventoryControlsTests::Capture(*Tooltip, TEXT("TooltipSource-Preview.png"), FVector2D(430, 480));

	// Ammo shows its category, name, stat bars, quantity and weight once: no location, caliber tag or summary repeat.
	const FGameplayTag AmmoId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Advanced"), false);
	if (TestTrue(TEXT("Real ammo item id"), AmmoId.IsValid()))
	{
		Tooltip->ConfigureForLocation(FPDItemInstance::MakeNew(AmmoId, 60), EPDInventoryLocation::Stash, INDEX_NONE);
		const auto Collapsed = [Tooltip](const TCHAR* Name)
		{
			const UWidget* Part = Tooltip->GetWidgetFromName(Name);
			return !Part || Part->GetVisibility() == ESlateVisibility::Collapsed;
		};
		TestEqual(TEXT("Ammo tooltip header names only the category"),
			CastChecked<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("Text_Rarity")))->GetText().ToString(),
			PDInventoryUI::GetText(TEXT("Tooltip.CategoryAmmo")).ToString());
		TestTrue(TEXT("Ammo tooltip does not repeat its caliber as a tag"), Collapsed(TEXT("Text_Tags")));
		TestTrue(TEXT("Ammo tooltip has no summary line beside its stat bars"), Collapsed(TEXT("Text_Desc")));
		PDInventoryControlsTests::Capture(*Tooltip, TEXT("TooltipAmmo.png"), FVector2D(430, 480));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryPreparedGridTest, "PADO.UI.Inventory.ViewData.ExistingWidgetRendering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryPreparedGridTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	const auto* Presentation = GetDefault<UPDInventoryUISettings>()->MainPresentation.LoadSynchronous();
	if (!TestNotNull(TEXT("Existing presentation loads"), Presentation)) return false;
	const auto Class = Presentation->GridClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Existing grid WBP loads"), Class)) return false;
	auto* Grid = CreateWidget<UPDInventorySlotGridWidget>(Context.Instance, Class);
	Grid->TakeWidget();
	Grid->SetColumnOverride(5);
	FPDItemContainerEntry Entry;
	Entry.SlotIndex = 83;
	Entry.Item.InstanceId = FGuid::NewGuid();
	Entry.Item.Quantity = 10;
	auto Data = PDInventoryViewData::MakeEntries({Entry}, EPDInventoryLocation::Stash, 0, 120);
	Grid->RefreshViewData(Data, 80.0f);
	auto* Items = CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items")));
	auto* Cells = CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Cells")));
	UPDInventoryItemWidget* Tile = nullptr;
	for (auto* Child : Items->GetAllChildren()) if (auto* Candidate = Cast<UPDInventoryItemWidget>(Child)) Tile = Candidate;
	if (!TestNotNull(TEXT("Prepared data reuses the existing item WBP"), Tile)) return false;
	TestEqual(TEXT("The grid has all stash slots"), Cells->GetChildrenCount(), 120);
	TestEqual(TEXT("Tile keeps its actual source slot"), Tile->GetSlotIndex(), 83);
	TestEqual(TEXT("The tile displays the actual stack quantity"), Tile->GetItem().Quantity, 10);
	TestEqual(TEXT("The tile uses its position in the full stash"), CastChecked<UCanvasPanelSlot>(Tile->Slot)->GetPosition(), FVector2D(240, 1280));
	Data.bFiltered = true;
	Data.FirstSlot = 0;
	Data.SlotCount = 1;
	Data.Items[0].DisplayIndex = 0;
	Grid->RefreshViewData(Data, 80.0f);
	TestTrue(TEXT("Prepared search state reaches the existing grid"), Grid->IsFilteredView());
	PDInventoryControlsTests::Capture(*Grid, TEXT("PreparedGrid.png"), FVector2D(400, 80));
	const auto& Geometry = Grid->GetCachedGeometry();
	TestEqual(TEXT("Picking the first search result returns the real slot"), Grid->GetSlotAtScreenPosition(Geometry.LocalToAbsolute(FVector2D(20, 20))), 83);
	TestEqual(TEXT("Empty search cells are not source slots"), Grid->GetSlotAtScreenPosition(Geometry.LocalToAbsolute(FVector2D(100, 20))), INDEX_NONE);
	TestEqual(TEXT("Preparing and rendering never changes the source snapshot"), Data.Items[0].SourceItem.Quantity, 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventorySaleDialogTest, "PADO.UI.Inventory.SaleConfirmation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventorySaleDialogTest::RunTest(const FString&)
{
	PDInventoryControlsTests::FContext Context;
	const auto Class = GetDefault<UPDInventoryUISettings>()->QuantityDialogClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Sale reuses the configured quantity WBP"), Class)) return false;
	auto* Dialog = CreateWidget<UPDQuantityDialogWidget>(Context.Instance, Class);
	Dialog->TakeWidget();
	auto* Input = CastChecked<UEditableTextBox>(Dialog->GetWidgetFromName(TEXT("Input_Quantity")));
	auto* Body = CastChecked<UTextBlock>(Dialog->GetWidgetFromName(TEXT("Text_Body")));
	auto* Confirm = CastChecked<UPDButtonBase>(Dialog->GetWidgetFromName(TEXT("Button_Confirm")));
	int32 Submitted = 0;
	Dialog->Setup(FText::FromString(TEXT("판매")), FText::FromString(TEXT("탄약")), 1, 20, 20,
		[&Submitted](const int32 Quantity) { Submitted = Quantity; });
	Dialog->SetSaleUnitPrice(300);
	Dialog->SetSaleUnitPrice(MAX_int64);
	TestFalse(TEXT("Overflowing sale preview cannot be confirmed"), Confirm->GetIsEnabled());
	Dialog->SetSaleUnitPrice(300);
	TestTrue(TEXT("Initial total includes the full stack"), Body->GetText().ToString().Contains(FText::AsNumber(6000).ToString()));
	Input->SetText(FText::FromString(TEXT("3")));
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestTrue(TEXT("Changing quantity updates the displayed sale total"), Body->GetText().ToString().Contains(FText::AsNumber(900).ToString()));
	Input->SetText(FText::GetEmpty()); Input->OnTextChanged.Broadcast(Input->GetText());
	TestFalse(TEXT("Empty sale quantity disables confirmation"), Confirm->GetIsEnabled());
	Confirm->OnClicked().Broadcast();
	TestEqual(TEXT("Invalid input cannot submit"), Submitted, 0);
	Dialog->Cancel();
	TestEqual(TEXT("Cancel never sells"), Submitted, 0);
	int32 EscCancellations = 0;
	Dialog->Setup(FText::FromString(TEXT("판매")), FText::FromString(TEXT("탄약")), 1, 20, 3,
		[&Submitted](const int32 Quantity) { Submitted = Quantity; }, [&EscCancellations] { ++EscCancellations; });
	Dialog->SetSaleUnitPrice(300);
	const FReply Back = Dialog->TakeWidget()->OnPreviewKeyDown(FGeometry(), FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
	TestTrue(TEXT("Escape is consumed before the editable input can revert it"), Back.IsEventHandled());
	TestEqual(TEXT("Escape cancels the sale once"), EscCancellations, 1);
	TestEqual(TEXT("Escape never confirms a sale"), Submitted, 0);
	Dialog->Setup(FText::FromString(TEXT("나누기")), FText::FromString(TEXT("탄약")), 1, 20, 5,
		[&Submitted](const int32 Quantity) { Submitted = Quantity; });
	TestTrue(TEXT("A reused generic prompt re-enables its confirm button"), Confirm->GetIsEnabled());
	TestFalse(TEXT("Reused split prompt has no stale sale total"), Body->GetText().ToString().Contains(TEXT("판매 금액")));
	Confirm->OnClicked().Broadcast();
	TestEqual(TEXT("Reused prompt preserves the existing quantity callback"), Submitted, 5);
	const auto* Label = CastChecked<UTextBlock>(Confirm->GetWidgetFromName(TEXT("Text_Label")));
	const auto AuthoredFont = Confirm->GetStyle()->NormalTextStyle.GetDefaultObject()->Font;
	const auto PanelBrush = CastChecked<UBorder>(Dialog->GetWidgetFromName(TEXT("Border_Dialog")))->Background;
	const auto InputStyle = Input->GetWidgetStyle();
	Dialog->Setup(FText::FromString(TEXT("아이템 판매")), FText::FromString(TEXT("경량 조끼")), 1, 1, 1,
		[&Submitted](const int32 Quantity) { Submitted = Quantity; });
	Dialog->SetSaleUnitPrice(140);
	TestEqual(TEXT("Singleton sale hides the quantity input"), Input->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Singleton sale collapses the entire quantity row"), Dialog->GetWidgetFromName(TEXT("HorizontalBox_Input"))->GetVisibility(), ESlateVisibility::Collapsed);
	TestTrue(TEXT("Singleton sale remains an explicit confirmation"), Confirm->GetIsEnabled());
	TestTrue(TEXT("Sale price updates keep the dialog action's own font"), Label->GetFont() == AuthoredFont);
	PDInventoryControlsTests::Capture(*Dialog, TEXT("SaleConfirmation.png"), FVector2D(1280, 720));
	Input->SetText(FText::GetEmpty()); Input->OnTextChanged.Broadcast(Input->GetText());
	TestTrue(TEXT("Disabled sale action keeps its authored font"), Label->GetFont() == AuthoredFont);
	PDInventoryControlsTests::Capture(*Dialog, TEXT("SaleDisabled.png"), FVector2D(1280, 720));
	static_cast<UWidget*>(Dialog)->ReleaseSlateResources(true); Dialog->TakeWidget();
	Dialog->Setup(FText::FromString(TEXT("아이템 판매")), FText::FromString(TEXT("경량 조끼")), 1, 1, 1,
		[&Submitted](const int32 Quantity) { Submitted = Quantity; });
	Dialog->SetSaleUnitPrice(140);
	TestTrue(TEXT("Reentry preserves the authored dialog contour"), CastChecked<UBorder>(Dialog->GetWidgetFromName(TEXT("Border_Dialog")))->Background == PanelBrush);
	TestTrue(TEXT("Reentry preserves the editable input appearance"), Input->GetWidgetStyle().BackgroundImageNormal == InputStyle.BackgroundImageNormal);
	TestTrue(TEXT("Reentry and price updates preserve the compact action font"), Label->GetFont() == AuthoredFont);
	Dialog->Cancel();
	return true;
}

#endif
