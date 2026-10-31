// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Widget/PDTradeInventoryPanel.h"

#include "Blueprint/WidgetTree.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UObject/ConstructorHelpers.h"
#include "CommonTextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/PDTradeInventoryViewModel.h"

UPDTradeInventoryPanel::UPDTradeInventoryPanel(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bApplyUITheme = false;
	InventoryPresentation = GetDefault<UPDInventoryUISettings>()->TradePresentation;
	static ConstructorHelpers::FClassFinder<UUserWidget> Layout(TEXT("/Game/PADO/UI/NPC/WBP_NPCInventoryView"));
	if (Layout.Succeeded()) LayoutClass = Layout.Class;
}

TSharedRef<SWidget> UPDTradeInventoryPanel::RebuildWidget()
{
	if (!PDNPCDesigner::InstallLayout(this,LayoutClass)) return Super::RebuildWidget();
	EnsureViewModel();
	InventoryArea = Cast<USizeBox>(PDNPCDesigner::FindWidget(this, TEXT("TradeInventoryArea")));
	InventoryScroll = Cast<UScrollBox>(PDNPCDesigner::FindWidget(this, TEXT("TradeInventoryScroll")));
	Body = Cast<UVerticalBox>(PDNPCDesigner::FindWidget(this, TEXT("TradeInventoryBody")));
	BagTitle = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("BagTitle")));
	StashTitle = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("StashTitle")));
	StashScroll = Cast<UScrollBox>(PDNPCDesigner::FindWidget(this, TEXT("TradeStashScroll")));
	auto* TabsHost = Cast<USizeBox>(PDNPCDesigner::FindWidget(this, TEXT("StashTabsHost")));
	const auto GridClass = PDInventoryUI::GetPresentation(this).GridClass.LoadSynchronous();
	if (!BagGrid && Body && StashScroll && TabsHost && GridClass)
	{
		BagGrid = CreateWidget<UPDInventorySlotGridWidget>(this,GridClass);
		BagGrid->SetExternalItemHandlers(FPDItemTileDrag::CreateUObject(this,&ThisClass::MakeBagDrag),FPDItemTileAction::CreateUObject(this,&ThisClass::HandleBagDoubleClick),
			FPDItemTileAction::CreateWeakLambda(this,[this](const FPDItemInstance& Item,int32 SlotIndex) { if (InventoryModel && InventoryModel->IsDirectSelectionMode()) OnStackChosen.Broadcast(MakeStackId(Item,SlotIndex),1); }));
		Body->AddChildToVerticalBox(BagGrid);
		StashGrid = CreateWidget<UPDInventorySlotGridWidget>(this,GridClass);
		StashGrid->SetExternalItemHandlers(FPDItemTileDrag::CreateUObject(this,&ThisClass::MakeStashDrag),FPDItemTileAction::CreateUObject(this,&ThisClass::HandleStashDoubleClick),
			FPDItemTileAction::CreateWeakLambda(this,[this](const FPDItemInstance& Item,int32 SlotIndex) { if (InventoryModel && InventoryModel->IsDirectSelectionMode()) OnStackChosen.Broadcast(MakeStackId(Item,SlotIndex,true),1); }));
		StashScroll->AddChild(StashGrid);
		if (const auto ControlsClass = GetDefault<UPDInventoryUISettings>()->StashControlsClass.LoadSynchronous())
		{
			StashTabs = CreateWidget<UPDStashPageTabsWidget>(this,ControlsClass);
			StashTabs->OnPageChosen.AddUObject(this,&ThisClass::SetStashPage);
			TabsHost->SetContent(StashTabs);
		}
	}
	return Super::RebuildWidget();
}

void UPDTradeInventoryPanel::NativeConstruct()
{
	Super::NativeConstruct();
	// 칸 너비에 맞추기 전의 격자가 한 번 보이지 않게, 맞출 때까지 투명하게 둔다.
	FittedCellSize = 0.0f;
	FittedColumns = 0;
	SetRenderOpacity(0.0f);
	EnsureViewModel()->Open(GetOwningPlayerPawn());
}

