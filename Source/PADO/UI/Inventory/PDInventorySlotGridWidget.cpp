// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventorySlotGridWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Framework/Application/SlateApplication.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemRevealHighlightTrait.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "Styling/CoreStyle.h"
#include "UI/Inventory/PDInventoryCellWidget.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/PDUILog.h"

namespace PDSlotGrid
{
	/** 슬롯 수 제한이 없는 보관함은 쓰는 슬롯 뒤로 한 줄을 더 보여 준다. */
	int32 GetDisplaySlotCount(const FPDItemContainer& Container, int32 Columns)
	{
		const int32 Capacity = Container.GetSlotCapacity();
		if (Capacity > 0)
		{
			return Capacity;
		}

		int32 LastUsedSlot = INDEX_NONE;
		for (const FPDItemContainerEntry& Entry : Container.GetEntries())
		{
			LastUsedSlot = FMath::Max(LastUsedSlot, Entry.SlotIndex);
		}
		const int32 Rows = FMath::DivideAndRoundUp(LastUsedSlot + 1, Columns) + 1;
		return Rows * Columns;
	}
}

void UPDInventorySlotGridWidget::SetScreen(UPDInventoryScreenWidget* InScreen)
{
	Screen = InScreen;
}

void UPDInventorySlotGridWidget::RefreshSafePocket(const UPDInventoryComponent& Inventory, float InCellSize)
{
	bSafePocketGrid = true;
	bContainerGrid = false;
	SlotOffset = 0;
	SetColumnOverride(1);
	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(Inventory.GetSafePocket(), InCellSize, 1);
	if (!ItemClass) return;
	for (const FPDItemContainerEntry& Entry : Inventory.GetSafePocketEntries())
	{
		AddItemTile(ItemClass, Entry.Item, Entry.SlotIndex)->SetSafePocketState();
	}
}

void UPDInventorySlotGridWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 판이 보이지 않으면 빈 칸 위로 끌어도 격자가 받지 못한다. 디자이너 실수를 여기서 막는다.
	Border_HitTest->SetVisibility(ESlateVisibility::Visible);
	EnsurePreviewWidget();
}

void UPDInventorySlotGridWidget::SetExternalItemHandlers(const FPDItemTileDrag& InDrag, const FPDItemTileAction& InDoubleClick,
	const FPDItemTileAction& InClick)
{
	ExternalDrag = InDrag;
	ExternalDoubleClick = InDoubleClick;
	ExternalClick = InClick;
}

void UPDInventorySlotGridWidget::RefreshEntries(const TArray<FPDItemContainerEntry>& Entries, const int32 InSlotCount, const float InCellSize)
{
	bContainerGrid = false;
	SlotOffset = 0;
	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(FPDItemContainer(), InCellSize, FMath::Max(InSlotCount, 1));
	if (!ItemClass)
	{
		return;
	}
	for (const FPDItemContainerEntry& Entry : Entries)
	{
		if (Entry.SlotIndex >= 0 && Entry.SlotIndex < SlotCount)
		{
			AddItemTile(ItemClass, Entry.Item, Entry.SlotIndex);
		}
	}
	RefreshSelection();
}

void UPDInventorySlotGridWidget::SetExternalSelection(const int32 InSlotIndex)
{
	ExternalSelection = InSlotIndex;
	RefreshSelection();
}

void UPDInventorySlotGridWidget::Refresh(const UPDInventoryComponent& Inventory, const float InCellSize, const int32 StorageEquipmentSlot, const TMap<int32, int32>* ReservedQuantities)
{
	const bool bStorage = StorageEquipmentSlot != INDEX_NONE;
	RefreshCarriedRange(Inventory, InCellSize,
		bStorage ? Inventory.GetStorageFirstSlot(StorageEquipmentSlot) : 0,
		bStorage ? Inventory.GetStorageSlotCapacity(StorageEquipmentSlot) : Inventory.GetBaseSlotCapacity(),
		ReservedQuantities);
}

void UPDInventorySlotGridWidget::RefreshCarried(const UPDInventoryComponent& Inventory, const float InCellSize, const TMap<int32, int32>* ReservedQuantities)
{
	// 배낭 칸은 가방 칸 바로 뒤 번호다. 한 격자에 이어 그리면 배낭을 멘 만큼 줄이 늘어난다.
	const int32 BaseCount = Inventory.GetBaseSlotCapacity();
	RefreshCarriedRange(Inventory, InCellSize, 0, BaseCount > 0 ? BaseCount + Inventory.GetBackpackSlotCapacity() : 0, ReservedQuantities);
}

