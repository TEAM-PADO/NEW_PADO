// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Components/CanvasPanel.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/EditableTextBox.h"
#include "Components/Button.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/Inventory/PDEquipmentPanelWidget.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryContainerPanelWidget.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventorySectionWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventorySectionsTest, "PADO.UI.Inventory.SectionsAndRender",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventorySectionsTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* State = Body->GetPlayerState<APDPlayerState>();
	auto* Inventory = State->GetInventoryComponent();
	auto* Controller = World->SpawnActor<APlayerController>();
	auto* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	LocalPlayer->PlayerController = Controller;
	Controller->Player = LocalPlayer;
	Controller->PlayerState = State;
	Controller->SetPawn(Body);
	auto* Commands = NewObject<UPDInventoryCommandComponent>(Controller);
	Commands->RegisterComponent();
	auto* StashOwner = World->SpawnActor<AActor>();
	auto* Access = NewObject<UPDStashAccessComponent>(StashOwner);
	Access->RegisterComponent();
	Access->SetOpenWithInventory(true);
	TestTrue(TEXT("Actual stash access opens"), Commands->ServerOpenStash(Access));
	const auto* Settings = GetDefault<UPDInventoryUISettings>();
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(Controller, Settings->InventoryScreenClass.LoadSynchronous());
	if (!TestNotNull(TEXT("Configured inventory screen loads"), Screen)) return false;
	Screen->AddToRoot();
	Screen->Inventory = Inventory;
	Screen->Commands = Commands;
	FString Error;
	FPDPersonalItemSnapshot Snapshot;
	const auto Add = [this](TArray<FPDItemContainerEntry>& Entries, int32 Slot, const TCHAR* Path)
	{
		auto* Definition = LoadObject<UPDItemDefinition>(nullptr, Path);
		if (!TestNotNull(TEXT("Actual item definition loads"), Definition)) return;
		auto& Entry = Entries.AddDefaulted_GetRef();
		Entry.SlotIndex = Slot;
		Entry.Item = FPDItemInstance::MakeNew(Definition->ItemId, 1);
	};
	Add(Snapshot.Equipment, 2, TEXT("/Game/PADO/Item/Definition/Equipment/DA_Item_Helmet_Basic"));
	Add(Snapshot.Equipment, UPDInventoryComponent::BackpackSlot, TEXT("/Game/PADO/Item/Definition/Equipment/DA_Item_Backpack_Basic"));
	Add(Snapshot.Equipment, UPDInventoryComponent::BodyArmorSlot, TEXT("/Game/PADO/Item/Definition/Equipment/DA_Item_Vest_Basic"));
	Add(Snapshot.Equipment, 0, TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle"));
	Add(Snapshot.Equipment, 1, TEXT("/Game/PADO/Item/Definition/DA_Item_Pistol"));
	TestTrue(TEXT("Real equipment restores"), Inventory->ServerApplySnapshot(Snapshot, Error));
	Add(Snapshot.Inventory, 0, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Heal"));
	Add(Snapshot.Inventory, Inventory->GetStorageFirstSlot(UPDInventoryComponent::BackpackSlot), TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Rifle_Basic"));
	Add(Snapshot.Inventory, Inventory->GetStorageFirstSlot(UPDInventoryComponent::BodyArmorSlot), TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Grenade"));
	Add(Snapshot.Stash, 0, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Medkit"));
	Add(Snapshot.Stash, 100, TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Rifle_Basic"));
	Add(Snapshot.Stash, 199, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Medkit"));
	TestTrue(TEXT("Cargo restores to three distinct storage ranges"), Inventory->ServerApplySnapshot(Snapshot, Error));
	if (!Error.IsEmpty()) AddInfo(Error);

	const auto Tiles = [](UPDInventorySlotGridWidget* Grid)
	{
		TArray<UPDInventoryItemWidget*> Result;
		if (!Grid) return Result;
		if (auto* Canvas = Cast<UCanvasPanel>(Grid->WidgetTree->FindWidget(TEXT("Canvas_Items"))))
			for (auto* Child : Canvas->GetAllChildren())
				if (auto* Tile = Cast<UPDInventoryItemWidget>(Child)) Result.Add(Tile);
		return Result;
	};
	const auto CheckSections = [this, Screen, Inventory, &Tiles]()
	{
		Screen->RefreshAll();
		const int32 Storages[] = { INDEX_NONE, UPDInventoryComponent::BackpackSlot, UPDInventoryComponent::BodyArmorSlot };
		for (const int32 Storage : Storages)
		{
			auto* Grid = Storage == INDEX_NONE ? Screen->BagGrid.Get() : Storage == UPDInventoryComponent::BackpackSlot ? Screen->BackpackGrid.Get() : Screen->BodyArmorGrid.Get();
			const auto Items = Tiles(Grid);
			TestEqual(TEXT("Each section draws only its own cargo"), Items.Num(), 1);
			if (Items.Num() == 1)
			{
				TestEqual(TEXT("Tiles retain actual server slot numbers"), Items[0]->GetSlotIndex(), Storage == INDEX_NONE ? 0 : Inventory->GetStorageFirstSlot(Storage));
				auto* Drag = Screen->BeginDrag(Items[0]->GetItem(), Items[0]->GetSlotIndex(), false);
				if (TestNotNull(TEXT("Each separated grid can begin a drag"), Drag))
					TestEqual(TEXT("Drag retains actual source slot"), Drag->SourceSlot, Items[0]->GetSlotIndex());
			}
		}
	};
	CheckSections();
	TestTrue(TEXT("Research capacity is applied by the existing API"), Inventory->ServerSetBaseCapacityBonus(TEXT("UISectionTest"), 8, 0));
	CheckSections();

	Screen->RefreshStashPanel();
	const auto* StashCells = Cast<UCanvasPanel>(Screen->ExternalGrid->WidgetTree->FindWidget(TEXT("Canvas_Cells")));
	TestEqual(TEXT("All 200 stash cells are displayed on one page"), StashCells->GetChildrenCount(), 200);
	TestEqual(TEXT("Items across the whole stash are displayed together"), Tiles(Screen->ExternalGrid).Num(), 3);
	TestEqual(TEXT("The scroll box contains only the item grid"), Screen->ExternalItemsScroll->GetChildrenCount(), 1);
	TestTrue(TEXT("Grid is the scrolling child"), Screen->ExternalItemsScroll->GetChildAt(0) == Screen->ExternalGrid);
	TSharedRef<SWidget> Slate = Screen->TakeWidget();
	// Review actual UMG against the existing station capture, without changing game assets.
	const FString BackgroundPath = FPaths::ProjectDir() / TEXT("Docs/UI/참고/사용자_임시정거장.png");
	UTexture2D* Background = FPaths::FileExists(BackgroundPath) ? FImageUtils::ImportFileAsTexture2D(BackgroundPath) : nullptr;
	FSlateBrush BackgroundBrush;
	if (Background)
	{
		Background->AddToRoot();
		BackgroundBrush.SetResourceObject(Background);
		BackgroundBrush.ImageSize = FVector2D(Background->GetSizeX(), Background->GetSizeY());
		Slate = SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SScaleBox).Stretch(EStretch::ScaleToFill)[SNew(SImage).Image(&BackgroundBrush)]]
			+ SOverlay::Slot()[Slate];
	}
	auto* Equipment = Screen->Widget_EquipmentPanel.Get();
	if (TestNotNull(TEXT("Equipment column exists"), Equipment))
	{
		const TCHAR* Names[] = {TEXT("Slot_Headwear"),TEXT("Slot_Backpack"),TEXT("Slot_UpperBody"),TEXT("Slot_PrimaryWeapon"),TEXT("Slot_SecondaryWeapon")};
		const int32 Expected[] = { 2, 4, 3, 0, 1 };
		TestNotNull(TEXT("Protected pocket is hosted separately inside equipment"), Equipment->GetWidgetFromName(TEXT("EquipmentSafePocketHost")));
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
		{
			auto* Gear = Cast<UPDEquipmentSlotWidget>(Equipment->GetWidgetFromName(Names[Index]));
			if (!TestNotNull(TEXT("Equipment entry is a slot"), Gear)) continue;
			TestEqual(TEXT("Helmet, backpack, vest, then weapons"), Gear->GetEquipmentSlot(), Expected[Index]);
			auto* Size = Cast<USizeBox>(Gear->WidgetTree->FindWidget(TEXT("EquipmentSlotSize")));
			if (!TestNotNull(TEXT("Equipment size control exists"), Size)) continue;
			TestEqual(TEXT("Equipment and inventory have equal height"), Size->GetHeightOverride(), PDInventoryUI::GetSlotPaintSize(Settings->CellSize));
			TestEqual(TEXT("Every equipment slot matches inventory width"), Size->GetWidthOverride(), PDInventoryUI::GetSlotPaintSize(Settings->CellSize));
		}
	}
	if (FApp::CanEverRender())
	{
		FWidgetRenderer Renderer(false);
		for (const FVector2D Size : { FVector2D(1600,900), FVector2D(1280,720), FVector2D(1024,768) })
		{
			Screen->ExternalItemsScroll->SetScrollOffset(0);
			// ScaleBox는 변경된 영역을 그린 다음 프리패스에서 배율을 확정한다.
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				++GFrameCounter;
				Screen->InvalidateLayoutAndVolatility();
				Screen->ForceLayoutPrepass();
				Renderer.DrawWidget(Slate, Size);
			}
			++GFrameCounter;
			auto* Target = Renderer.DrawWidget(Slate, Size);
			if (!TestNotNull(TEXT("Inventory renders"), Target)) break;
			FImage RenderImage;
			TestTrue(TEXT("Render can be read"), FImageUtils::GetRenderTargetImage(Target, RenderImage));
			// Preserve the render target's gamma metadata; PNG export performs the conversion.
			TArray64<uint8> Bytes;
			TestTrue(TEXT("Render exports"), FImageUtils::CompressImage(Bytes, TEXT("PNG"), RenderImage));
			const auto Path = FPaths::ProjectSavedDir() / TEXT("InventorySeparation") / FString::Printf(TEXT("Inventory_%dx%d.png"), int32(Size.X), int32(Size.Y));
			TestTrue(TEXT("Render saved"), FFileHelper::SaveArrayToFile(Bytes, *Path));
			const FGeometry& TitleGeometry = Screen->InventoryTitle->GetCachedGeometry();
			const FGeometry& FooterGeometry = Screen->InventoryFooter->GetCachedGeometry();
			TestTrue(TEXT("Title stays inside the resized screen"), TitleGeometry.GetAbsolutePosition().X >= 0 && TitleGeometry.GetAbsolutePosition().Y >= 0);
			const FVector2D FooterEnd = FooterGeometry.LocalToAbsolute(FooterGeometry.GetLocalSize());
			TestTrue(TEXT("Footer stays inside the resized screen"), FooterEnd.X <= Size.X + 1 && FooterEnd.Y <= Size.Y + 1);
			for (auto* Grid : {Screen->BagGrid.Get(), Screen->BackpackGrid.Get(), Screen->BodyArmorGrid.Get()})
			{
				const auto Items = Tiles(Grid);
				if (Items.Num() == 1)
					TestEqual(TEXT("Scaled grid hit test uses actual storage slot"), Grid->GetSlotAtScreenPosition(Grid->GetCachedGeometry().LocalToAbsolute(FVector2D(10,10))), Items[0]->GetSlotIndex());
			}
			const auto HeaderPosition = Screen->Widget_ExternalInventory->GetWidgetFromName(TEXT("Text_PanelTitle"))->GetCachedGeometry().GetAbsolutePosition();
			const auto CountPosition = Screen->ExternalSection->GetWidgetFromName(TEXT("Text_SectionName"))->GetCachedGeometry().GetAbsolutePosition();
			const auto SearchPosition = Screen->StashSearchRow->GetCachedGeometry().GetAbsolutePosition();
			const auto SortPosition = Screen->StashSortButton->GetCachedGeometry().GetAbsolutePosition();
			const auto GridPosition = Screen->ExternalGrid->GetCachedGeometry().GetAbsolutePosition();
			Screen->ExternalItemsScroll->SetScrollOffset(Screen->ExternalItemsScroll->GetScrollOffsetOfEnd());
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				++GFrameCounter;
				Renderer.DrawWidget(Slate, Size);
			}
			TestEqual(TEXT("Stash title stays fixed while scrolling"), Screen->Widget_ExternalInventory->GetWidgetFromName(TEXT("Text_PanelTitle"))->GetCachedGeometry().GetAbsolutePosition(), HeaderPosition);
			TestEqual(TEXT("Stash capacity stays fixed while scrolling"), Screen->ExternalSection->GetWidgetFromName(TEXT("Text_SectionName"))->GetCachedGeometry().GetAbsolutePosition(), CountPosition);
			TestEqual(TEXT("Search stays fixed while scrolling"), Screen->StashSearchRow->GetCachedGeometry().GetAbsolutePosition(), SearchPosition);
			TestEqual(TEXT("Sort stays fixed while scrolling"), Screen->StashSortButton->GetCachedGeometry().GetAbsolutePosition(), SortPosition);
			TestTrue(TEXT("Only the item grid moves"), Screen->ExternalGrid->GetCachedGeometry().GetAbsolutePosition().Y < GridPosition.Y);
			const int32 Columns = Screen->ExternalGrid->GetColumns();
			const FVector2D LastCellPoint = Screen->ExternalGrid->GetCachedGeometry().LocalToAbsolute(FVector2D((199 % Columns) * Settings->CellSize + 10, (199 / Columns) * Settings->CellSize + 10));
			const FVector2D LastCellLocal = Screen->ExternalItemsScroll->GetCachedGeometry().AbsoluteToLocal(LastCellPoint);
			TestTrue(TEXT("Last stash cell is visible after scrolling to the bottom"), LastCellLocal.Y >= 0 && LastCellLocal.Y < Screen->ExternalItemsScroll->GetCachedGeometry().GetLocalSize().Y);
			TestEqual(TEXT("Last stash cell retains the actual slot index"), Screen->ExternalGrid->GetSlotAtScreenPosition(LastCellPoint), 199);
			++GFrameCounter;
			auto* BottomTarget = Renderer.DrawWidget(Slate, Size);
			FImage BottomImage;
			TestTrue(TEXT("Scrolled stash capture can be read"), FImageUtils::GetRenderTargetImage(BottomTarget, BottomImage));
			TArray64<uint8> BottomBytes;
			TestTrue(TEXT("Scrolled stash capture exports"), FImageUtils::CompressImage(BottomBytes, TEXT("PNG"), BottomImage));
			TestTrue(TEXT("Scrolled stash capture saved"), FFileHelper::SaveArrayToFile(BottomBytes, *(FPaths::ProjectSavedDir() / TEXT("InventorySeparation") / FString::Printf(TEXT("Inventory_%dx%d_StashBottom.png"), int32(Size.X), int32(Size.Y)))));
		}
	}
	Screen->StashSearchBox->SetText(FText::FromString(TEXT("구급")));
	Screen->StashSearchBox->OnTextChanged.Broadcast(FText::FromString(TEXT("구급")));
	TestTrue(TEXT("Search filters the same scrolling grid"), Screen->ExternalGrid->IsFilteredView());
	TestEqual(TEXT("Search includes the item in the last stash slot"), Tiles(Screen->ExternalGrid).Num(), 2);
	Screen->StashSearchBox->SetText(FText::GetEmpty());
	Screen->StashSearchBox->OnTextChanged.Broadcast(FText::GetEmpty());
	TestEqual(TEXT("Clearing search restores the whole stash"), StashCells->GetChildrenCount(), 200);
	TestTrue(TEXT("Equipment can be removed through the existing snapshot API"), Inventory->ServerApplySnapshot(FPDPersonalItemSnapshot(), Error));
	Screen->RefreshAll();
	TestTrue(TEXT("No backpack hides its storage section"), Screen->BackpackSection->GetVisibility() == ESlateVisibility::Collapsed);
	TestTrue(TEXT("No vest hides its storage section"), Screen->BodyArmorSection->GetVisibility() == ESlateVisibility::Collapsed);
	TestTrue(TEXT("Safe pocket remains available without storage equipment"), Screen->SafePocketSection->IsVisible());
	TestTrue(TEXT("Basic inventory remains available without storage equipment"), Screen->BagSection->IsVisible());
	if (Background) Background->RemoveFromRoot();
	Screen->Inventory = nullptr;
	Screen->RemoveFromRoot();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	return true;
}

#endif