void UPDTradeInventoryPanel::NativeDestruct()
{
	if (InventoryModel) InventoryModel->Close();
	Super::NativeDestruct();
}

void UPDTradeInventoryPanel::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const float PanelHeight = MyGeometry.GetLocalSize().Y;
	if (PanelHeight > 0.0f && !FMath::IsNearlyEqual(PanelHeight, FittedPanelHeight, 1.0f))
	{
		FitInventoryHeight(PanelHeight);
	}
	// 패널 너비가 바뀔 때만 다시 맞춘다. 맞춘 결과로 격자 크기가 바뀌어도 다시 재지 않아 칸 수가 흔들리지 않는다.
	const float PanelWidth = MyGeometry.GetLocalSize().X;
	if (PanelWidth > 0.0f && (FittedColumns == 0 || !FMath::IsNearlyEqual(PanelWidth, FittedPanelWidth, 1.0f)))
	{
		FitColumns(PanelWidth);
	}
}

UPDTradeInventoryViewModel* UPDTradeInventoryPanel::EnsureViewModel()
{
	if (!InventoryModel)
	{
		InventoryModel = NewObject<UPDTradeInventoryViewModel>(this);
		InventoryModel->OnInventoryChanged.AddWeakLambda(this, [this](const UPDInventoryComponent& Source) { OnInventoryChanged.Broadcast(Source); });
		InventoryModel->OnDataChanged.AddUObject(this, &ThisClass::DrawGrids);
		InventoryModel->OnSelectionChanged.AddUObject(this, &ThisClass::ApplySelection);
	}
	return InventoryModel;
}

void UPDTradeInventoryPanel::SetInventory(UPDInventoryComponent* InInventory)
{
	EnsureViewModel()->SetInventory(InInventory);
}

UPDInventoryComponent* UPDTradeInventoryPanel::GetInventory() const
{
	return InventoryModel ? InventoryModel->GetInventory() : nullptr;
}

void UPDTradeInventoryPanel::SetTradeViewModel(UPDTradeViewModel* InModel)
{
	EnsureViewModel()->SetTradeViewModel(InModel);
}

void UPDTradeInventoryPanel::SetDirectSelectionMode(const bool bEnabled)
{
	EnsureViewModel()->SetDirectSelectionMode(bEnabled);
}

const TMap<int32, int32>& UPDTradeInventoryPanel::GetReservedQuantities() const
{
	static const TMap<int32, int32> Empty;
	return InventoryModel ? InventoryModel->GetReservedQuantities() : Empty;
}

const TMap<int32, int32>& UPDTradeInventoryPanel::GetReservedStashQuantities() const
{
	static const TMap<int32, int32> Empty;
	return InventoryModel ? InventoryModel->GetReservedStashQuantities() : Empty;
}

FName UPDTradeInventoryPanel::MakeStackId(const FPDItemInstance& Item, const int32 SlotIndex, const bool bStash)
{
	return PDInventoryViewData::MakeStackId(Item, SlotIndex, bStash);
}

float UPDTradeInventoryPanel::GetCellSize() const
{
	return FittedCellSize > 0.0f ? FittedCellSize : PDInventoryUI::GetPresentation(this).CellSize;
}

int32 UPDTradeInventoryPanel::GetColumns() const
{
	return FittedColumns > 0 ? FittedColumns : PDInventoryUI::GetPresentation(this).GridColumns;
}

int32 UPDTradeInventoryPanel::GetStashPage() const
{
	return InventoryModel ? InventoryModel->ViewData.StashPage : 0;
}

int32 UPDTradeInventoryPanel::GetStashPageCount() const
{
	return InventoryModel ? InventoryModel->ViewData.StashPageCount : 1;
}

void UPDTradeInventoryPanel::SetStashPage(const int32 Page)
{
	if (EnsureViewModel()->SetStashPage(Page) && StashScroll) StashScroll->ScrollToStart();
}

const UWidget* UPDTradeInventoryPanel::GetInventoryArea() const
{
	return InventoryScroll;
}

const UWidget* UPDTradeInventoryPanel::GetStashArea() const
{
	return StashScroll;
}