void UPDInventorySlotGridWidget::RefreshCarriedRange(const UPDInventoryComponent& Inventory, const float InCellSize,
	const int32 FirstSlot, const int32 DisplayCount, const TMap<int32, int32>* ReservedQuantities)
{
	bContainerGrid = false;
	SlotOffset = FirstSlot;
	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(Inventory.GetContainer(), InCellSize, DisplayCount > 0 ? DisplayCount : INDEX_NONE);
	if (!ItemClass)
	{
		return;
	}

	for (const FPDItemContainerEntry& Entry : Inventory.GetContainer().GetEntries())
	{
		if (Entry.SlotIndex < SlotOffset || (DisplayCount > 0 && Entry.SlotIndex >= SlotOffset + DisplayCount)) continue;
		const int32 Reserved = ReservedQuantities ? ReservedQuantities->FindRef(Entry.SlotIndex) : 0;
		FPDItemInstance Shown = Entry.Item;
		if (Reserved > 0)
		{
			if (Reserved >= FMath::Max(Shown.Quantity, 1)) continue;
			Shown.Quantity -= Reserved;
		}
		UPDInventoryItemWidget* ItemWidget = AddItemTile(ItemClass, Shown, Entry.SlotIndex);
		const int32 Quickslot = Inventory.FindQuickslotFor(Entry.Item.ItemId);
		ItemWidget->SetQuickslot(Quickslot, Quickslot != INDEX_NONE && Quickslot == Inventory.GetSelectedQuickslot());
	}
	RefreshSelection();
}

void UPDInventorySlotGridWidget::RefreshContainer(
	const UPDLootContainerComponent& LootContainer,
	const APlayerState* Viewer,
	const float InCellSize)
{
	bContainerGrid = true;
	SlotOffset = 0;
	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(LootContainer.GetContainer(), InCellSize);
	if (!ItemClass)
	{
		return;
	}

	FGuid RevealingId;
	float RevealRemaining = 0.0f;
	LootContainer.GetRevealProgress(Viewer, RevealingId, RevealRemaining);
	for (const FPDItemContainerEntry& Entry : LootContainer.GetContainer().GetEntries())
	{
		UPDInventoryItemWidget* ItemWidget = AddItemTile(ItemClass, Entry.Item, Entry.SlotIndex);
		const bool bRevealed = LootContainer.IsRevealedFor(Viewer, Entry.Item.InstanceId);
		const UPDItemDefinition* Definition = bRevealed ? PDInventoryUI::FindDefinition(this, Entry.Item) : nullptr;
		ItemWidget->SetContainerState(
			!bRevealed,
			Entry.Item.InstanceId == RevealingId,
			Definition && Definition->FindTrait<UPDItemRevealHighlightTrait>() != nullptr);
	}
}

int32 UPDInventorySlotGridWidget::RefreshStash(const UPDInventoryComponent& Inventory, const float InCellSize, const FString& Filter)
{
	bContainerGrid = true;
	SlotOffset = 0;
	const FPDItemContainer& Stash = Inventory.GetStash();
	if (Filter.TrimStartAndEnd().IsEmpty())
	{
		const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(Stash, InCellSize);
		if (ItemClass)
		{
			for (const FPDItemContainerEntry& Entry : Stash.GetEntries())
			{
				AddItemTile(ItemClass, Entry.Item, Entry.SlotIndex)->SetStashState();
			}
		}
		return Stash.GetEntries().Num();
	}

	// 검색 보기: 이름이 맞는 아이템만 슬롯 순서대로 앞에서부터 모은다. 빈 결과도 한 줄은 그린다.
	TArray<const FPDItemContainerEntry*> Matches;
	for (const FPDItemContainerEntry& Entry : Stash.GetEntries())
	{
		if (PDInventoryUI::MatchesSearch(PDInventoryUI::GetDisplayName(PDInventoryUI::FindDefinition(this, Entry.Item), Entry.Item), Filter))
		{
			Matches.Add(&Entry);
		}
	}
	Matches.Sort([](const FPDItemContainerEntry& A, const FPDItemContainerEntry& B) { return A.SlotIndex < B.SlotIndex; });
	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(Stash, InCellSize, FMath::Max(Matches.Num(), 1));
	bFilteredView = true;
	if (ItemClass)
	{
		for (int32 Index = 0; Index < Matches.Num(); ++Index)
		{
			DisplaySlots.Add(Matches[Index]->SlotIndex);
			AddItemTile(ItemClass, Matches[Index]->Item, Matches[Index]->SlotIndex, Index)->SetStashState();
		}
	}
	return Matches.Num();
}

