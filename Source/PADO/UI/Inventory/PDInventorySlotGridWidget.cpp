// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryDropIndicator.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Framework/Application/SlateApplication.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "Styling/CoreStyle.h"
#include "UI/Inventory/PDInventoryCellWidget.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/PDUILog.h"

UPDInventorySlotGridWidget::UPDInventorySlotGridWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer), ItemWidgetPool(*this)
{
}

void UPDInventorySlotGridWidget::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	ItemWidgetPool.ReleaseAllSlateResources();
}

void UPDInventorySlotGridWidget::SetScreen(UPDInventoryScreenWidget* InScreen)
{
	Screen = InScreen;
}

void UPDInventorySlotGridWidget::RefreshSafePocket(const UPDInventoryComponent& Inventory, float InCellSize)
{
	SetColumnOverride(1);
	RefreshViewData(PDInventoryViewData::MakeRange(Inventory.GetSafePocket(), EPDInventoryLocation::SafePocket, 0, 1), InCellSize);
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
	RefreshViewData(PDInventoryViewData::MakeEntries(Entries, EPDInventoryLocation::Inventory,
		0, FMath::Max(InSlotCount, 1)), InCellSize);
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
	RefreshViewData(PDInventoryViewData::MakeCarriedRange(Inventory, FirstSlot, DisplayCount, ReservedQuantities), InCellSize);
}

void UPDInventorySlotGridWidget::RefreshContainer(
	const UPDLootContainerComponent& LootContainer,
	const APlayerState* Viewer,
	const float InCellSize)
{
	SetLootPresentationContext(&LootContainer);
	RefreshViewData(PDInventoryViewData::MakeLoot(LootContainer, Viewer, this), InCellSize);
}

void UPDInventorySlotGridWidget::SetLootPresentationContext(const UObject* Context)
{
	if (LootPresentationContext.Get() == Context) return;
	LootPresentationContext = Context;
	DiscoveryStarts.Reset();
	// Reveal and hover state must never cross container/view sessions, even if an item returns.
	for (UPDInventoryItemWidget* Tile : ItemWidgets) Tile->ResetPresentation();
}

void UPDInventorySlotGridWidget::QueueDiscovery(const FGuid& ItemId)
{
	if (ItemId.IsValid()) DiscoveryStarts.FindOrAdd(ItemId, FPlatformTime::Seconds());
}

int32 UPDInventorySlotGridWidget::RefreshStash(const UPDInventoryComponent& Inventory, const float InCellSize, const FString& Filter)
{
	const FPDInventoryGridViewData Data = PDInventoryViewData::MakeStash(Inventory.GetStash(), this, Filter);
	RefreshViewData(Data, InCellSize);
	return Data.Items.Num();
}

void UPDInventorySlotGridWidget::RefreshStashPage(const UPDInventoryComponent& Inventory, const float InCellSize,
	const int32 FirstSlot, const int32 Count, const TMap<int32, int32>* ReservedQuantities)
{
	RefreshViewData(PDInventoryViewData::MakeRange(Inventory.GetStash(), EPDInventoryLocation::Stash,
		FMath::Max(FirstSlot, 0), FMath::Max(Count, 1), ReservedQuantities), InCellSize);
}

