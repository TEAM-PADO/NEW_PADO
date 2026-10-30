// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Widget/PDTradeInventoryPanel.h"

#include "Blueprint/WidgetTree.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UObject/ConstructorHelpers.h"
#include "CommonTextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySectionWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/PDUILog.h"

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
	InventoryArea = Cast<USizeBox>(GetWidgetFromName(TEXT("TradeInventoryArea")));
	InventoryScroll = Cast<UScrollBox>(GetWidgetFromName(TEXT("TradeInventoryScroll")));
	Body = Cast<UVerticalBox>(GetWidgetFromName(TEXT("TradeInventoryBody")));
	BagSection = Cast<UPanelWidget>(GetWidgetFromName(TEXT("BagFrame")));
	StashSection = Cast<UPanelWidget>(GetWidgetFromName(TEXT("StashFrame")));
	BagTitle = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("BagTitle")));
	StashTitle = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("StashTitle")));
	StashScroll = Cast<UScrollBox>(GetWidgetFromName(TEXT("TradeStashScroll")));
	auto* TabsHost = Cast<USizeBox>(GetWidgetFromName(TEXT("StashTabsHost")));
	const auto GridClass = PDInventoryUI::GetPresentation(this).GridClass.LoadSynchronous();
	if (!BagGrid && Body && StashScroll && TabsHost && GridClass)
	{
		BagGrid = CreateWidget<UPDInventorySlotGridWidget>(this,GridClass);
		BagGrid->SetExternalItemHandlers(FPDItemTileDrag::CreateUObject(this,&ThisClass::MakeBagDrag),FPDItemTileAction::CreateUObject(this,&ThisClass::HandleBagDoubleClick),
			FPDItemTileAction::CreateWeakLambda(this,[this](const FPDItemInstance& Item,int32 SlotIndex) { if (bDirectSelection) OnStackChosen.Broadcast(MakeStackId(Item,SlotIndex),1); }));
		Body->AddChildToVerticalBox(BagGrid);
		StashGrid = CreateWidget<UPDInventorySlotGridWidget>(this,GridClass);
		StashGrid->SetExternalItemHandlers(FPDItemTileDrag::CreateUObject(this,&ThisClass::MakeStashDrag),FPDItemTileAction::CreateUObject(this,&ThisClass::HandleStashDoubleClick),
			FPDItemTileAction::CreateWeakLambda(this,[this](const FPDItemInstance& Item,int32 SlotIndex) { if (bDirectSelection) OnStackChosen.Broadcast(MakeStackId(Item,SlotIndex,true),1); }));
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
	Bind(Inventory.IsValid() ? Inventory.Get() : UPDInventoryComponent::FindForPawn(GetOwningPlayerPawn()));
}

void UPDTradeInventoryPanel::NativeDestruct()
{
	Unbind();
	UnbindTrade();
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

void UPDTradeInventoryPanel::SetInventory(UPDInventoryComponent* InInventory)
{
	// 화면에 붙기 전이면 격자가 아직 없어 그리기는 건너뛰고, 붙을 때 다시 그린다.
	Bind(InInventory);
}

void UPDTradeInventoryPanel::SetTradeViewModel(UPDTradeViewModel* InModel)
{
	UnbindTrade();
	TradeModel = InModel;
	if (InModel)
	{
		InModel->AddFieldValueChangedDelegate(UPDTradeViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleTradeChanged));
	}
	if (UpdateReserved())
	{
		DrawGrids();
	}
}

void UPDTradeInventoryPanel::UnbindTrade()
{
	if (UPDTradeViewModel* Model = TradeModel.Get())
	{
		Model->RemoveAllFieldValueChangedDelegates(this);
	}
	TradeModel.Reset();
}

FName UPDTradeInventoryPanel::MakeStackId(const FPDItemInstance& Item, const int32 SlotIndex, const bool bStash)
{
	if (Item.InstanceId.IsValid())
	{
		return FName(*Item.InstanceId.ToString(EGuidFormats::Digits));
	}
	return bStash ? FName(*FString::Printf(TEXT("Stash.%d"), SlotIndex)) : FName(*FString::Printf(TEXT("Slot.%d"), SlotIndex));
}

float UPDTradeInventoryPanel::GetCellSize() const
{
	return FittedCellSize > 0.0f ? FittedCellSize : PDInventoryUI::GetPresentation(this).CellSize;
}

int32 UPDTradeInventoryPanel::GetColumns() const
{
	return FittedColumns > 0 ? FittedColumns : PDInventoryUI::GetPresentation(this).GridColumns;
}

int32 UPDTradeInventoryPanel::GetStashPageCount() const
{
	const UPDInventoryComponent* Target = Inventory.Get();
	return Target ? UPDStashPageTabsWidget::GetPageCount(*Target) : 1;
}