void UPDInventorySlotGridWidget::RefreshStashPage(const UPDInventoryComponent& Inventory, const float InCellSize,
	const int32 FirstSlot, const int32 Count, const TMap<int32, int32>* ReservedQuantities)
{
	bContainerGrid = true;
	SlotOffset = FMath::Max(FirstSlot, 0);
	const FPDItemContainer& Stash = Inventory.GetStash();
	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(Stash, InCellSize, FMath::Max(Count, 1));
	if (!ItemClass)
	{
		return;
	}
	for (const FPDItemContainerEntry& Entry : Stash.GetEntries())
	{
		if (Entry.SlotIndex < SlotOffset || Entry.SlotIndex >= SlotOffset + Count) continue;
		const int32 Reserved = ReservedQuantities ? ReservedQuantities->FindRef(Entry.SlotIndex) : 0;
		FPDItemInstance Shown = Entry.Item;
		if (Reserved > 0)
		{
			if (Reserved >= FMath::Max(Shown.Quantity, 1)) continue;
			Shown.Quantity -= Reserved;
		}
		AddItemTile(ItemClass, Shown, Entry.SlotIndex)->SetStashState();
	}
	RefreshSelection();
}

TSubclassOf<UPDInventoryItemWidget> UPDInventorySlotGridWidget::PrepareRefresh(
	const FPDItemContainer& Container,
	const float InCellSize, const int32 DisplayCount)
{
	Columns = ColumnOverride > 0 ? ColumnOverride : FMath::Max(GetDefault<UPDInventoryUISettings>()->GridColumns, 1);
	CellSize = FMath::Max(InCellSize, 1.0f);
	bFilteredView = false;
	DisplaySlots.Reset();
	SlotCount = DisplayCount != INDEX_NONE ? DisplayCount : PDSlotGrid::GetDisplaySlotCount(Container, Columns);

	const int32 Rows = FMath::DivideAndRoundUp(FMath::Max(SlotCount, 1), Columns);
	SizeBox_Grid->SetWidthOverride(Columns * CellSize);
	SizeBox_Grid->SetHeightOverride(Rows * CellSize);
	EnsureCells(SlotCount);
	EnsurePreviewWidget();

	for (UPDInventoryItemWidget* ItemWidget : ItemWidgets)
	{
		ItemWidget->RemoveFromParent();
	}
	ItemWidgets.Reset();

	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PDInventoryUI::UsesAuthoredInventory(this)
		? LoadClass<UPDInventoryItemWidget>(nullptr, TEXT("/Game/PADO/UI/Inventory/WBP_InventoryItem.WBP_InventoryItem_C"))
		: GetDefault<UPDInventoryUISettings>()->ItemWidgetClass.LoadSynchronous();
	if (!ItemClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Inventory item widget class is not set. Check Project Settings > Game > PADO Inventory UI."));
	}
	return ItemClass;
}

UPDInventoryItemWidget* UPDInventorySlotGridWidget::AddItemTile(
	const TSubclassOf<UPDInventoryItemWidget> ItemClass,
	const FPDItemInstance& Item,
	const int32 SlotIndex,
	const int32 DisplayIndex)
{
	UPDInventoryItemWidget* ItemWidget = CreateWidget<UPDInventoryItemWidget>(this, ItemClass);
	const float PaintSize = PDInventoryUI::UsesAuthoredInventory(this) ? CellSize : PDInventoryUI::GetSlotPaintSize(CellSize);
	ItemWidget->Setup(Screen.Get(), Item, SlotIndex, PaintSize);
	ItemWidget->OnExternalDrag = ExternalDrag;
	ItemWidget->OnExternalDoubleClick = ExternalDoubleClick;
	ItemWidget->OnExternalClick = ExternalClick;

	UCanvasPanelSlot* ItemSlot = Canvas_Items->AddChildToCanvas(ItemWidget);
	ItemSlot->SetPosition(GetSlotPosition(DisplayIndex != INDEX_NONE ? DisplayIndex : SlotIndex - SlotOffset));
	ItemSlot->SetSize(FVector2D(PaintSize));
	ItemSlot->SetZOrder(1);
	ItemWidgets.Add(ItemWidget);
	return ItemWidget;
}