void UPDInventorySlotGridWidget::RefreshViewData(const FPDInventoryGridViewData& Data, const float InCellSize)
{
	// This cache is animation timing only; the ViewModel remains the sole reveal detector.
	if (Data.Location != EPDInventoryLocation::LootContainer) DiscoveryStarts.Reset();
	for (auto It = DiscoveryStarts.CreateIterator(); It; ++It)
		if (!Data.Items.ContainsByPredicate([&It](const auto& Row) { return Row.SourceItem.InstanceId == It.Key() && !Row.bUnrevealed; })) It.RemoveCurrent();
	bSafePocketGrid = Data.Location == EPDInventoryLocation::SafePocket;
	bContainerGrid = Data.Location == EPDInventoryLocation::Stash || Data.Location == EPDInventoryLocation::LootContainer;
	SlotOffset = Data.FirstSlot;
	const int32 InColumns = ColumnOverride > 0 ? ColumnOverride : PDInventoryUI::GetPresentation(this).GridColumns;
	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PrepareRefresh(Data.GetDisplaySlotCount(InColumns), InCellSize);
	bFilteredView = Data.bFiltered;
	if (!ItemClass) return;
	TSet<FGuid> VisibleIds;
	for (const auto& Row : Data.Items) VisibleIds.Add(Row.SourceItem.InstanceId);
	TMap<FGuid, UPDInventoryItemWidget*> Existing;
	for (UPDInventoryItemWidget* Tile : ItemWidgets)
	{
		const bool bStillVisible = Tile->GetClass() == ItemClass && VisibleIds.Contains(Tile->GetItem().InstanceId);
		if (bStillVisible) Existing.Add(Tile->GetItem().InstanceId, Tile);
		else ReleaseItemTile(Tile);
	}
	ItemWidgets.Reset(Data.Items.Num());
	const float PaintSize = PDInventoryUI::GetPresentation(this).GetItemPaintSize(CellSize);
	for (const FPDInventoryItemViewData& Row : Data.Items)
	{
		if (bFilteredView) DisplaySlots.Add(Row.SlotIndex);
		UPDInventoryItemWidget* Tile = Existing.FindRef(Row.SourceItem.InstanceId);
		if (!Tile) Tile = ItemWidgetPool.GetOrCreateInstance(ItemClass);
		if (!Tile) continue;
		Tile->ApplyViewData(Screen.Get(), Row, PaintSize);
		Tile->OnExternalDrag = ExternalDrag;
		Tile->OnExternalDoubleClick = ExternalDoubleClick;
		Tile->OnExternalClick = ExternalClick;
		auto* ItemSlot = Cast<UCanvasPanelSlot>(Tile->Slot);
		if (!ItemSlot)
		{
			ItemSlot = Canvas_Items->AddChildToCanvas(Tile);
			ItemSlot->SetZOrder(1);
		}
		const FVector2D Position = GetSlotPosition(Row.DisplayIndex != INDEX_NONE ? Row.DisplayIndex : Row.SlotIndex - SlotOffset);
		if (ItemSlot->GetPosition() != Position) ItemSlot->SetPosition(Position);
		if (ItemSlot->GetSize() != FVector2D(PaintSize)) ItemSlot->SetSize(FVector2D(PaintSize));
		ItemWidgets.Add(Tile);
		if (Data.Location == EPDInventoryLocation::LootContainer && !Row.bUnrevealed)
		{
			if (const double* Started = DiscoveryStarts.Find(Row.SourceItem.InstanceId)) Tile->PlayDiscovery(*Started);
		}
	}
	RefreshSelection();
}

TSubclassOf<UPDInventoryItemWidget> UPDInventorySlotGridWidget::PrepareRefresh(
	const int32 InSlotCount, const float InCellSize)
{
	Columns = ColumnOverride > 0 ? ColumnOverride : FMath::Max(PDInventoryUI::GetPresentation(this).GridColumns, 1);
	CellSize = FMath::Max(InCellSize, 1.0f);
	bFilteredView = false;
	DisplaySlots.Reset();
	SlotCount = InSlotCount;

	const int32 Rows = FMath::DivideAndRoundUp(FMath::Max(SlotCount, 1), Columns);
	if (SizeBox_Grid->GetWidthOverride() != Columns * CellSize) SizeBox_Grid->SetWidthOverride(Columns * CellSize);
	if (SizeBox_Grid->GetHeightOverride() != Rows * CellSize) SizeBox_Grid->SetHeightOverride(Rows * CellSize);
	EnsureCells(SlotCount);
	EnsurePreviewWidget();

	const TSubclassOf<UPDInventoryItemWidget> ItemClass = PDInventoryUI::GetPresentation(this).ItemClass.LoadSynchronous();
	if (!ItemClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Inventory item widget class is not set. Check Project Settings > Game > PADO Inventory UI."));
	}
	return ItemClass;
}

void UPDInventorySlotGridWidget::ReleaseItemTile(UPDInventoryItemWidget* Tile)
{
	Tile->RemoveFromParent();
	Tile->ResetPresentation();
	ItemWidgetPool.Release(Tile);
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

	const TSubclassOf<UPDInventoryCellWidget> CellClass = PDInventoryUI::GetPresentation(this).CellClass.LoadSynchronous();
	if (!CellClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Inventory cell widget class is not set. Empty slots are not drawn."));
		return;
	}

	const FVector2D CellPaintSize(PDInventoryUI::GetPresentation(this).GetCellPaintSize(CellSize));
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
	bInvalidDropPreview = !bValid;
	PreviewSlot->SetSize(FVector2D(PDInventoryUI::GetPresentation(this).GetItemPaintSize(CellSize)));
	auto* Material = Image_Preview->GetDynamicMaterial();
	if (Material) Material->SetScalarParameterValue(TEXT("Invalid"), bValid ? 0.f : 1.f);
	Image_Preview->SetColorAndOpacity(PDInventoryUI::GetDropColor(PDInventoryUI::GetTheme(this), bValid, !Material));
	Image_Preview->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UPDInventorySlotGridWidget::HidePreview()
{
	bInvalidDropPreview = false;
	if (Image_Preview)
	{
		Image_Preview->SetVisibility(ESlateVisibility::Collapsed);
	}
}

int32 UPDInventorySlotGridWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, const bool bParentEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, Style, bParentEnabled);
	return bInvalidDropPreview && Image_Preview && Image_Preview->IsVisible()
		? PDInventoryDropIndicator::Paint(Geometry, Image_Preview->GetCachedGeometry(), Elements, Layer) : Layer;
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
