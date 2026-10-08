#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/Common/PDUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Components/UniformGridPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "Components/WidgetSwitcher.h"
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
	const auto SlateWidget = Screen->TakeWidget();
	TestNotNull(TEXT("Native screen composition exists for WBP child"), Screen->GetRootWidget());
	const auto* Window = Cast<UBorder>(Screen->WidgetTree->FindWidget(TEXT("Border_Window")));
	if (TestNotNull(TEXT("Theme window exists"), Window))
	{
		TestTrue(TEXT("Theme color is not multiplied twice"), Window->GetBrushColor().Equals(FLinearColor::White));
		const auto* Theme = UPDUITheme::Resolve(Screen);
		AddInfo(FString::Printf(TEXT("Resolved theme: %s, panel RGB %.4f %.4f %.4f"),
			*Theme->GetPathName(), Theme->Panel.R, Theme->Panel.G, Theme->Panel.B));
	}
	auto* VM = NewObject<UPDTradeViewModel>();
	VM->AddToRoot();
	VM->OnNativeRequest.AddLambda([](const FPDTradeRequest&) {});
	Screen->ViewModel = VM;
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
	Screen->WidgetTree->GetAllWidgets(Widgets);
	int32 TileCount = 0;
	for (auto* Child : Widgets) if (Cast<UPDTradeItemButton>(Child)) ++TileCount;
	TestEqual(TEXT("18 offers, 18 owned stacks and 9 sale slots composed"), TileCount, 45);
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
	VM->SetMode(EPDTradeMode::Sell);
	for (int32 Index = 0; Index < 3; ++Index) Screen->RegisterSale(State.SellableStacks[Index].EntryId, Index + 1);
	Screen->ShowTradeTab();
	TestEqual(TEXT("UI registers three distinct owned stacks"), VM->SellLines.Num(), 3);
	Widgets.Reset();
	Screen->WidgetTree->GetAllWidgets(Widgets);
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
	const auto CheckLayout = [this, Screen]
	{
		const auto* Columns = Cast<UHorizontalBox>(Screen->WidgetTree->FindWidget(TEXT("TradeColumns")));
		if (!TestNotNull(TEXT("Trade columns exist"), Columns)) return;
		const float Width = Columns->GetChildAt(0)->GetCachedGeometry().GetLocalSize().X;
		for (int32 Index = 1; Index < 3; ++Index)
		{
			TestTrue(TEXT("All three columns have equal content width"),
				FMath::IsNearlyEqual(Width, Columns->GetChildAt(Index)->GetCachedGeometry().GetLocalSize().X, 1.f));
		}
		const auto& Middle = Columns->GetChildAt(1)->GetCachedGeometry();
		const auto& Whole = Columns->GetCachedGeometry();
		TestTrue(TEXT("Trade column centered in the window"), FMath::IsNearlyEqual(
			Middle.LocalToAbsolute(Middle.GetLocalSize() * .5f).X, Whole.LocalToAbsolute(Whole.GetLocalSize() * .5f).X, 1.f));
		const auto* Quantity = Screen->WidgetTree->FindWidget(TEXT("TradeQuantityRow"));
		const auto* Remove = Screen->WidgetTree->FindWidget(TEXT("SaleRemoveRow"));
		if (TestNotNull(TEXT("Removal row exists"), Remove) && TestNotNull(TEXT("Quantity row exists"), Quantity))
		{
			const auto& RemoveGeometry = Remove->GetCachedGeometry();
			TestTrue(TEXT("Removal remains above quantity without scrolling"),
				RemoveGeometry.LocalToAbsolute(RemoveGeometry.GetLocalSize()).Y <= Quantity->GetCachedGeometry().GetAbsolutePosition().Y + 1.f);
		}
		int32 Scrolls = 0;
		for (const UObject* Outer = Remove ? Remove->GetParent() : nullptr; Outer; )
		{
			const auto* Parent = Cast<UWidget>(Outer);
			if (Cast<UScrollBox>(Parent)) ++Scrolls;
			Outer = Parent ? Parent->GetParent() : nullptr;
		}
		TestEqual(TEXT("Removal button is not inside a scrolling container"), Scrolls, 0);
	};
	CheckLayout();
	Capture(TEXT("Sell-720p.png"), FVector2D(1280, 720));
	CheckLayout();
	VM->ClearShop();
	VM->SetMode(EPDTradeMode::Sell);
	Screen->ShowTradeTab();
	Capture(TEXT("Sell-Empty.png"));
	CheckLayout();
	Screen->ShowQuestTab();
	Widgets.Reset();
	Screen->WidgetTree->GetAllWidgets(Widgets);
	bool bQuestShown = false;
	for (auto* Child : Widgets)
	{
		if (const auto* Switcher = Cast<UWidgetSwitcher>(Child))
		{
			if (Switcher->GetChildrenCount() == 2 && Cast<UHorizontalBox>(Switcher->GetChildAt(0)))
				bQuestShown = Switcher->GetActiveWidgetIndex() == 1;
		}
	}
	TestTrue(TEXT("Quest tab switches to integration host"), bQuestShown);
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