void UPDTradeInventoryPanel::SetStashPage(const int32 Page)
{
	const int32 Clamped = FMath::Clamp(Page, 0, GetStashPageCount() - 1);
	if (Clamped != StashPage)
	{
		StashPage = Clamped;
		DrawGrids();
		if (StashScroll)
		{
			StashScroll->ScrollToStart();
		}
	}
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

void UPDTradeInventoryPanel::Bind(UPDInventoryComponent* InInventory)
{
	Unbind();
	Inventory = InInventory;
	if (InInventory)
	{
		InInventory->OnInventoryChanged.AddDynamic(this, &ThisClass::HandleInventoryChanged);
	}
	HandleInventoryChanged();
}

void UPDTradeInventoryPanel::Unbind()
{
	if (UPDInventoryComponent* Bound = Inventory.Get())
	{
		Bound->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleInventoryChanged);
	}
}

void UPDTradeInventoryPanel::HandleInventoryChanged()
{
	// 판매 목록을 먼저 갱신해야(사라진 묶음은 판매 칸에서 빠짐) 빠져 보이는 수량이 맞는다.
	if (const UPDInventoryComponent* Target = Inventory.Get())
	{
		OnInventoryChanged.Broadcast(*Target);
	}
	UpdateReserved();
	DrawGrids();
}

void UPDTradeInventoryPanel::HandleTradeChanged(UObject* Object, UE::FieldNotification::FFieldId Field)
{
	if (bDirectSelection && BagGrid && StashGrid)
	{
		EPDTradeDragSource Area = EPDTradeDragSource::Inventory;
		int32 SourceSlot = INDEX_NONE;
		const UPDTradeViewModel* Model = TradeModel.Get();
		if (Model && Model->Mode == EPDTradeMode::Sell && Model->SellLines.Num() == 1) FindStack(Model->SellLines[0].EntryId, Area, SourceSlot);
		BagGrid->SetExternalSelection(Area == EPDTradeDragSource::Inventory ? SourceSlot : INDEX_NONE);
		StashGrid->SetExternalSelection(Area == EPDTradeDragSource::Stash ? SourceSlot : INDEX_NONE);
	}
	if (UpdateReserved())
	{
		DrawGrids();
	}
}

bool UPDTradeInventoryPanel::UpdateReserved()
{
	TMap<int32, int32> NextBag;
	TMap<int32, int32> NextStash;
	const UPDInventoryComponent* Target = Inventory.Get();
	const UPDTradeViewModel* Model = TradeModel.Get();
	if (Target && Model && Model->bSnapshotKnown && !bDirectSelection)
	{
		const auto Collect = [Model](const TArray<FPDItemContainerEntry>& Entries, const bool bStash, TMap<int32, int32>& Out)
		{
			for (const FPDItemContainerEntry& Entry : Entries)
			{
				const FName StackId = MakeStackId(Entry.Item, Entry.SlotIndex, bStash);
				if (const FPDTradeLine* Line = Model->SellLines.FindByPredicate([StackId](const FPDTradeLine& Candidate) { return Candidate.EntryId == StackId; }))
				{
					Out.Add(Entry.SlotIndex, Line->Quantity);
				}
			}
		};
		Collect(Target->GetContainer().GetEntries(), false, NextBag);
		Collect(Target->GetStash().GetEntries(), true, NextStash);
	}
	if (NextBag.OrderIndependentCompareEqual(ReservedBag) && NextStash.OrderIndependentCompareEqual(ReservedStash))
	{
		return false;
	}
	ReservedBag = MoveTemp(NextBag);
	ReservedStash = MoveTemp(NextStash);
	return true;
}