void UPDInventorySlotGridWidget::RefreshSelection()
{
	const UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	for (UPDInventoryItemWidget* ItemWidget : ItemWidgets)
	{
		ItemWidget->SetSelected(OwnerScreen ? OwnerScreen->IsItemSelected(ItemWidget->GetItem(), ItemWidget->GetSlotIndex())
			: ItemWidget->GetSlotIndex() == ExternalSelection && ExternalSelection != INDEX_NONE);
	}
}

FReply UPDInventorySlotGridWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 타일이 받지 않은 클릭은 빈 칸 클릭이다. 선택을 푼다.
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get(); OwnerScreen && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		OwnerScreen->HideItemMenu();
		OwnerScreen->ClearItemSelection();
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

void UPDInventorySlotGridWidget::EnsureCells(const int32 InSlotCount)
{
	if (InSlotCount == BuiltSlotCount && Columns == BuiltColumns && CellSize == BuiltCellSize)
	{
		return;
	}

	Canvas_Cells->ClearChildren();
	CellWidgets.Reset();
	BuiltSlotCount = InSlotCount;
	BuiltColumns = Columns;
	BuiltCellSize = CellSize;

	const TSubclassOf<UPDInventoryCellWidget> CellClass = PDInventoryUI::UsesAuthoredInventory(this)
		? LoadClass<UPDInventoryCellWidget>(nullptr, TEXT("/Game/PADO/UI/Inventory/WBP_InventoryCell.WBP_InventoryCell_C"))
		: GetDefault<UPDInventoryUISettings>()->CellWidgetClass.LoadSynchronous();
	if (!CellClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Inventory cell widget class is not set. Empty slots are not drawn."));
		return;
	}

	const FVector2D CellPaintSize(PDInventoryUI::UsesAuthoredInventory(this) ? FMath::Max(CellSize - 1.f, 1.f) : PDInventoryUI::GetSlotPaintSize(CellSize));
	for (int32 SlotIndex = 0; SlotIndex < InSlotCount; ++SlotIndex)
	{
		UPDInventoryCellWidget* Cell = CreateWidget<UPDInventoryCellWidget>(this, CellClass);

		// 빈 칸 위 끌기가 칸을 지나 판에 닿아야 격자가 받는다.
		Cell->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* CellSlot = Canvas_Cells->AddChildToCanvas(Cell);
		CellSlot->SetPosition(GetSlotPosition(SlotIndex));
		CellSlot->SetSize(CellPaintSize);
		CellWidgets.Add(Cell);
	}
}

void UPDInventorySlotGridWidget::EnsurePreviewWidget()
{
	if (PreviewSlot || !WidgetTree)
	{
		return;
	}

	if (Image_Preview)
	{
		if (UCanvasPanelSlot* ExistingSlot = Cast<UCanvasPanelSlot>(Image_Preview->Slot))
		{
			ExistingSlot->SetZOrder(10);
			PreviewSlot = ExistingSlot;
			Image_Preview->SetVisibility(ESlateVisibility::Collapsed);
			return;
		}

		UE_LOG(LogPDUI, Warning, TEXT("%s: Image_Preview is not a direct child of Canvas_Items. A preview image is created instead."), *GetNameSafe(GetClass()));
	}

	// 미리보기가 없거나 쓸 수 없으면 만든다. 디자이너가 빠뜨려도 놓을 자리는 보여야 한다.
	Image_Preview = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_PreviewRuntime"));
	Image_Preview->SetBrush(*FCoreStyle::Get().GetBrush("WhiteBrush"));
	Image_Preview->SetVisibility(ESlateVisibility::Collapsed);
	PreviewSlot = Canvas_Items->AddChildToCanvas(Image_Preview);
	PreviewSlot->SetZOrder(10);
}

int32 UPDInventorySlotGridWidget::GetSlotUnderCursor() const
{
	if (!FSlateApplication::IsInitialized() || !IsVisible() || CellSize <= 0.0f)
	{
		return INDEX_NONE;
	}
	return GetSlotAt(GetCachedGeometry(), FSlateApplication::Get().GetCursorPos());
}

