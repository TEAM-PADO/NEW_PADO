#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/PDServiceNPC.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"

#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/NPC/Widget/PDTradeInventoryPanel.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/PDNPCButtonStyle.h"
#include "UI/NPC/PDNPCPanel.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/SceneComponent.h"
#include "InputCoreTypes.h"

namespace PDNPCTrade
{
	/** 판매 칸에 그린 내용(칸·묶음·수량)이 같은지다. 같으면 타일을 다시 만들지 않는다. */
	bool SameEntries(const TArray<FPDItemContainerEntry>& A, const TArray<FPDItemContainerEntry>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (A[Index].SlotIndex != B[Index].SlotIndex || A[Index].Item.InstanceId != B[Index].Item.InstanceId ||
				A[Index].Item.ItemId != B[Index].Item.ItemId || A[Index].Item.Quantity != B[Index].Item.Quantity)
			{
				return false;
			}
		}
		return true;
	}
}

namespace
{
	FText TradeText(const TCHAR* Key) { return UPDTradeViewModel::Text(Key); }

	const EPDServiceTab AllServiceTabs[] = {
		EPDServiceTab::Trade, EPDServiceTab::Craft, EPDServiceTab::Quest, EPDServiceTab::CoreCraft, EPDServiceTab::Upgrade};

	/** 화면 전환기 순서다. 제작·코어 제작·연구는 연결 전까지 준비 중 화면 하나를 같이 쓴다. 대화는 NPC를 처음 열 때의 화면이다. */
	constexpr int32 TradePageIndex = 0;
	constexpr int32 QuestPageIndex = 1;
	constexpr int32 PendingPageIndex = 2;
	constexpr int32 DialogPageIndex = 3;

	const TCHAR* TabKey(const EPDServiceTab Tab)
	{
		switch (Tab)
		{
		case EPDServiceTab::Craft:
			return TEXT("Tab.Craft");
		case EPDServiceTab::Quest:
			return TEXT("Tab.Quest");
		case EPDServiceTab::CoreCraft:
			return TEXT("Tab.CoreCraft");
		case EPDServiceTab::Upgrade:
			return TEXT("Tab.Upgrade");
		default:
			return TEXT("Tab.Trade");
		}
	}

	/** 구매 목록 탭 순서다(UI 문서 §5). */
	const EPDShopTab ShopTabs[] = {EPDShopTab::Other, EPDShopTab::Weapon, EPDShopTab::Ammo, EPDShopTab::Gear, EPDShopTab::Consumable};

	const TCHAR* ShopTabKey(const EPDShopTab Tab)
	{
		switch (Tab)
		{
		case EPDShopTab::Ammo: return TEXT("Shop.Tab.Ammo");
		case EPDShopTab::Gear: return TEXT("Shop.Tab.Gear");
		case EPDShopTab::Consumable: return TEXT("Shop.Tab.Consumable");
		default: return TEXT("Shop.Tab.Weapon");
		}
	}
}

UPDNPCTradeWidget::UPDNPCTradeWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bIsBackHandler = true;
	InventoryPresentation = GetDefault<UPDInventoryUISettings>()->TradePresentation;
	bApplyUITheme = false;
	InputMode = EPDUIInputMode::Menu;
	ViewModelClass = UPDTradeViewModel::StaticClass();
	NPCPanelClass = UPDNPCPanel::StaticClass();
	NPCButtonStyle = UPDNPCButtonStyle::StaticClass();
	NPCPrimaryButtonStyle = UPDNPCPrimaryButtonStyle::StaticClass();
	static ConstructorHelpers::FClassFinder<UUserWidget> CraftLayout(TEXT("/Game/PADO/UI/NPC/WBP_NPCCraftView"));
	if (CraftLayout.Succeeded()) CraftViewClass = CraftLayout.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ShellViewClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCShell"));
	if (ShellViewClassAsset.Succeeded()) ShellViewClass = ShellViewClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> QuestViewClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCQuestView"));
	if (QuestViewClassAsset.Succeeded()) QuestViewClass = QuestViewClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ResearchViewClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchView"));
	if (ResearchViewClassAsset.Succeeded()) ResearchViewClass = ResearchViewClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ResearchTrackClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchTrack"));
	if (ResearchTrackClassAsset.Succeeded()) ResearchTrackClass = ResearchTrackClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ResearchStageRowClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchStageRow"));
	if (ResearchStageRowClassAsset.Succeeded()) ResearchStageRowClass = ResearchStageRowClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> ListEntryClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCListEntry"));
	if (ListEntryClassAsset.Succeeded()) ListEntryClass = ListEntryClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UUserWidget> TextRowClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCTextRow"));
	if (TextRowClassAsset.Succeeded()) TextRowClass = TextRowClassAsset.Class;
	static ConstructorHelpers::FClassFinder<UPDTradeItemButton> TradeItemClassAsset(TEXT("/Game/PADO/UI/NPC/WBP_NPCTradeItem"));
	if (TradeItemClassAsset.Succeeded()) TradeItemClass = TradeItemClassAsset.Class;
	// 빈 곳을 눌러도 초점이 창에 남아야 Q·E 탭 이동이 여기로 온다.
	SetIsFocusable(true);
}

TOptional<FUIInputConfig> UPDNPCTradeWidget::GetDesiredInputConfig() const
{
	FUIInputConfig Config(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
	Config.bIgnoreMoveInput = true;
	Config.bIgnoreLookInput = true;
	return Config;
}

void UPDNPCTradeWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			ViewModel = Cast<UPDTradeViewModel>(UI->FindOrCreateViewModel(ViewModelClass));
		}
	}
	if (ViewModel)
	{
		ViewModel->AddFieldValueChangedDelegate(UPDTradeViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleStateChanged));
	}
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			ServiceViewModel = UI->FindOrCreateViewModel<UPDServiceViewModel>();
		}
	}
	if (ServiceViewModel)
	{
		// 창을 새로 열면 앞선 NPC의 결과 문구는 지운다(처리 중이면 남는다).
		ServiceViewModel->ClearStatus();
		ServiceViewModel->AddFieldValueChangedDelegate(UPDServiceViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleStateChanged));
	}
	bServiceLocked = false;
	RenderedSnapshotRevision = -1;
	if (InventoryWidget) InventoryHost->SetContent(InventoryWidget);
	if (QuestWidget) QuestHost->SetContent(QuestWidget);
	Render();
}

void UPDNPCTradeWidget::NativeDestruct()
{
	StopArtisanCamera();
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = nullptr;
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (ServiceViewModel) ServiceViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UPDNPCTradeWidget::NativeOnDeactivated()
{
	StopArtisanCamera();
	// CommonUI may keep a deactivated widget's Slate tree alive in its pool.
	// Release the local draft before external OnDeactivated handlers can reuse the screen.
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = nullptr;
	Super::NativeOnDeactivated();
}

void UPDNPCTradeWidget::HandleStateChanged(UObject*, UE::FieldNotification::FFieldId)
{
	Render();
}

void UPDNPCTradeWidget::SetInventoryWidget(UUserWidget* Widget)
{
	if (Widget && (Widget == this || Widget->GetOwningLocalPlayer() != GetOwningLocalPlayer())) return;
	InventoryWidget = Widget;
	if (InventoryHost) InventoryHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : InventoryFallback.Get());
	if (UWidget* Hint = PDNPCDesigner::FindWidget(this, TEXT("InventoryHint"))) Hint->SetVisibility(ESlateVisibility::Collapsed);
}