void UPDTradeInventoryPanel::FitInventoryHeight(const float PanelHeight)
{
	if (!InventoryArea)
	{
		return;
	}
	const float Ratio = FMath::Clamp(GetDefault<UPDInventoryUISettings>()->TradeInventoryMaxHeightRatio, 0.1f, 0.9f);
	FittedPanelHeight = PanelHeight;
	InventoryArea->SetMaxDesiredHeight(PanelHeight * Ratio);
}

void UPDTradeInventoryPanel::DrawGrids(const bool bStashOnly)
{
	if (!InventoryModel || !BagGrid || !StashGrid) return;
	const FPDTradeInventoryViewData& Data = InventoryModel->ViewData;
	const float CellSize = GetCellSize();
	if (!bStashOnly)
	{
		BagGrid->SetColumnOverride(GetColumns());
		BagGrid->RefreshViewData(Data.Bag, CellSize);
		if (BagTitle) BagTitle->SetText(Data.BagTitle);
	}
	StashGrid->SetColumnOverride(GetColumns());
	StashGrid->RefreshViewData(Data.Stash, CellSize);
	if (StashTitle) StashTitle->SetText(Data.StashTitle);
	if (StashTabs) StashTabs->SetPages(Data.StashPageCount, Data.StashPage);
	ApplySelection();
}

void UPDTradeInventoryPanel::ApplySelection()
{
	if (!InventoryModel) return;
	if (BagGrid) BagGrid->SetExternalSelection(InventoryModel->SelectedBagSlot);
	if (StashGrid) StashGrid->SetExternalSelection(InventoryModel->SelectedStashSlot);
}

void UPDTradeInventoryPanel::FitColumns(const float PanelWidth)
{
	// All containers use the same pitch. The authored screen scales as a whole;
	// stretching one grid to fill its panel would make shop and owned items differ.
	FittedPanelWidth = PanelWidth;
	FittedColumns = PDInventoryUI::GetPresentation(this).GridColumns;
	FittedCellSize = PDInventoryUI::GetPresentation(this).CellSize;
	DrawGrids();
	SetRenderOpacity(1.0f);
}

bool UPDTradeInventoryPanel::FindSlotAt(const FVector2D& ScreenPosition, EPDTradeDragSource& OutArea, int32& OutSlot) const
{
	// 격자는 칸 번호에 시작 칸(창고는 탭 시작 칸)을 더해 실제 칸을 돌려준다. 배낭 칸은 가방 칸 뒤 번호 그대로다.
	const auto Try = [&ScreenPosition, &OutArea, &OutSlot](const UPDInventorySlotGridWidget* Grid, const EPDTradeDragSource Area)
	{
		const int32 SlotIndex = Grid && Grid->IsVisible() ? Grid->GetSlotAtScreenPosition(ScreenPosition) : INDEX_NONE;
		if (SlotIndex == INDEX_NONE) return false;
		OutArea = Area;
		OutSlot = SlotIndex;
		return true;
	};
	// 스크롤에 가려진 가방 줄은 자리로는 창고 쪽과 겹친다. 보이는 영역 안의 칸만 인정한다.
	const auto InView = [&ScreenPosition](const UWidget* View)
	{
		return View && View->GetCachedGeometry().IsUnderLocation(ScreenPosition);
	};
	if (InView(InventoryScroll))
	{
		return Try(BagGrid, EPDTradeDragSource::Inventory);
	}
	return InView(StashScroll) && Try(StashGrid, EPDTradeDragSource::Stash);
}

void UPDTradeInventoryPanel::SetCommands(UPDInventoryCommandComponent* InCommands)
{
	EnsureViewModel()->SetCommands(InCommands);
}

bool UPDTradeInventoryPanel::SubmitMove(const EPDTradeDragSource SourceArea, const int32 SourceSlot,
	const EPDTradeDragSource TargetArea, const int32 TargetSlot)
{
	return InventoryModel && InventoryModel->SubmitMove(SourceArea, SourceSlot, TargetArea, TargetSlot);
}