void UPDTradeInventoryPanel::DrawGrids()
{
	if (!BagSection || !BagGrid || !StashSection || !StashGrid)
	{
		return;
	}
	const UPDInventoryComponent* Target = Inventory.Get();
	if (!Target)
	{
		BagTitle->SetText(PDInventoryUI::GetText(TEXT("Bag.Loading")));
		return;
	}

	const float CellSize = GetCellSize();
	for (UPDInventorySlotGridWidget* Grid : {BagGrid.Get(), StashGrid.Get()})
	{
		Grid->SetColumnOverride(GetColumns());
	}
	// 메고 있는 배낭 칸은 가방 격자에 줄로 이어 붙는다.
	BagGrid->RefreshCarried(*Target, CellSize, &ReservedBag);
	BagTitle->SetText(PDInventoryUI::MakeBagTitle(*Target));

	const FPDItemContainer& Stash = Target->GetStash();
	StashPage = FMath::Clamp(StashPage, 0, GetStashPageCount() - 1);
	if (StashTabs)
	{
		StashTabs->SetPages(GetStashPageCount(), StashPage);
	}
	int32 First = 0;
	int32 Count = 0;
	UPDStashPageTabsWidget::GetPageRange(*Target, StashPage, First, Count);
	StashGrid->RefreshStashPage(*Target, CellSize, First, Count, &ReservedStash);
	StashTitle->SetText(FText::Format(PDInventoryUI::GetText(TEXT("Stash.TradeTitle")),
		FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")), FText::AsNumber(Stash.GetUsedSlotCount()), FText::AsNumber(Stash.GetSlotCapacity()))));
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

const FPDItemContainerEntry* UPDTradeInventoryPanel::FindEntry(const EPDTradeDragSource Area, const int32 SlotIndex) const
{
	const UPDInventoryComponent* Target = Inventory.Get();
	if (!Target || SlotIndex == INDEX_NONE || Area == EPDTradeDragSource::Sale)
	{
		return nullptr;
	}
	const TArray<FPDItemContainerEntry>& Entries = Area == EPDTradeDragSource::Stash ? Target->GetStash().GetEntries() : Target->GetContainer().GetEntries();
	return Entries.FindByPredicate([SlotIndex](const FPDItemContainerEntry& Entry) { return Entry.SlotIndex == SlotIndex; });
}

bool UPDTradeInventoryPanel::FindStack(const FName StackId, EPDTradeDragSource& OutArea, int32& OutSlot) const
{
	const UPDInventoryComponent* Target = Inventory.Get();
	if (!Target)
	{
		return false;
	}
	for (const bool bStash : {false, true})
	{
		for (const FPDItemContainerEntry& Entry : bStash ? Target->GetStash().GetEntries() : Target->GetContainer().GetEntries())
		{
			if (MakeStackId(Entry.Item, Entry.SlotIndex, bStash) == StackId)
			{
				OutArea = bStash ? EPDTradeDragSource::Stash : EPDTradeDragSource::Inventory;
				OutSlot = Entry.SlotIndex;
				return true;
			}
		}
	}
	return false;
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
	Commands = InCommands;
}

UPDInventoryCommandComponent* UPDTradeInventoryPanel::FindCommands() const
{
	return Commands.IsValid() ? Commands.Get() : UPDInventoryCommandComponent::FindForPawn(GetOwningPlayerPawn());
}

bool UPDTradeInventoryPanel::SubmitMove(const EPDTradeDragSource SourceArea, const int32 SourceSlot,
	const EPDTradeDragSource TargetArea, const int32 TargetSlot)
{
	if (SourceArea == TargetArea && SourceSlot == TargetSlot)
	{
		return true;
	}
	UPDInventoryCommandComponent* CommandSender = FindCommands();
	const FPDItemContainerEntry* Source = FindEntry(SourceArea, SourceSlot);
	if (!CommandSender || !Source || TargetSlot == INDEX_NONE || SourceArea == EPDTradeDragSource::Sale || TargetArea == EPDTradeDragSource::Sale)
	{
		return false;
	}
	const FPDItemContainerEntry* Occupant = FindEntry(TargetArea, TargetSlot);
	const bool bMerge = Occupant && PDInventoryUI::CanMergeStacks(this, Source->Item, Occupant->Item);
	const bool bSourceStash = SourceArea == EPDTradeDragSource::Stash;
	const bool bTargetStash = TargetArea == EPDTradeDragSource::Stash;

	// 인벤토리 화면과 같은 규칙이다. 같은 칸끼리는 이동·합치기·자리 바꾸기, 가방↔창고는 넣기·꺼내기(서버가 빈 칸·합치기를 정한다).
	FPDInventoryCommand Command;
	Command.SourceSlot = SourceSlot;
	Command.ExpectedSourceId = Source->Item.InstanceId;
	Command.ExpectedSourceQuantity = Source->Item.Quantity;
	Command.TargetSlot = TargetSlot;
	if (bSourceStash == bTargetStash)
	{
		Command.Type = !Occupant ? (bSourceStash ? EPDInventoryCommandType::MoveInStash : EPDInventoryCommandType::Move)
			: bMerge ? (bSourceStash ? EPDInventoryCommandType::MergeInStash : EPDInventoryCommandType::Merge)
			: (bSourceStash ? EPDInventoryCommandType::SwapInStash : EPDInventoryCommandType::Swap);
		Command.ExpectedTargetId = Occupant ? Occupant->Item.InstanceId : FGuid();
	}
	else
	{
		Command.Type = bSourceStash ? EPDInventoryCommandType::TakeFromStash : EPDInventoryCommandType::PutIntoStash;
	}
	CommandSender->SubmitCommand(Command);
	return true;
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
		if (bOnSlot && FindStack(StackId, StackArea, StackSlot))
		{
			SubmitMove(StackArea, StackSlot, TargetArea, TargetSlot);
		}
		return true;
	}
	return bOnSlot && SubmitMove(Drag->Source, Drag->SourceSlot, TargetArea, TargetSlot);
}

UDragDropOperation* UPDTradeInventoryPanel::MakeDrag(const FPDItemInstance& Item, const int32 SlotIndex, const EPDTradeDragSource Area)
{
	// 타일이 그린 아이템은 판매 칸에 올린 수량을 뺀 것이다. 판매 칸에는 남은 수량을, 옮기기는 실제 묶음을 쓴다.
	UPDTradeDragDropOperation* Operation = NewObject<UPDTradeDragDropOperation>(this);
	Operation->StackId = MakeStackId(Item, SlotIndex, Area == EPDTradeDragSource::Stash);
	Operation->Quantity = FMath::Max(Item.Quantity, 1);
	Operation->Source = Area;
	Operation->SourceSlot = SlotIndex;
	Operation->Item = Item;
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