void UPDNPCTradeWidget::SetQuestWidget(UUserWidget* Widget)
{
	if (Widget && (Widget == this || Widget->GetOwningLocalPlayer() != GetOwningLocalPlayer())) return;
	QuestWidget = Widget;
	if (QuestHost) QuestHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : QuestFallback.Get());
}

bool UPDNPCTradeWidget::RegisterSale(FName StackId, int32 Quantity)
{
	if (!ViewModel || IsBusy()) return false;
	SelectedSaleId = StackId;
	return ViewModel->AddSellItem(StackId, Quantity);
}

bool UPDNPCTradeWidget::SellFromInventory(FName StackId, int32 Quantity, int32 TargetSlot)
{
	if (!ViewModel || IsBusy() || !ServiceTabs.Contains(EPDServiceTab::Trade)) return false;
	if (PDNPCDesigner::FindWidget(this, TEXT("TradeCombinedBody")))
	{
		const FPDTradeItem* Stack = ViewModel->FindStack(StackId);
		if (!Stack || !Stack->bCanTrade || Quantity < 1 || Quantity > Stack->AvailableQuantity) return false;
		if (ActiveTab != EPDServiceTab::Trade) ShowServiceTab(EPDServiceTab::Trade);
		bOfferPinned = false;
		PreviewOfferId = NAME_None;
		ViewModel->ResetDraft();
		ViewModel->SetMode(EPDTradeMode::Sell);
		return RegisterSale(StackId, Quantity);
	}
	if (ActiveTab != EPDServiceTab::Trade) ShowServiceTab(EPDServiceTab::Trade);
	if (ViewModel->Mode != EPDTradeMode::Sell) ViewModel->SetMode(EPDTradeMode::Sell);
	// 놓은 판매 칸이 비어 있으면 그 칸에 둔다. 다른 묶음이 있으면 앞의 빈 칸이다.
	const FName* Occupant = TargetSlot != INDEX_NONE ? SaleSlots.FindKey(TargetSlot) : nullptr;
	if (TargetSlot >= 0 && TargetSlot < UPDTradeViewModel::SellSlotCount && (!Occupant || *Occupant == StackId))
	{
		SaleSlots.Add(StackId, TargetSlot);
	}
	// 이미 판매 칸에 있으면 남은 수량만 더한다. 다 올렸으면 그 칸을 고르기만 한다.
	const auto* Stack = ViewModel->FindStack(StackId);
	const auto* Line = ViewModel->SellLines.FindByPredicate([StackId](const auto& Entry) { return Entry.EntryId == StackId; });
	const int32 Remaining = Stack ? Stack->AvailableQuantity - (Line ? Line->Quantity : 0) : Quantity;
	const int32 ToAdd = FMath::Min(Quantity, Remaining);
	if (Line && ToAdd <= 0)
	{
		SelectedSaleId = StackId;
		Render();
		return true;
	}
	return RegisterSale(StackId, FMath::Max(ToAdd, 1));
}

void UPDNPCTradeWidget::NativeOnDragEnter(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	Super::NativeOnDragEnter(Geometry, Event, Operation);
	// 가방에서 끌기 시작하면 판매 칸이 보이게 판매로 바꾼다.
	if (Cast<UPDTradeDragDropOperation>(Operation) && ActiveTab == EPDServiceTab::Trade && ViewModel && !IsBusy() &&
		ViewModel->Mode != EPDTradeMode::Sell)
	{
		ViewModel->SetMode(EPDTradeMode::Sell);
	}
}

void UPDNPCTradeWidget::BuildInventoryFallback()
{
	if (!InventoryGrid || InventoryWidget) return;
	InventoryGrid->ClearChildren();
	if (!ViewModel || !ViewModel->bSnapshotKnown || !TradeItemClass) return;
	int32 Index = 0;
	for (const auto& Stack : ViewModel->Snapshot.SellableStacks)
	{
		auto* Tile = CreateWidget<UPDTradeItemButton>(this, TradeItemClass);
		Tile->SetEntry(Stack, Stack.AvailableQuantity, true);
		const bool bCanSell = Stack.bCanTrade && Stack.AvailableQuantity > 0;
		Tile->SetIsEnabled(!IsBusy() && (ViewModel->Mode == EPDTradeMode::Buy || bCanSell));
		Tile->SetIsInteractionEnabled(ViewModel->Mode == EPDTradeMode::Sell && bCanSell);
		Tile->OnClicked().AddWeakLambda(this, [this, Id = Stack.EntryId] { RegisterSale(Id); });
		InventoryGrid->AddChildToUniformGrid(Tile, Index / FMath::Max(FallbackInventoryColumns, 1), Index % FMath::Max(FallbackInventoryColumns, 1)); ++Index;
	}
}

