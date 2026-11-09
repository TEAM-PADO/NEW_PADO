// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/Inventory/PDQuantityDialogWidget.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "Slate/WidgetRenderer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Misc/App.h"
#include "Input/Events.h"
#include "Widgets/Layout/SBox.h"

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

	void Capture(UUserWidget& Widget, const TCHAR* Name, FVector2D Size)
	{
		if (!FApp::CanEverRender()) return;
		FWidgetRenderer Renderer(true, false);
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Widget.TakeWidget(), Size);
		FBufferArchive Bytes;
		const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/InventoryControls");
		IFileManager::Get().MakeDirectory(*Directory, true);
		if (Target && FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
			FFileHelper::SaveArrayToFile(Bytes, *(Directory / Name));
	}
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
	Controls->SetPages(4, 2);
	Controls->SetKeyHints(EKeys::Q, EKeys::E);
	auto* Input = CastChecked<UEditableTextBox>(Controls->GetWidgetFromName(TEXT("SearchBox")));
	auto* Sort = CastChecked<UPDButtonBase>(Controls->GetWidgetFromName(TEXT("SortButton")));
	auto* Row = CastChecked<UHorizontalBox>(Controls->GetWidgetFromName(TEXT("TabRow")));
	auto* Template = Cast<UPDStashPageTabButton>(Controls->GetWidgetFromName(TEXT("TabTemplate")));
	if (!TestNotNull(TEXT("Dynamic pages preserve the authored template"), Template)) return false;
	const auto Font = CastChecked<UTextBlock>(Template->GetContent())->GetFont();
	const auto SearchStyle = Input->GetWidgetStyle();
	FString Query;
	int32 SortRequests = 0;
	int32 ChosenPage = INDEX_NONE;
	Controls->OnSearchChanged.AddLambda([&](const FText& Text) { Query = Text.ToString(); });
	Controls->OnSortRequested.AddLambda([&]() { ++SortRequests; });
	Controls->OnPageChosen.AddLambda([&](int32 Page) { ChosenPage = Page; });
	Controls->SetSearchText(FText::FromString(TEXT("ammo")));
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestEqual(TEXT("Search change reaches the owning screen"), Query, FString(TEXT("ammo")));
	Sort->OnClicked().Broadcast();
	TestEqual(TEXT("Sort is forwarded once"), SortRequests, 1);
	TestEqual(TEXT("No numbered page buttons are generated"), Row->GetChildrenCount(), 1);
	TestEqual(TEXT("Legacy page requests remain one continuous surface"), Controls->GetPageCountShown(), 1);
	TestEqual(TEXT("Page selection stays at zero"), Controls->GetSelectedPage(), 0);
	TestEqual(TEXT("Page row is always collapsed"), Controls->GetWidgetFromName(TEXT("PageRow"))->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Q hint is collapsed"), Controls->GetWidgetFromName(TEXT("PreviousHint"))->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("E hint is collapsed"), Controls->GetWidgetFromName(TEXT("NextHint"))->GetVisibility(), ESlateVisibility::Collapsed);
	TestTrue(TEXT("Search font survives updates"), Input->GetWidgetStyle().TextStyle.Font == SearchStyle.TextStyle.Font);
	TestEqual(TEXT("Search color survives updates"), Input->GetWidgetStyle().ForegroundColor, SearchStyle.ForegroundColor);
	Controls->SetGridContent(NewObject<USizeBox>(Controls));
	PDInventoryControlsTests::Capture(*Controls, TEXT("StashControls.png"), FVector2D(520, 140));
	Controls->SetPages(1, 0);
	TestEqual(TEXT("Single-page controls hide only the page row"), Controls->GetWidgetFromName(TEXT("PageRow"))->GetVisibility(), ESlateVisibility::Collapsed);
	// The capture renderer's temporary window is gone; verify the row's authored state,
	// rather than Slate's inherited visibility for an unmounted test widget.
	TestEqual(TEXT("Search remains visible for a one-page stash"), Controls->GetWidgetFromName(TEXT("SearchRow"))->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	Controls->SetSearchEnabled(false);
	TestEqual(TEXT("NPC use hides the search row"), Controls->GetWidgetFromName(TEXT("SearchRow"))->GetVisibility(), ESlateVisibility::Collapsed);
	Controls->SetPages(3, 0);
	TestEqual(TEXT("Capacity changes never add pagination"), Row->GetChildrenCount(), 1);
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
	Input->SetText(FText::FromString(TEXT("4x2")));
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestEqual(TEXT("Input filters non-digits"), Input->GetText().ToString(), FString(TEXT("42")));
	Input->SetText(FText::GetEmpty());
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
	const TMap<int32, int32> Reserved = {{83, 3}};
	auto Data = PDInventoryViewData::MakeEntries({Entry}, EPDInventoryLocation::Stash, 80, 40, &Reserved);
	Grid->RefreshViewData(Data, 80.0f);
	auto* Items = CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items")));
	auto* Cells = CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Cells")));
	UPDInventoryItemWidget* Tile = nullptr;
	for (auto* Child : Items->GetAllChildren()) if (auto* Candidate = Cast<UPDInventoryItemWidget>(Child)) Tile = Candidate;
	if (!TestNotNull(TEXT("Prepared data reuses the existing item WBP"), Tile)) return false;
	TestEqual(TEXT("Page capacity is preserved"), Cells->GetChildrenCount(), 40);
	TestEqual(TEXT("Tile keeps its actual source slot"), Tile->GetSlotIndex(), 83);
	TestEqual(TEXT("Only the displayed quantity is reduced"), Tile->GetItem().Quantity, 7);
	TestEqual(TEXT("Page-relative position uses the existing cell pitch"), CastChecked<UCanvasPanelSlot>(Tile->Slot)->GetPosition(), FVector2D(240, 0));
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
	return true;
}

#endif
