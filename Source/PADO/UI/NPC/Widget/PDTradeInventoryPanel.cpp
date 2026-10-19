// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Widget/PDTradeInventoryPanel.h"

#include "Blueprint/WidgetTree.h"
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

namespace PDTradeInventory
{
	/** 탭 줄과 창고 격자 사이 간격이다. */
	constexpr float StashTabsSpacing = 4.0f;

	UScrollBox* MakeScroll(UWidgetTree& Tree, const FName Name)
	{
		// 스크롤 막대는 늘 자리를 차지하게 둔다(나타났다 사라지며 칸 너비가 바뀌지 않게). 가방·창고 칸 너비도 같아진다.
		UScrollBox* Scroll = Tree.ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), Name);
		Scroll->SetAlwaysShowScrollbar(true);
		return Scroll;
	}
}

TSharedRef<SWidget> UPDTradeInventoryPanel::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		// 위: 가방·배낭(최대 높이까지 커지고 넘치면 스크롤). 아래: 창고(남은 높이, 따로 스크롤).
		UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TradeInventoryRoot"));
		WidgetTree->RootWidget = Root;
		InventoryArea = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("TradeInventoryArea"));
		Root->AddChildToVerticalBox(InventoryArea);
		InventoryScroll = PDTradeInventory::MakeScroll(*WidgetTree, TEXT("TradeInventoryScroll"));
		InventoryArea->AddChild(InventoryScroll);
		Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TradeInventoryBody"));
		InventoryScroll->AddChild(Body);

		// 인벤토리 화면과 같은 칸·격자 클래스다(Project Settings > Game > PADO Inventory UI).
		const UPDInventoryUISettings* Settings = GetDefault<UPDInventoryUISettings>();
		const TSubclassOf<UPDInventorySectionWidget> SectionClass = Settings->SectionWidgetClass.LoadSynchronous();
		const TSubclassOf<UPDInventorySlotGridWidget> GridClass = Settings->SlotGridWidgetClass.LoadSynchronous();
		if (SectionClass && GridClass)
		{
			const FPDItemTileDrag BagDrag = FPDItemTileDrag::CreateUObject(this, &ThisClass::MakeBagDrag);
			const FPDItemTileAction BagDoubleClick = FPDItemTileAction::CreateUObject(this, &ThisClass::HandleBagDoubleClick);
			BagSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
			BagGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
			BagGrid->SetExternalItemHandlers(BagDrag, BagDoubleClick);
			BagSection->SetContent(BagGrid);
			Body->AddChildToVerticalBox(BagSection);

			// 창고: 제목·탭 줄은 고정하고, 그 아래 지금 탭의 칸만 스크롤 안에 그린다.
			StashSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
			UVerticalBox* StashBody = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TradeStashBody"));
			StashTabs = CreateWidget<UPDStashPageTabsWidget>(this, UPDStashPageTabsWidget::StaticClass());
			StashTabs->OnPageChosen.AddUObject(this, &ThisClass::SetStashPage);
			StashBody->AddChildToVerticalBox(StashTabs)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, PDTradeInventory::StashTabsSpacing));
			StashScroll = PDTradeInventory::MakeScroll(*WidgetTree, TEXT("TradeStashScroll"));
			StashBody->AddChildToVerticalBox(StashScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			StashGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
			StashGrid->SetExternalItemHandlers(FPDItemTileDrag::CreateUObject(this, &ThisClass::MakeStashDrag),
				FPDItemTileAction::CreateUObject(this, &ThisClass::HandleStashDoubleClick));
			StashScroll->AddChild(StashGrid);
			StashSection->SetContent(StashBody);
			Root->AddChildToVerticalBox(StashSection)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			// 이 창고 칸만 내용 자리(Panel_Content)가 남은 높이를 채우게 한다. 제목 등 나머지 줄은 제 높이만 쓴다.
			const UPanelWidget* ContentHolder = StashBody->GetParent();
			const UPanelWidget* SectionRoot = ContentHolder ? ContentHolder->GetParent() : nullptr;
			if (SectionRoot && Cast<UVerticalBoxSlot>(ContentHolder->Slot))
			{
				for (UPanelSlot* RowSlot : SectionRoot->GetSlots())
				{
					if (UVerticalBoxSlot* Row = Cast<UVerticalBoxSlot>(RowSlot))
					{
						Row->SetSize(FSlateChildSize(Row->Content.Get() == ContentHolder ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic));
					}
				}
			}
			else
			{
				UE_LOG(LogPDUI, Warning, TEXT("NPC inventory panel: stash section content is not in a vertical box. The stash will not fill the remaining height."));
			}
		}
		else
		{
			UE_LOG(LogPDUI, Warning, TEXT("NPC inventory panel: inventory section or grid widget class is not set."));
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
	return FittedCellSize > 0.0f ? FittedCellSize : GetDefault<UPDInventoryUISettings>()->CellSize;
}