int32 UPDInventorySlotGridWidget::GetSlotAt(const FGeometry& InGeometry, const FVector2D& ScreenPosition) const
{
	const FVector2D Local = InGeometry.AbsoluteToLocal(ScreenPosition);
	if (Local.X < 0.0f || Local.Y < 0.0f)
	{
		return INDEX_NONE;
	}

	const int32 Column = FMath::FloorToInt(Local.X / CellSize);
	const int32 Row = FMath::FloorToInt(Local.Y / CellSize);
	if (Column >= Columns)
	{
		return INDEX_NONE;
	}

	const int32 SlotIndex = Row * Columns + Column;
	if (bFilteredView)
	{
		// 검색 보기의 칸은 실제 슬롯 순서가 아니다. 그린 아이템의 실제 슬롯을 돌려준다.
		return DisplaySlots.IsValidIndex(SlotIndex) ? DisplaySlots[SlotIndex] : INDEX_NONE;
	}
	return SlotIndex < SlotCount ? SlotIndex + SlotOffset : INDEX_NONE;
}

FVector2D UPDInventorySlotGridWidget::GetSlotPosition(const int32 SlotIndex) const
{
	return FVector2D((SlotIndex % Columns) * CellSize, (SlotIndex / Columns) * CellSize);
}

void UPDInventorySlotGridWidget::UpdatePreview(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	const UPDInventoryDragDropOperation& Operation)
{
	const UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	const int32 SlotIndex = GetSlotAt(InGeometry, InDragDropEvent.GetScreenSpacePosition());
	if (!OwnerScreen || !Image_Preview || !PreviewSlot || SlotIndex == INDEX_NONE)
	{
		HidePreview();
		return;
	}

	const bool bValid = bSafePocketGrid ? OwnerScreen->CanDropOnSafePocket(Operation) : bContainerGrid
		? OwnerScreen->CanDropOnContainerSlot(Operation, SlotIndex, InDragDropEvent.IsControlDown())
		: OwnerScreen->CanDropOnInventorySlot(Operation, SlotIndex, InDragDropEvent.IsControlDown());
	PreviewSlot->SetPosition(GetSlotPosition(SlotIndex - SlotOffset));
	PreviewSlot->SetSize(FVector2D(PDInventoryUI::UsesAuthoredInventory(this) ? CellSize : PDInventoryUI::GetSlotPaintSize(CellSize)));
	Image_Preview->SetColorAndOpacity(PDInventoryUI::GetDropColor(PDInventoryUI::GetTheme(this), bValid, true));
	Image_Preview->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UPDInventorySlotGridWidget::HidePreview()
{
	if (Image_Preview)
	{
		Image_Preview->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDInventorySlotGridWidget::NativeOnDragEnter(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	Super::NativeOnDragEnter(InGeometry, InDragDropEvent, InOperation);

	if (const UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation))
	{
		UpdatePreview(InGeometry, InDragDropEvent, *Operation);
	}
}

void UPDInventorySlotGridWidget::NativeOnDragLeave(const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	Super::NativeOnDragLeave(InDragDropEvent, InOperation);
	HidePreview();
}

bool UPDInventorySlotGridWidget::NativeOnDragOver(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	Super::NativeOnDragOver(InGeometry, InDragDropEvent, InOperation);

	const UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	if (!Operation)
	{
		return false;
	}

	// 검색 보기에서는 놓을 칸을 고르지 않는다(빈 칸에 자동으로 넣는다). 칸 미리보기를 띄우지 않는다.
	if (bFilteredView)
	{
		HidePreview();
		return true;
	}
	UpdatePreview(InGeometry, InDragDropEvent, *Operation);
	return true;
}

bool UPDInventorySlotGridWidget::NativeOnDrop(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	HidePreview();

	UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (!Operation || !OwnerScreen)
	{
		return false;
	}

	// 격자 위에 놓았으면 놓을 수 없는 칸이어도 바닥에 버리지 않고 제자리에 둔다.
	Operation->bDroppedInsideScreen = true;

	if (bFilteredView && bContainerGrid)
	{
		return OwnerScreen->DropOnFilteredStash(*Operation);
	}

	const int32 SlotIndex = GetSlotAt(InGeometry, InDragDropEvent.GetScreenSpacePosition());
	if (SlotIndex == INDEX_NONE)
	{
		return false;
	}
	return bSafePocketGrid ? OwnerScreen->DropOnSafePocket(*Operation, InDragDropEvent.IsControlDown()) : bContainerGrid
		? OwnerScreen->DropOnContainerSlot(*Operation, SlotIndex, InDragDropEvent.IsControlDown())
		: OwnerScreen->DropOnInventorySlot(*Operation, SlotIndex, InDragDropEvent.IsControlDown());
}