void UPDNPCTradeWidget::BuildItemLists()
{
	if (!OfferGrid) return;
	if (!ViewModel || !ViewModel->bSnapshotKnown)
	{
		OfferGrid->ClearChildren();
		RenderedOfferIndices.Reset();
		PreviewOfferTile.Reset();
		RenderedSnapshotRevision = -1;
		BuildInventoryFallback();
	}
	else if (RenderedSnapshotRevision != ViewModel->Snapshot.Revision || RenderedShopId != ViewModel->Snapshot.ShopId || RenderedMode != ViewModel->Mode
		|| RenderedShopTab != ActiveShopTab)
	{
		const TArray<FPDTradeItem>& Offers = ViewModel->Snapshot.Offers;
		const bool bTabs = HasShopTabs();
		const auto HasTab = [&Offers](EPDShopTab Tab) { return Offers.ContainsByPredicate([Tab](const FPDTradeItem& Offer) { return Offer.ShopTab == Tab; }); };
		if (bTabs && ActiveShopTab != EPDShopTab::Other && RenderedShopId != ViewModel->Snapshot.ShopId && !HasTab(ActiveShopTab))
		{
			// 상점을 처음 열 때 고른 탭이 비어 있으면 품목이 있는 첫 탭을 연다. 직접 고른 빈 탭은 그대로 둔다.
			for (const EPDShopTab Tab : ShopTabs) if (HasTab(Tab)) { ActiveShopTab = Tab; break; }
		}
		OfferGrid->ClearChildren();
		RenderedOfferIndices.Reset();
		PreviewOfferTile.Reset();
		for (int32 OfferIndex = 0; OfferIndex < Offers.Num(); ++OfferIndex)
		{
			const FPDTradeItem& Offer = Offers[OfferIndex];
			if (bTabs && ActiveShopTab != EPDShopTab::Other && Offer.ShopTab != ActiveShopTab) continue;
			if (!TradeItemClass) continue;
			auto* Tile = CreateWidget<UPDTradeItemButton>(this, TradeItemClass);
			Tile->SetEntry(Offer, Offer.AvailableQuantity);
			Tile->SetMinimalOffer();
			const TWeakObjectPtr<UPDTradeItemButton> WeakTile(Tile);
			Tile->OnHovered().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PreviewOffer(Id, WeakTile.Get()); });
			Tile->OnFocusReceived().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PreviewOffer(Id, WeakTile.Get(), true); });
			Tile->OnClicked().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PinOffer(Id, WeakTile.Get()); });
			if (PreviewOfferId == Offer.EntryId) PreviewOfferTile = Tile;
			const int32 Index = RenderedOfferIndices.Add(OfferIndex);
			OfferGrid->AddChildToUniformGrid(Tile, Index / FMath::Max(OfferColumns, 1), Index % FMath::Max(OfferColumns, 1));
		}
		RenderedSnapshotRevision = ViewModel->Snapshot.Revision;
		RenderedShopId = ViewModel->Snapshot.ShopId;
		RenderedMode = ViewModel->Mode;
		RenderedShopTab = ActiveShopTab;
		BuildInventoryFallback();
	}
	const bool bShopTabs = HasShopTabs();
	if (bShopTabs && !bReconcilingShopSelection && ViewModel && !IsBusy())
	{
		// 고른 품목이 지금 탭에 없으면 탭의 첫 품목을 고르고, 빈 탭이면 비운다. 보이지 않는 품목을 사지 않게 한다.
		const FPDTradeItem* Selected = ViewModel->FindOffer(ViewModel->SelectedOfferId);
		if (!Selected || (ActiveShopTab != EPDShopTab::Other && Selected->ShopTab != ActiveShopTab))
		{
			TGuardValue<bool> Guard(bReconcilingShopSelection, true);
			if (RenderedOfferIndices.IsEmpty()) ViewModel->ClearSelectedOffer();
			else ViewModel->SelectOffer(ViewModel->Snapshot.Offers[RenderedOfferIndices[0]].EntryId);
		}
	}
	if (ShopTabRow) ShopTabRow->SetVisibility(bShopTabs ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (ShopEmptyText) ShopEmptyText->SetVisibility(bShopTabs && RenderedOfferIndices.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	for (int32 Index = 0; Index < OfferGrid->GetChildrenCount(); ++Index)
	{
		auto* Tile = Cast<UPDTradeItemButton>(OfferGrid->GetChildAt(Index));
		const int32 OfferIndex = RenderedOfferIndices.IsValidIndex(Index) ? RenderedOfferIndices[Index] : INDEX_NONE;
		if (!Tile || !ViewModel || !ViewModel->Snapshot.Offers.IsValidIndex(OfferIndex)) continue;
		const auto& Offer = ViewModel->Snapshot.Offers[OfferIndex];
		Tile->SetIsSelected(bOfferPinned && Offer.EntryId == PreviewOfferId, false);
		Tile->SetIsEnabled(!IsBusy() && (PDNPCDesigner::FindWidget(this, TEXT("TradeCombinedBody")) || ViewModel->Mode == EPDTradeMode::Buy));
	}
	if (ViewModel && !ViewModel->SellLines.ContainsByPredicate([this](const auto& Line) { return Line.EntryId == SelectedSaleId; }))
	{
		SelectedSaleId = ViewModel->SellLines.IsEmpty() ? NAME_None : ViewModel->SellLines[0].EntryId;
	}
	// 판매 줄은 놓은 칸에 그린다. 칸을 고르지 않은 줄은 앞의 빈 칸이다.
	AssignSaleSlots();
	if (!SaleGrid) return;
	TArray<FPDItemContainerEntry> SaleEntries;
	if (ViewModel)
	{
		for (const TPair<FName, int32>& Pair : SaleSlots)
		{
			const FName StackId = Pair.Key;
			const FPDTradeLine* Line = ViewModel->SellLines.FindByPredicate([StackId](const FPDTradeLine& Entry) { return Entry.EntryId == StackId; });
			const FPDTradeItem* Stack = ViewModel->FindStack(StackId);
			if (!Line || !Stack) continue;
			FPDItemContainerEntry& Entry = SaleEntries.AddDefaulted_GetRef();
			Entry.SlotIndex = Pair.Value;
			Entry.Item = Stack->Item;
			if (!Entry.Item.ItemId.IsValid())
			{
				Entry.Item.ItemId = FGameplayTag::RequestGameplayTag(Stack->ItemId, false);
			}
			Entry.Item.Quantity = Line->Quantity;
		}
		SaleEntries.Sort([](const FPDItemContainerEntry& A, const FPDItemContainerEntry& B) { return A.SlotIndex < B.SlotIndex; });
	}
	// 처음에는 SaleVisibleRows줄이고, 마지막 줄까지 차면 한 줄씩 늘린다(늘 빈 칸이 하나 이상 있다). 넘치면 스크롤한다.
	const float CellSize = SaleCellSize > 0.f ? SaleCellSize : PDInventoryUI::GetPresentation(this).CellSize;
	const int32 Columns = FMath::Max(SaleColumns > 0 ? SaleColumns : PDInventoryUI::GetPresentation(this).GridColumns, 1);
	const int32 HighestSlot = SaleEntries.IsEmpty() ? INDEX_NONE : SaleEntries.Last().SlotIndex;
	const int32 Rows = FMath::Max(FMath::Max(SaleVisibleRows, 1), FMath::DivideAndRoundUp(HighestSlot + 2, Columns));
	const int32 DisplaySlots = FMath::Min(Rows * Columns, UPDTradeViewModel::SellSlotCount);
	// 판매 줄·칸 크기·칸 수가 바뀔 때만 타일을 다시 만든다. 누르는 동안 다시 만들면 끌기가 끊긴다.
	if (!PDNPCTrade::SameEntries(SaleEntries, RenderedSaleEntries) || !FMath::IsNearlyEqual(CellSize, RenderedSaleCellSize) ||
		DisplaySlots != RenderedSaleSlots)
	{
		RenderedSaleEntries = SaleEntries;
		RenderedSaleCellSize = CellSize;
		RenderedSaleSlots = DisplaySlots;
		SaleGrid->SetColumnOverride(Columns);
		SaleGrid->RefreshEntries(SaleEntries, DisplaySlots, CellSize);
		if (SaleHost) SaleHost->SetHeightOverride(FMath::Max(SaleVisibleRows, 1) * CellSize);
	}
	const int32* SelectedSlot = SaleSlots.Find(SelectedSaleId);
	SaleGrid->SetExternalSelection(SelectedSlot ? *SelectedSlot : INDEX_NONE);
}

int32 UPDNPCTradeWidget::GetSaleColumns() const
{
	return FMath::Max(SaleColumns > 0 ? SaleColumns : PDInventoryUI::GetPresentation(this).GridColumns, 1);
}

void UPDNPCTradeWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UpdateOfferPreviewHover();
	RefreshServiceTrade();
	// 출격 준비 상태는 정거장 상태로 모두에게 복제된다. 바뀌면 서비스 버튼을 잠그거나 푼다.
	const APlayerController* Owner = GetOwningPlayer();
	if (const UPDInventoryCommandComponent* Commands = Owner ? Owner->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr)
	{
		SetServiceLocked(Commands->IsStationServiceLocked());
	}
	// 판매 칸을 가방과 같은 규칙(설정 칸 크기에 가까운 칸으로 빈틈없이)으로 가운데 칸 너비에 맞춘다. 너비가 바뀔 때만 다시 잰다.
	// 스크롤 막대는 늘 자리를 차지하므로 그 너비를 뺀다.
	const UScrollBox* SaleScroll = SaleHost ? Cast<UScrollBox>(SaleHost->GetContent()) : nullptr;
	const float ScrollbarWidth = SaleScroll
		? SaleScroll->GetScrollbarThickness().X + SaleScroll->GetScrollbarPadding().Left + SaleScroll->GetScrollbarPadding().Right : 0.f;
	const float Width = DetailColumn ? DetailColumn->GetCachedGeometry().GetLocalSize().X - ScrollbarWidth : 0.f;
	int32 Columns = 0;
	float Cell = 0.f;
	if (Width > 1.f && !FMath::IsNearlyEqual(Width, SaleFittedWidth, 1.f) && PDInventoryUI::FitCellsToWidth(Width, Columns, Cell, this))
	{
		SaleFittedWidth = Width;
		SaleColumns = Columns;
		SaleCellSize = Cell;
		Render();
	}
}