bool UPDTradeInventoryPanel::NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	const UPDTradeDragDropOperation* Drag = Cast<UPDTradeDragDropOperation>(InOperation);
	if (!Drag)
	{
		return Super::NativeOnDrop(InGeometry, InDragDropEvent, InOperation);
	}
	EPDTradeDragSource TargetArea = EPDTradeDragSource::Inventory;
	int32 TargetSlot = INDEX_NONE;
	const bool bOnSlot = FindSlotAt(InDragDropEvent.GetScreenSpacePosition(), TargetArea, TargetSlot);
	if (Drag->Source == EPDTradeDragSource::Sale)
	{
		// 판매 칸에서 끌어 왔다. 판매에서 빼고, 다른 칸에 놓았으면 그 묶음을 그 칸으로 옮긴다.
		const FName StackId = Drag->StackId;
		OnSaleReturned.Broadcast(StackId);
		EPDTradeDragSource StackArea = EPDTradeDragSource::Inventory;
		int32 StackSlot = INDEX_NONE;
		if (bOnSlot && InventoryModel && InventoryModel->FindStack(StackId, StackArea, StackSlot))
		{
			SubmitMove(StackArea, StackSlot, TargetArea, TargetSlot);
		}
		return true;
	}
	return bOnSlot && InventoryModel && Drag->SourceModel.Get() == InventoryModel
		&& InventoryModel->SubmitDragMove(Drag->Source, Drag->SourceSlot, Drag->Item, Drag->SourceSession, TargetArea, TargetSlot);
}

UDragDropOperation* UPDTradeInventoryPanel::MakeDrag(const FPDItemInstance& Item, const int32 SlotIndex, const EPDTradeDragSource Area)
{
	// 타일이 그린 아이템은 판매 칸에 올린 수량을 뺀 것이다. 판매 칸에는 남은 수량을, 옮기기는 실제 묶음을 쓴다.
	FPDItemInstance SourceItem;
	uint64 Session;
	if (!InventoryModel || !InventoryModel->CaptureDrag(Area, SlotIndex, SourceItem, Session)
		|| SourceItem.InstanceId != Item.InstanceId || SourceItem.ItemId != Item.ItemId) return nullptr;
	UPDTradeDragDropOperation* Operation = NewObject<UPDTradeDragDropOperation>(this);
	Operation->StackId = MakeStackId(Item, SlotIndex, Area == EPDTradeDragSource::Stash);
	Operation->Quantity = FMath::Max(Item.Quantity, 1);
	Operation->Source = Area;
	Operation->SourceSlot = SlotIndex;
	Operation->Item = SourceItem;
	Operation->SourceModel = InventoryModel;
	Operation->SourceSession = Session;
	Operation->Pivot = EDragPivot::CenterCenter;
	if (const TSubclassOf<UPDInventoryItemWidget> ItemClass = PDInventoryUI::GetPresentation(this).ItemClass.LoadSynchronous())
	{
		UPDInventoryItemWidget* Visual = CreateWidget<UPDInventoryItemWidget>(this, ItemClass);
		Visual->Setup(nullptr, Item, SlotIndex, GetCellSize());
		Visual->MakeHitTestInvisibleRecursive();
		Operation->DefaultDragVisual = Visual;
	}
	return Operation;
}

UDragDropOperation* UPDTradeInventoryPanel::MakeBagDrag(const FPDItemInstance& Item, const int32 SlotIndex)
{
	return MakeDrag(Item, SlotIndex, EPDTradeDragSource::Inventory);
}

UDragDropOperation* UPDTradeInventoryPanel::MakeStashDrag(const FPDItemInstance& Item, const int32 SlotIndex)
{
	return MakeDrag(Item, SlotIndex, EPDTradeDragSource::Stash);
}

void UPDTradeInventoryPanel::HandleBagDoubleClick(const FPDItemInstance& Item, const int32 SlotIndex)
{
	OnStackChosen.Broadcast(MakeStackId(Item, SlotIndex), FMath::Max(Item.Quantity, 1));
}

void UPDTradeInventoryPanel::HandleStashDoubleClick(const FPDItemInstance& Item, const int32 SlotIndex)
{
	OnStackChosen.Broadcast(MakeStackId(Item, SlotIndex, true), FMath::Max(Item.Quantity, 1));
}