int32 UPDTradeInventoryPanel::GetColumns() const
{
	return FittedColumns > 0 ? FittedColumns : GetDefault<UPDInventoryUISettings>()->GridColumns;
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
	if (Target && Model && Model->bSnapshotKnown)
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
		BagSection->SetSectionTitle(PDInventoryUI::GetText(TEXT("Bag.Loading")));
		return;
	}

	const float CellSize = GetCellSize();
	for (UPDInventorySlotGridWidget* Grid : {BagGrid.Get(), StashGrid.Get()})
	{
		Grid->SetColumnOverride(GetColumns());
	}
	// 메고 있는 배낭 칸은 가방 격자에 줄로 이어 붙는다.
	BagGrid->RefreshCarried(*Target, CellSize, &ReservedBag);
	BagSection->SetSectionTitle(PDInventoryUI::MakeBagTitle(*Target));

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
	StashSection->SetSectionTitle(FText::Format(PDInventoryUI::GetText(TEXT("Stash.TradeTitle")),
		FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")), FText::AsNumber(Stash.GetUsedSlotCount()), FText::AsNumber(Stash.GetSlotCapacity()))));
}

void UPDTradeInventoryPanel::FitColumns(const float PanelWidth)
{
	if (!BagSection || !BagGrid)
	{
		return;
	}
	const FGeometry& SectionGeometry = BagSection->GetCachedGeometry();
	const FGeometry& GridGeometry = BagGrid->GetCachedGeometry();
	const float Scale = GridGeometry.Scale;
	const float SectionWidth = SectionGeometry.GetAbsoluteSize().X;
	if (Scale <= 0.0f || SectionWidth <= 0.0f || GridGeometry.GetAbsoluteSize().X <= 0.0f)
	{
		return;
	}

	// 칸 테두리의 왼쪽 여백만큼 오른쪽도 남기고, 나머지를 설정 칸 크기에 가까운 칸으로 빈틈없이 나눈다.
	const float Inset = GridGeometry.GetAbsolutePosition().X - SectionGeometry.GetAbsolutePosition().X;
	const float Available = (SectionWidth - 2.0f * FMath::Max(Inset, 0.0f)) / Scale;
	int32 Columns = 0;
	float Fitted = 0.0f;
	if (!PDInventoryUI::FitCellsToWidth(Available, Columns, Fitted))
	{
		return;
	}
	UE_LOG(LogPDUI, Verbose, TEXT("NPC inventory grid: %d columns x %.1f (panel %.0f, section %.0f, inset %.1f, available %.1f)."),
		Columns, Fitted, PanelWidth, SectionWidth / Scale, Inset / Scale, Available);
	FittedPanelWidth = PanelWidth;
	FittedColumns = Columns;
	FittedCellSize = Fitted;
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
	if (const TSubclassOf<UPDInventoryItemWidget> ItemClass = GetDefault<UPDInventoryUISettings>()->ItemWidgetClass.LoadSynchronous())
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