UDragDropOperation* UPDNPCTradeWidget::MakeSaleDrag(const FPDItemInstance& Item, const int32 SaleSlot)
{
	const FName* StackId = SaleSlots.FindKey(SaleSlot);
	if (!StackId || !ViewModel || IsBusy()) return nullptr;
	auto* Operation = NewObject<UPDTradeDragDropOperation>(this);
	Operation->StackId = *StackId;
	Operation->Quantity = FMath::Max(Item.Quantity, 1);
	Operation->Source = EPDTradeDragSource::Sale;
	Operation->Pivot = EDragPivot::CenterCenter;
	if (const TSubclassOf<UPDInventoryItemWidget> ItemClass = PDInventoryUI::GetPresentation(this).ItemClass.LoadSynchronous())
	{
		auto* Visual = CreateWidget<UPDInventoryItemWidget>(this, ItemClass);
		Visual->Setup(nullptr, Item, SaleSlot, RenderedSaleCellSize > 0.f ? RenderedSaleCellSize : PDInventoryUI::GetPresentation(this).CellSize);
		Visual->MakeHitTestInvisibleRecursive();
		Operation->DefaultDragVisual = Visual;
	}
	return Operation;
}

void UPDNPCTradeWidget::HandleSaleClick(const FPDItemInstance& Item, const int32 SaleSlot)
{
	// 타일은 그대로 두고 선택과 설명만 바꾼다(판매 줄이 같으면 Render가 타일을 다시 만들지 않는다).
	if (const FName* StackId = SaleSlots.FindKey(SaleSlot))
	{
		SelectedSaleId = *StackId;
		Render();
	}
}

void UPDNPCTradeWidget::HandleSaleDoubleClick(const FPDItemInstance& Item, const int32 SaleSlot)
{
	if (const FName* StackId = SaleSlots.FindKey(SaleSlot))
	{
		ReturnSaleToInventory(*StackId);
	}
}

bool UPDNPCTradeWidget::ReturnSaleToInventory(const FName StackId)
{
	// 판매 목록에서만 뺀다. 가방에서 빠져 보이던 수량이 돌아온다.
	return ViewModel && !IsBusy() && ViewModel->RemoveSellItem(StackId);
}

bool UPDNPCTradeWidget::MoveSaleSlot(const FName StackId, const int32 TargetSlot)
{
	const int32* From = SaleSlots.Find(StackId);
	if (!From || !ViewModel || IsBusy() || TargetSlot < 0 || TargetSlot >= UPDTradeViewModel::SellSlotCount) return false;
	const int32 FromSlot = *From;
	// 다른 묶음이 있으면 서로 자리를 바꾼다.
	if (const FName* Occupant = SaleSlots.FindKey(TargetSlot); Occupant && *Occupant != StackId)
	{
		const FName Other = *Occupant;
		SaleSlots.Add(Other, FromSlot);
	}
	SaleSlots.Add(StackId, TargetSlot);
	SelectedSaleId = StackId;
	Render();
	return true;
}

void UPDNPCTradeWidget::AssignSaleSlots()
{
	// 화면에서만 쓰는 칸 번호다. 판매 목록에서 빠진 줄과 겹친 칸은 지우고, 새 줄은 앞의 빈 칸에 둔다.
	TSet<int32> Used;
	for (auto It = SaleSlots.CreateIterator(); It; ++It)
	{
		const FName StackId = It.Key();
		const bool bListed = ViewModel && ViewModel->SellLines.ContainsByPredicate([StackId](const FPDTradeLine& Line) { return Line.EntryId == StackId; });
		if (!bListed || It.Value() < 0 || It.Value() >= UPDTradeViewModel::SellSlotCount || Used.Contains(It.Value()))
		{
			It.RemoveCurrent();
			continue;
		}
		Used.Add(It.Value());
	}
	if (!ViewModel) return;
	for (const FPDTradeLine& Line : ViewModel->SellLines)
	{
		if (SaleSlots.Contains(Line.EntryId)) continue;
		int32 Free = 0;
		while (Used.Contains(Free)) ++Free;
		SaleSlots.Add(Line.EntryId, Free);
		Used.Add(Free);
	}
}

int32 UPDNPCTradeWidget::FindSaleSlotAt(const FVector2D& ScreenPosition) const
{
	return SaleGrid && SaleGrid->IsVisible() ? SaleGrid->GetSlotAtScreenPosition(ScreenPosition) : INDEX_NONE;
}

void UPDNPCTradeWidget::Render()
{
	if (!ServiceSwitcher || !TradeSwitcher) return;
	UpdateArtisanLayout();
	const bool bBusy = IsBusy();
	const bool bSell = ViewModel && ViewModel->Mode == EPDTradeMode::Sell;
	const bool bTradeShown = !bDialogShown && ActiveTab == EPDServiceTab::Trade;
	const bool bMinimalBuy = IsMinimalBuyShown();
	const bool bCombined = PDNPCDesigner::FindWidget(this, TEXT("TradeCombinedBody")) != nullptr;
	if (ScreenBorder)
	{
		const auto* Style = Cast<UBorder>(PDNPCDesigner::FindWidget(this, bMinimalBuy ? TEXT("TradeFrameStyle") : TEXT("ServiceFrameStyle")));
		if (Style) { ScreenBorder->SetBrush(Style->Background); ScreenBorder->SetPadding(Style->GetPadding()); }
	}
	if (UWidget* Header = PDNPCDesigner::FindWidget(this, TEXT("Header"))) Header->SetVisibility(bMinimalBuy ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* NavigationRowWidget = PDNPCDesigner::FindWidget(this, TEXT("NavigationRow"))) NavigationRowWidget->SetVisibility(bDialogShown ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* Details = PDNPCDesigner::FindWidget(this, TEXT("TradeDetailsPanel"))) Details->SetVisibility(bMinimalBuy ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* Hint = PDNPCDesigner::FindWidget(this, TEXT("TradeBrowseHint"))) Hint->SetVisibility(bMinimalBuy ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (auto* Sources = Cast<UWidgetSwitcher>(PDNPCDesigner::FindWidget(this, TEXT("TradeSources"))))
		Sources->SetActiveWidgetIndex(bSell || bShowInventoryInBuy ? 1 : 0);
	if (UWidget* Modes = PDNPCDesigner::FindWidget(this, TEXT("ModeTabs")))
		Modes->SetVisibility(bTradeShown && !bCombined ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (auto* Toggle = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, TEXT("TradeInventoryToggle"))))
	{
		Toggle->SetVisibility(bTradeShown && !bSell ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (bCombined) Toggle->SetVisibility(ESlateVisibility::Collapsed);
		Toggle->SetIsEnabled(!bBusy);
		Toggle->SetButtonText(bShowInventoryInBuy ? NSLOCTEXT("PADO.NPC", "TradeShowShop", "상점 보기") : NSLOCTEXT("PADO.NPC", "TradeShowBag", "가방 보기"));
	}
	BuildItemLists();
	const int32 PageIndex = bDialogShown ? DialogPageIndex : ActiveTab == EPDServiceTab::Trade ? TradePageIndex :
		ActiveTab == EPDServiceTab::Quest && !ServiceBinding ? QuestPageIndex : PendingPageIndex;
	ServiceSwitcher->SetActiveWidgetIndex(PageIndex);
	if (PageIndex == PendingPageIndex) BuildPendingPage();
	TradeSwitcher->SetActiveWidgetIndex(bSell ? 1 : 0);
	UpdateTabSelection();
	const auto* Item = ViewModel ? (bSell ? ViewModel->FindStack(SelectedSaleId) : ViewModel->FindOffer(ViewModel->SelectedOfferId)) : nullptr;
	SelectedName->SetText(Item ? Item->DisplayName : TradeText(bSell ? TEXT("Sell.Title") : TEXT("Item.Select")));
	// 아이템을 고르기 전에는 NPC가 무엇을 파는지 설명한다.
	const TArray<FText>* TradeLines = TabLines.Find(EPDServiceTab::Trade);
	SelectedDescription->SetText(Item ? Item->Description : bSell ? TradeText(TEXT("Sell.Hint")) :
		TradeLines && !TradeLines->IsEmpty() ? FText::Join(FText::FromString(TEXT("\n")), *TradeLines) : TradeText(TEXT("Shop.Empty")));
	if (bCombined)
	{
		SelectedDescription->SetText(Item ? (bSell ? NSLOCTEXT("PADO.NPC", "OwnedSaleSource", "내 보유품 · 판매") : NSLOCTEXT("PADO.NPC", "ShopBuySource", "상점 · 구매")) : FText::GetEmpty());
		if (UWidget* Details = PDNPCDesigner::FindWidget(this, TEXT("TradeDetailsPanel"))) Details->SetVisibility(Item && (bSell || bOfferPinned) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (UWidget* OldTop = PDNPCDesigner::FindWidget(this, TEXT("DetailTop"))) OldTop->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (UWidget* DescriptionHost = PDNPCDesigner::FindWidget(this, TEXT("ItemDescriptionHost")))
		DescriptionHost->SetVisibility(SelectedDescription->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (!bSell)
	{
		auto* Texture = Item ? Item->Icon.LoadSynchronous() : nullptr;
		if (UWidget* IconHost = PDNPCDesigner::FindWidget(this, TEXT("SelectedIconSize")))
			IconHost->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (Texture)
		{
			SelectedImage->SetBrushFromTexture(Texture);
			SelectedImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else SelectedImage->SetVisibility(ESlateVisibility::Hidden);
	}
	int32 Quantity = ViewModel ? ViewModel->BuyQuantity : 1;
	int32 MaxQuantity = ViewModel ? ViewModel->GetMaxBuyQuantity() : 0;
	if (bSell)
	{
		const auto* Line = ViewModel->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; });
		Quantity = Line ? Line->Quantity : 0;
		MaxQuantity = Item ? Item->AvailableQuantity : 0;
	}
	QuantityLabel->SetText(TradeText(bSell ? TEXT("Quantity.Sell") : TEXT("Quantity.Buy")));
	QuantityText->SetText(FText::AsNumber(Quantity));
	int64 Total = 0;
	// 미리보기(거래 연결 전)는 가격·크레딧이 없다. 0으로 보이지 않게 "확인 필요"로 둔다.
	const bool bPricesKnown = ViewModel && ViewModel->bSnapshotKnown && !ViewModel->Snapshot.bPreviewOnly;
	const bool bHasTotal = bPricesKnown && ViewModel->GetTotalPrice(Total);
	TotalText->SetText(bHasTotal ? FText::Format(TradeText(bSell ? TEXT("Price.Sell") : TEXT("Price.Buy")), FText::AsNumber(Total)) : TradeText(TEXT("Price.Unknown")));
	CreditsText->SetText(bPricesKnown ? FText::Format(TradeText(TEXT("Credits.Format")), FText::AsNumber(ViewModel->Snapshot.Credits)) : TradeText(TEXT("Credits.Unknown")));
	if (bMinimalBuy && bPricesKnown) CreditsText->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CompactCredits", "◇ {0}"), FText::AsNumber(ViewModel->Snapshot.Credits)));
	const bool bResearchPage = ServiceBinding && !bDialogShown && ActiveTab == EPDServiceTab::Upgrade;
	CreditsText->SetVisibility(bResearchPage || bArtisanLayout ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	ShopNameText->SetText(ViewModel && ViewModel->bSnapshotKnown && !ViewModel->Snapshot.ShopName.IsEmpty() ? ViewModel->Snapshot.ShopName :
		!ServiceTitle.IsEmpty() ? ServiceTitle : TradeText(TEXT("Title.Shop")));
	if (bResearchPage) ShopNameText->SetText(UPDServiceViewModel::Text(TEXT("Research.UI.Title")));
	if (auto* Identity = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("WorldShopName"))))
	{
		Identity->SetText(ShopNameText->GetText());
		Identity->SetVisibility(bTradeShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	const bool bBackendConnected = ViewModel && (ViewModel->OnNativeRequest.IsBound() || ViewModel->OnRequest.IsBound());
	// 서비스 요청 결과(거절 사유·들어간 곳·저장 상태)가 있으면 그것을 먼저 보인다. 대화 화면에는 서비스 결과만 보인다.
	const FText ServiceStatus = ServiceViewModel ? ServiceViewModel->StatusText : FText::GetEmpty();
	StatusLabel->SetText(!ServiceStatus.IsEmpty() || bDialogShown ? ServiceStatus : ViewModel && !ViewModel->StatusText.IsEmpty() ? ViewModel->StatusText :
		(ViewModel && ViewModel->bSnapshotKnown && bBackendConnected ? FText::GetEmpty() : TradeText(TEXT("Status.BackendPending"))));
	StatusLabel->SetVisibility(StatusLabel->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (RetryButton)
	{
		RetryButton->SetVisibility(ServiceViewModel && ServiceViewModel->bCanRetry ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (SaveLabel)
	{
		const FText Save = ServiceViewModel ? ServiceViewModel->SaveText : FText::GetEmpty();
		SaveLabel->SetText(Save);
		SaveLabel->SetVisibility(Save.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (SaveRetryButton)
	{
		SaveRetryButton->SetVisibility(ServiceViewModel && ServiceViewModel->bCanRetrySave ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (GreetingText)
	{
		GreetingText->SetText(Greeting);
		GreetingText->SetVisibility(Greeting.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (DialogLockText)
	{
		DialogLockText->SetVisibility(bServiceLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	for (int32 Index = 0; Index < DialogButtons.Num(); ++Index)
	{
		// 마지막 버튼은 닫기다.
		if (UPDButtonBase* Button = DialogButtons[Index])
		{
			Button->SetIsEnabled(!bBusy && (!ServiceTabs.IsValidIndex(Index) || !IsTabLocked(ServiceTabs[Index])));
		}
	}
	if (MinusButton) MinusButton->SetIsEnabled(!bBusy && Quantity > 1);
	if (PlusButton) PlusButton->SetIsEnabled(!bBusy && Quantity < MaxQuantity);
	if (ConfirmButton)
	{
		ConfirmButton->SetButtonText(TradeText(bSell ? TEXT("Button.SellConfirm") : TEXT("Button.BuyConfirm")));
		if (bCombined && bHasTotal) ConfirmButton->SetButtonText(FText::Format(bSell ? NSLOCTEXT("PADO.NPC", "DirectSellConfirm", "{0}개 판매 · ◇ {1}") : NSLOCTEXT("PADO.NPC", "DirectBuyConfirm", "{0}개 구매 · ◇ {1}"), FText::AsNumber(Quantity), FText::AsNumber(Total)));
		ConfirmButton->SetIsEnabled(ViewModel && ViewModel->CanConfirm());
	}
	if (ResetButton) ResetButton->SetIsEnabled(!bBusy);
	if (CloseButton) CloseButton->SetIsEnabled(!bBusy);
	for (int32 Index = 0; Index < TabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Tab = TabButtons[Index]) Tab->SetIsEnabled(!bBusy && !IsTabLocked(static_cast<EPDServiceTab>(Index)));
	}
	if (BuyTab) BuyTab->SetIsEnabled(!bBusy);
	if (SellTab) SellTab->SetIsEnabled(!bBusy);
	// The temporary inventory list must also lock while a request is in flight.
	if (InventoryFallback) InventoryFallback->SetIsEnabled(!bBusy);
	if (InventoryWidget) InventoryWidget->SetIsEnabled(!bBusy);
	RefreshOfferPreview();
	OnPresentationChanged();
}

void UPDNPCTradeWidget::ChangeQuantity(int32 Delta)
{
	if (!ViewModel || IsBusy()) return;
	if (ViewModel->Mode == EPDTradeMode::Buy)
	{
		if (Delta > 0 && ViewModel->BuyQuantity >= ViewModel->GetMaxBuyQuantity()) return;
		ViewModel->SetBuyQuantity(ViewModel->BuyQuantity + Delta);
	}
	else if (const auto* Line = ViewModel->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; }))
	{
		const auto* Stack = ViewModel->FindStack(SelectedSaleId);
		if (!Stack || (Delta > 0 && Line->Quantity >= Stack->AvailableQuantity)) return;
		ViewModel->SetSellQuantity(SelectedSaleId, Line->Quantity + Delta);
	}
}

void UPDNPCTradeWidget::UpdateTabSelection()
{
	for (auto* Button : {BuyTab.Get(), SellTab.Get()})
	{
		if (Button)
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
		}
	}
	for (int32 Index = 0; Index < TabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Button = TabButtons[Index])
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(!bDialogShown && Index == static_cast<int32>(ActiveTab), false);
		}
	}
	if (BuyTab) BuyTab->SetIsSelected(!ViewModel || ViewModel->Mode == EPDTradeMode::Buy, false);
	if (SellTab) SellTab->SetIsSelected(ViewModel && ViewModel->Mode == EPDTradeMode::Sell, false);
	// 탭 줄이 숨겨진 상점(분류 없음)에서는 어떤 상점 탭도 선택 상태로 두지 않는다.
	const bool bShopTabs = HasShopTabs();
	for (int32 Index = 0; Index < ShopTabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Button = ShopTabButtons[Index])
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(bShopTabs && ShopTabs[Index] == ActiveShopTab, false);
			Button->SetIsEnabled(!IsBusy());
		}
	}
}

void UPDNPCTradeWidget::ShowShopTab(const EPDShopTab Tab)
{
	if (IsBusy() || !HasShopTabs()) return;
	DismissOfferPreview();
	ActiveShopTab = Tab;
	Render();
}

bool UPDNPCTradeWidget::HasShopTabs() const
{
	return ViewModel && ViewModel->bSnapshotKnown
		&& ViewModel->Snapshot.Offers.ContainsByPredicate([](const FPDTradeItem& Offer) { return Offer.ShopTab != EPDShopTab::Other; });
}

void UPDNPCTradeWidget::ShowTradeTab()
{
	ShowServiceTab(EPDServiceTab::Trade);
}

void UPDNPCTradeWidget::ShowQuestTab()
{
	ShowServiceTab(EPDServiceTab::Quest);
}

void UPDNPCTradeWidget::ShowServiceTab(const EPDServiceTab Tab)
{
	if (IsBusy() || !ServiceTabs.Contains(Tab) || IsTabLocked(Tab)) return;
	DismissOfferPreview();
	bDialogShown = false;
	ActiveTab = Tab;
	ConfirmResearch = NAME_None;
	if (Tab == EPDServiceTab::Quest) OnQuestTabRequested();
	Render();
	// 숨겨진 탭 안의 버튼에 초점이 남으면 키 입력이 창에 오지 않는다. 창 자신이 초점을 받는다.
	if (IsActivated()) SetFocus();
}

void UPDNPCTradeWidget::MoveServiceTab(const int32 Step)
{
	const int32 Count = ServiceTabs.Num();
	if (Count == 0 || Step == 0) return;
	// 대화 화면에서는 다음이 첫 탭, 이전이 마지막 탭이다. 출격 준비 중 잠긴 탭은 건너뛴다.
	int32 Index = bDialogShown ? (Step > 0 ? Count - 1 : 0) : ServiceTabs.IndexOfByKey(ActiveTab);
	if (!bDialogShown && (Index == INDEX_NONE || Count < 2)) return;
	const int32 Direction = Step > 0 ? 1 : -1;
	for (int32 Tried = 0; Tried < Count; ++Tried)
	{
		Index = ((Index + Direction) % Count + Count) % Count;
		if (!IsTabLocked(ServiceTabs[Index]))
		{
			ShowServiceTab(ServiceTabs[Index]);
			return;
		}
	}
}

void UPDNPCTradeWidget::ShowDialog()
{
	if (IsBusy()) return;
	bDialogShown = true;
	Render();
	if (IsActivated()) SetFocus();
}

void UPDNPCTradeWidget::SetGreeting(FText InGreeting)
{
	Greeting = MoveTemp(InGreeting);
	Render();
}

void UPDNPCTradeWidget::SetServiceLocked(const bool bLocked)
{
	if (bServiceLocked == bLocked) return;
	bServiceLocked = bLocked;
	// 잠긴 서비스 탭을 보고 있었으면 대화 화면으로 돌아가 이유를 보인다.
	if (bServiceLocked && !bDialogShown && IsTabLocked(ActiveTab))
	{
		ShowDialog();
		return;
	}
	Render();
}

bool UPDNPCTradeWidget::IsBusy() const
{
	// 거래 요청이나 NPC 서비스 요청을 기다리는 동안은 탭과 버튼을 잠근다.
	return (ViewModel && ViewModel->bBusy) || (ServiceViewModel && ServiceViewModel->bBusy);
}

bool UPDNPCTradeWidget::IsTabLocked(const EPDServiceTab Tab) const
{
	// 출격 준비 중에는 의뢰를 보는 것만 된다. 거래·제작·코어 제작·연구는 서버가 거절하므로 미리 막는다.
	return bServiceLocked && Tab != EPDServiceTab::Quest;
}

FReply UPDNPCTradeWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	// 버튼에 초점이 있으면 Tab은 초점 이동으로 먼저 쓰인다. 창의 키는 버튼까지 내려가기 전에 받는다.
	// 메뉴 입력 모드라 게임 입력(E 상호작용·Tab 인벤토리)은 오지 않는다. 키를 누르고 있어도 한 번만 처리한다.
	const auto* Settings = GetDefault<UPDUISettings>();
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Escape && !PreviewOfferId.IsNone())
	{
		if (!Event.IsRepeat()) { DismissOfferPreview(); if (IsActivated()) SetFocus(); }
		return FReply::Handled();
	}
	if (Key == Settings->NPCCloseKey)
	{
		if (!Event.IsRepeat()) CloseScreen();
		return FReply::Handled();
	}
	const int32 Step = Key == Settings->NPCPreviousTabKey ? -1 : Key == Settings->NPCNextTabKey ? 1 : 0;
	if (Step != 0)
	{
		if (!Event.IsRepeat()) MoveServiceTab(Step);
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UPDNPCTradeWidget::SetServiceTabs(const TArray<EPDServiceTab>& Tabs)
{
	if (Tabs.IsEmpty() || IsBusy()) return;
	ServiceTabs = Tabs;
	ApplyServiceTabs();
	ShowServiceTab(ServiceTabs[0]);
}

void UPDNPCTradeWidget::SetServiceTitle(FText Title)
{
	ServiceTitle = MoveTemp(Title);
	Render();
}

void UPDNPCTradeWidget::SetTabLines(const EPDServiceTab Tab, TArray<FText> Lines)
{
	TabLines.Add(Tab, MoveTemp(Lines));
	Render();
}

UPDButtonBase* UPDNPCTradeWidget::FindTabButton(const EPDServiceTab Tab) const
{
	const int32 Index = static_cast<int32>(Tab);
	return TabButtons.IsValidIndex(Index) ? TabButtons[Index].Get() : nullptr;
}

void UPDNPCTradeWidget::ApplyServiceTabs()
{
	if (!TabRow || !DialogButtonRow) return;
	// Save slots from the visible authored instance before removing role-specific tabs.
	for (UHorizontalBox* Row : {TabRow.Get(), DialogButtonRow.Get()})
		for (UWidget* Child : Row->GetAllChildren())
			if (const auto* AuthoredSlot = Cast<UHorizontalBoxSlot>(Child->Slot))
				AuthoredTabSlots.Add(Child->GetFName(), {AuthoredSlot->GetSize(), AuthoredSlot->GetPadding(), AuthoredSlot->GetHorizontalAlignment(), AuthoredSlot->GetVerticalAlignment()});
	const auto Attach = [this](UHorizontalBox* Parent, UWidget* Child)
	{
		if (!Child) return;
		auto* Slot = Parent->AddChildToHorizontalBox(Child);
		if (const auto* Source = AuthoredTabSlots.Find(Child->GetFName()))
		{
			Slot->SetSize(Source->Size); Slot->SetPadding(Source->Padding);
			Slot->SetHorizontalAlignment(Source->Horizontal); Slot->SetVerticalAlignment(Source->Vertical);
		}
	};
	TabRow->ClearChildren(); DialogButtonRow->ClearChildren(); DialogButtons.Reset();
	Attach(TabRow, PreviousTabHint);
	for (EPDServiceTab Tab : ServiceTabs)
	{
		Attach(TabRow, FindTabButton(Tab));
		const int32 Index = static_cast<int32>(Tab);
		if (DesignerDialogButtons.IsValidIndex(Index))
		{
			auto* Button = DesignerDialogButtons[Index].Get();
			Attach(DialogButtonRow, Button); DialogButtons.Add(Button);
		}
	}
	Attach(TabRow, NextTabHint);
	if (DesignerDialogButtons.Num() > 5) { Attach(DialogButtonRow, DesignerDialogButtons.Last()); DialogButtons.Add(DesignerDialogButtons.Last()); }
	TabRow->SetVisibility(ServiceTabs.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UPDNPCTradeWidget::BuildPendingPage()
{
	if (!PendingPage) return;
	if (ServiceBinding && ActiveTab == EPDServiceTab::Quest) { BuildQuestPage(); return; }
	if (ServiceBinding && ActiveTab == EPDServiceTab::Upgrade) { BuildResearchPage(); return; }
	if (ServiceBinding && (ActiveTab == EPDServiceTab::Craft || ActiveTab == EPDServiceTab::CoreCraft)) { BuildCraftPage(); return; }
	PendingPage->ClearChildren();
	AddText(PendingPage, TradeText(TabKey(ActiveTab)), false, true);
	if (const TArray<FText>* Lines = TabLines.Find(ActiveTab)) for (const FText& Line : *Lines) AddText(PendingPage, Line);
	AddText(PendingPage, TradeText(TEXT("Service.Pending")), true);
}

void UPDNPCTradeWidget::UpdateArtisanLayout()
{
	const USizeBox* BuySize = Cast<USizeBox>(PDNPCDesigner::FindWidget(this, TEXT("TradeBuySize")));
	const USizeBox* Dimensions = IsMinimalBuyShown() && BuySize ? BuySize : bDialogShown ? DialogSize.Get() : ActiveTab == EPDServiceTab::Trade ? TradeSize.Get() : ServiceSize.Get();
	if (ScreenSize && Dimensions)
	{
		ScreenSize->SetWidthOverride(Dimensions->GetWidthOverride());
		ScreenSize->SetHeightOverride(Dimensions->GetHeightOverride());
	}
	if (TabRow) TabRow->SetVisibility(!bDialogShown && ServiceTabs.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (CloseHint) CloseHint->SetText(bArtisanLayout && !bDialogShown ? NSLOCTEXT("PADO.NPC", "ArtisanBackHint", "Tab 닫기 · Esc 대화로") : TradeText(TEXT("Hint.Close")));
	if (CloseHint && IsMinimalBuyShown()) CloseHint->SetText(PreviewOfferId.IsNone()
		? NSLOCTEXT("PADO.NPC", "MinimalTradeClose", "Esc 대화 종료")
		: NSLOCTEXT("PADO.NPC", "MinimalPreviewClose", "Esc 아이템 닫기"));
}

void UPDNPCTradeWidget::StartArtisanCamera(const APDServiceNPC& NPC)
{
	StopArtisanCamera();
	APlayerController* Controller = GetOwningPlayer();
	UWorld* World = GetWorld();
	const USceneComponent* Anchor = NPC.GetConversationCameraAnchor();
	if (!IsActivated() || !Anchor || !Controller || !Controller->IsLocalController() || !Controller->GetPawn() || !Controller->PlayerCameraManager || !World) return;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACameraActor* Camera = World->SpawnActor<ACameraActor>(Anchor->GetComponentLocation(), Anchor->GetComponentRotation(), Params);
	if (!Camera) return;
	PreviousViewTarget = Controller->GetViewTarget();
	ArtisanCameraController = Controller;
	ArtisanCamera = Camera;
	Controller->SetViewTargetWithBlend(Camera, .45f, VTBlend_EaseInOut, 2.f);
}

void UPDNPCTradeWidget::StopArtisanCamera()
{
	ACameraActor* Camera = ArtisanCamera.Get();
	APlayerController* Controller = ArtisanCameraController.Get();
	if (Camera && Controller && Controller->GetViewTarget() == Camera)
	{
		AActor* Restore = PreviousViewTarget.Get();
		Controller->SetViewTargetWithBlend(Restore ? Restore : Controller->GetPawn(), .35f, VTBlend_EaseInOut, 2.f);
	}
	// 복귀 보간 중에는 이전 카메라의 시점이 필요하다. 닫는 순간 시작된 보간도 동일하게 처리한다.
	if (Camera) Camera->SetLifeSpan(.5f);
	ArtisanCamera.Reset();
	PreviousViewTarget.Reset();
	ArtisanCameraController.Reset();
}

void UPDNPCTradeWidget::HandleCraftQuantityCommitted(const FText& Text, ETextCommit::Type)
{
	int64 Value = 1;
	LexTryParseString(Value, *Text.ToString());
	CraftQuantity = static_cast<int32>(FMath::Clamp<int64>(Value, 1, FMath::Max(1, CraftMaximum)));
	Render();
}

void UPDNPCTradeWidget::BindNPCService(const APDServiceNPC& NPC)
{
	bShowInventoryInBuy = false;
	PreviewOfferId = NAME_None;
	PreviewOfferTile.Reset();
	bOfferPinned = false;
	bArtisanLayout = NPC.GetServiceRole() == EPDServiceNPCRole::Blacksmith;
	SelectedCraftItem = FGameplayTag();
	CraftQuantity = 1;
	UpdateArtisanLayout();
	SelectedServiceQuest = NAME_None;
	SelectedResearch = NAME_None;
	SelectedResearchStage = 0;
	bResearchFollowNext = true;
	ResearchProgressRevision = -1;
	ResearchInventoryRevision = -1;
	ConfirmResearch = NAME_None;
	if (ServiceBinding) ServiceBinding->Shutdown();
	ServiceBinding = NewObject<UPDServiceTradeBinding>(this);
	if (!ServiceBinding->Initialize(const_cast<APDServiceNPC*>(&NPC), GetOwningPlayer(), ViewModel)) ServiceBinding = nullptr;
	if (ServiceBinding) StartArtisanCamera(NPC);
}

bool UPDNPCTradeWidget::RefreshServiceTrade()
{
	return ServiceBinding && ServiceBinding->Refresh();
}

bool UPDNPCTradeWidget::CanAcceptInventoryDrag(const UPDTradeDragDropOperation& Drag) const
{
	// Legacy Blueprint producers supply only StackId; the trade model validates that identity.
	if (Drag.SourceModel.IsExplicitlyNull()) return true;
	const auto* CurrentPanel = Cast<UPDTradeInventoryPanel>(InventoryWidget);
	return CurrentPanel && CurrentPanel->GetInventoryViewModel() == Drag.SourceModel.Get() && Drag.IsCurrentSource();
}

bool UPDNPCTradeWidget::NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	const auto* TradeDrag = Cast<UPDTradeDragDropOperation>(Operation);
	const FVector2D Position = Event.GetScreenSpacePosition();
	if (ActiveTab == EPDServiceTab::Trade && ViewModel && TradeDrag)
	{
		if (TradeDrag->Source == EPDTradeDragSource::Sale)
		{
			// 판매 칸에서 끌었다. 가방·창고 칸 위는 왼쪽 칸(UPDTradeInventoryPanel)이 받는다. 왼쪽 칸 빈 곳이면 판매에서만 빼고,
			// 다른 판매 칸에 놓으면 자리를 옮긴다.
			if (InventoryHost && InventoryHost->GetCachedGeometry().IsUnderLocation(Position))
			{
				return ReturnSaleToInventory(TradeDrag->StackId);
			}
			const int32 TargetSlot = FindSaleSlotAt(Position);
			return TargetSlot != INDEX_NONE && MoveSaleSlot(TradeDrag->StackId, TargetSlot);
		}
		// 가방·창고에서 끌었다. 판매 칸이나 가운데 상세 칸 어디에 놓아도 판매 칸에 올린다.
		if (!CanAcceptInventoryDrag(*TradeDrag)) return false;
		if (DetailColumn && DetailColumn->GetCachedGeometry().IsUnderLocation(Position))
		{
			return SellFromInventory(TradeDrag->StackId, TradeDrag->Quantity, FindSaleSlotAt(Position));
		}
	}
	return Super::NativeOnDrop(Geometry, Event, Operation);
}

void UPDNPCTradeWidget::CloseScreen()
{
	if (IsBusy()) return;
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->RemoveWidget(this);
			return;
		}
	}
	DeactivateWidget();
}

bool UPDNPCTradeWidget::NativeOnHandleBackAction()
{
	if (IsBusy()) return true;
	if (DismissOfferPreview()) { if (IsActivated()) SetFocus(); return true; }
	if (bArtisanLayout && !bDialogShown) ShowDialog();
	else CloseScreen();
	return true;
}

UWidget* UPDNPCTradeWidget::NativeGetDesiredFocusTarget() const
{
	if (IsMinimalBuyShown()) return const_cast<UPDNPCTradeWidget*>(this);
	if (ServiceBinding && !bDialogShown && ActiveTab == EPDServiceTab::Upgrade && ResearchFocusTarget) return ResearchFocusTarget;
	return ConfirmButton && ConfirmButton->GetIsEnabled() ? static_cast<UWidget*>(ConfirmButton.Get()) : CloseButton.Get();
}
