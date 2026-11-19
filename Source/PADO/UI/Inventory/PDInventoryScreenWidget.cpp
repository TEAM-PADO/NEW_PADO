// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/PDUISettings.h"
#include "UI/Common/PDUIAudio.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Border.h"
#include "Components/ContentWidget.h"
#include "Components/SizeBox.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Blueprint/WidgetTree.h"
#include "UI/Common/PDButtonBase.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Loot/PDStartingSupplyBoxActor.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "GameFramework/PlayerController.h"
#include "UI/Common/PDViewModelUtils.h"
#include "UI/Inventory/PDEquipmentPanelWidget.h"
#include "UI/Inventory/PDInventoryContainerPanelWidget.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySectionWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemActionMenuWidget.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDQuantityDialogWidget.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "UI/Inventory/ViewModel/PDInventoryViewModel.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"

namespace PDInventoryScreen
{
	constexpr int32 ItemMenuZOrder = 50;
	constexpr int32 TooltipZOrder = 60;
}

UPDInventoryScreenWidget::UPDInventoryScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;
	InputMode = EPDUIInputMode::Menu;
	SetIsFocusable(true);
	InventoryPresentation = GetDefault<UPDInventoryUISettings>()->MainPresentation;
}

float UPDInventoryScreenWidget::GetCellSize() const
{
	return PDInventoryUI::GetPresentation(this).CellSize;
}

void UPDInventoryScreenWidget::ApplyUITheme()
{
	PDInventoryUI::ApplyTheme(*this);
}

void UPDInventoryScreenWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
}

void UPDInventoryScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Widget_EquipmentPanel->SetScreen(this);
	Widget_PlayerInventory->SetPanelTitle(PDInventoryUI::GetText(TEXT("Inventory.CarriedTitle")));
	if (auto* Close = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("Button_Close"))))
		Close->OnClicked().AddWeakLambda(this, [this]() { if (!bInventorySalePending) DeactivateWidget(); });
	if (auto* Ready = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("DepartureReadyButton"))))
		Ready->OnClicked().AddWeakLambda(this, [this] { const FSimpleDelegate Action = DepartureReadyAction; Action.ExecuteIfBound(); });
	if (auto* Trash = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("StationTrashButton"))))
		Trash->OnClicked().AddWeakLambda(this, [this]
		{
			const auto* Player = GetOwningLocalPlayer();
			const auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
			auto* Owner = GetOwningPlayer();
			auto* Commands = Owner ? Owner->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
			if (UI && UI->IsInStation() && Commands && !bInventorySalePending && !bDepartureReview && !Commands->IsStationServiceLocked())
			{
				if (GetOpenedContainer()) Commands->RequestOpenInventoryStash();
				else Commands->RequestOpenStationTrash();
			}
		});
	Widget_PlayerInventory->ClearSections();

	// 상자·시체·창고를 연 동안에만 보인다.
	if (Widget_ExternalInventory)
	{
		Widget_ExternalInventory->ClearSections();
		Widget_ExternalInventory->SetVisibility(ESlateVisibility::Collapsed);
	}

	// 배경이 입력을 받아야 작업 영역 밖에 놓은 아이템이 화면에 닿아 바닥에 버려진다.
	if (Border_ScreenDim)
	{
		Border_ScreenDim->SetVisibility(ESlateVisibility::Visible);
	}

	if (Text_Status)
	{
		Text_Status->SetVisibility(ESlateVisibility::Collapsed);
	}

	const UPDInventoryUISettings* Settings = GetDefault<UPDInventoryUISettings>();
	const UPDInventoryPresentation& Presentation = PDInventoryUI::GetPresentation(this);
	const TSubclassOf<UPDInventorySectionWidget> SectionClass = Presentation.SectionClass.LoadSynchronous();
	const TSubclassOf<UPDInventorySlotGridWidget> GridClass = Presentation.GridClass.LoadSynchronous();
	if (!SectionClass || !GridClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Inventory section or grid widget class is not set. Check Project Settings > Game > PADO Inventory UI."));
		return;
	}

	BagSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
	BagGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
	BagGrid->SetScreen(this);
	BagGrid->SetColumnOverride(Presentation.GridColumns);
	BagSection->SetContent(BagGrid);
	Widget_PlayerInventory->AddSection(BagSection);
	BackpackSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
	BackpackGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
	BackpackGrid->SetScreen(this);
	BackpackGrid->SetColumnOverride(Presentation.GridColumns);
	BackpackSection->SetContent(BackpackGrid);
	Widget_PlayerInventory->AddSection(BackpackSection);
	auto* Accessories = WidgetTree->ConstructWidget<UHorizontalBox>();
	Widget_PlayerInventory->AddSection(Accessories);
	BodyArmorSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
	BodyArmorGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
	BodyArmorGrid->SetScreen(this);
	BodyArmorGrid->SetColumnOverride(Presentation.ArmorColumns);
	BodyArmorSection->SetContent(BodyArmorGrid);
	BodyArmorSection->SetVisibility(ESlateVisibility::Collapsed);
	Accessories->AddChildToHorizontalBox(BodyArmorSection)->SetPadding(FMargin(0, 0, Presentation.AccessorySectionSpacing, 0));
	SafePocketSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
	SafePocketGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
	SafePocketGrid->SetScreen(this);
	SafePocketSection->SetContent(SafePocketGrid);
	SafePocketSection->SetToolTipText(PDInventoryUI::GetText(TEXT("SafePocket.Hint")));
	Accessories->AddChildToHorizontalBox(SafePocketSection);
	if (auto* Host = Cast<UContentWidget>(GetWidgetFromName(TEXT("InventorySafePocketHost"))))
	{
		SafePocketSection->RemoveFromParent();
		Host->SetContent(SafePocketSection);
	}
	if (auto* Host = Cast<UContentWidget>(GetWidgetFromName(TEXT("InventoryArmorStorageHost"))))
	{
		BodyArmorSection->RemoveFromParent();
		Host->SetContent(BodyArmorSection);
	}

	if (Widget_ExternalInventory)
	{
		ExternalSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
		ExternalGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
		ExternalGrid->SetScreen(this);
		ExternalGrid->SetColumnOverride(Presentation.GridColumns);
		// C++는 기존 격자와 동작만 연결한다. 검색·탭·간격은 공통 WBP가 소유한다.
		if (const auto ControlsClass = Settings->StashControlsClass.LoadSynchronous())
		{
			StashTabs = CreateWidget<UPDStashPageTabsWidget>(this, ControlsClass);
			Presentation.ApplyAppearance(*StashTabs);
			StashTabs->OnSearchChanged.AddUObject(this, &ThisClass::HandleStashSearchChanged);
			StashTabs->OnSortRequested.AddUObject(this, &ThisClass::HandleStashSortClicked);
			StashTabs->OnStoreAllRequested.AddWeakLambda(this, [this] { if (CanIssueItemCommand()) ViewModel->StoreAllInStash(); });
			StashTabs->SetGridContent(ExternalGrid);
			ExternalSection->SetContent(StashTabs, true);
		}
		else
		{
			UE_LOG(LogPDUI, Error, TEXT("StashControlsClass is missing. Assign WBP_StashControls in PADO Inventory UI settings."));
			ExternalSection->SetContent(ExternalGrid);
		}
		Widget_ExternalInventory->SetFixedContent(ExternalSection);
	}
}

bool UPDInventoryScreenWidget::HandleScreenBackAction()
{
	if (bInventorySalePending) return true;
	if (QuantityDialog.IsValid() && QuantityDialog->IsActivated()) { CloseQuantityDialog(); return true; }
	if (ItemMenu && ItemMenu->IsInViewport()) { HideItemMenu(); return true; }
	DeactivateWidget();
	return true;
}

UWidget* UPDInventoryScreenWidget::NativeGetDesiredFocusTarget() const
{
	// 화면 자신이 초점을 받아야 Tab·I 키가 여기로 온다.
	return const_cast<ThisClass*>(this);
}

FReply UPDInventoryScreenWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// 버튼(창고 정렬 등)에 초점이 있으면 Tab은 초점 이동으로 먼저 쓰여 화면까지 오지 않는다.
	// 닫기 키는 버튼까지 내려가기 전에 받는다. 검색칸에 입력하는 동안에는 글자로 둔다.
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape) return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
	if (bInventorySalePending) return FReply::Handled();
	const bool bTyping = HasTextInputFocus();
	if (Key == EKeys::S && !bTyping && ItemMenu && ItemMenu->IsInViewport())
	{
		if (!InKeyEvent.IsRepeat()) ItemMenu->RequestSale();
		return FReply::Handled();
	}
	if ((Key == EKeys::Tab || Key == EKeys::I) && !bTyping)
	{
		if (!InKeyEvent.IsRepeat())
		{
			RequestBack();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UPDInventoryScreenWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (HasTextInputFocus()) return Super::NativeOnKeyDown(InGeometry, InKeyEvent);

	// 퀵슬롯 키(기본 3~6, 재지정한 키를 따른다)는 등록이다. 우클릭 메뉴가 열려 있으면 그 아이템,
	// 아니면 커서 아래 가방 아이템, 그것도 없으면 선택한 아이템이다.
	const int32 Quickslot = PDInventoryUI::FindQuickslotForKey(Key, this);
	if (Quickslot != INDEX_NONE)
	{
		if (InKeyEvent.IsRepeat())
		{
			return FReply::Handled();
		}

		int32 HoveredSlot = INDEX_NONE;
		if (ItemMenu && ItemMenu->IsInViewport())
		{
			// 장착칸·창고 메뉴의 칸 번호는 가방 칸이 아니므로 등록하지 않는다.
			if (ItemMenu->IsBagItemMenu())
			{
				const FPDItemInstance MenuItem = ItemMenu->GetItem();
				const int32 MenuSlot = ItemMenu->GetSlotIndex();
				HideItemMenu();
				RequestItemAction(EPDItemAction::RegisterQuickslot, MenuItem, MenuSlot, EPDInventoryLocation::Inventory, Quickslot);
			}
		}
		else if (const FPDItemInstance* Hovered = FindHoveredBagItem(HoveredSlot))
		{
			RequestItemAction(EPDItemAction::RegisterQuickslot, *Hovered, HoveredSlot, EPDInventoryLocation::Inventory, Quickslot);
		}
		else if (const FPDItemInstance* Selected = ViewModel->GetSelectedLocation() == EPDInventoryLocation::Inventory ? FindSelectedItem() : nullptr)
		{
			RequestItemAction(EPDItemAction::RegisterQuickslot, *Selected, ViewModel->SelectedSlotIndex, EPDInventoryLocation::Inventory, Quickslot);
		}
		return FReply::Handled();
	}

	// 메뉴 입력 모드라 게임의 열기 입력은 오지 않는다. 연 키로 닫을 수 있게 여기서 받는다(Tab·I는 미리 받기에서도 받는다).
	if (Key == EKeys::Tab || Key == EKeys::I || Key == EKeys::Escape)
	{
		if (!InKeyEvent.IsRepeat())
		{
			RequestBack();
		}
		return FReply::Handled();
	}

	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool UPDInventoryScreenWidget::NativeOnDrop(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	// 받아 준 칸이 없어 배경까지 올라온 놓기다. 작업 영역 안이면 제자리, 밖이면 바닥에 버린다.
	UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	if (!Operation)
	{
		return false;
	}

	if (IsInsideWorkArea(InDragDropEvent.GetScreenSpacePosition()))
	{
		Operation->bDroppedInsideScreen = true;
	}
	else
	{
		Operation->bDroppedOutsideWorkArea = true;
	}
	return false;
}

bool UPDInventoryScreenWidget::IsInsideWorkArea(const FVector2D& ScreenPosition) const
{
	const FGeometry& WorkGeometry = Panel_WorkArea->GetCachedGeometry();
	const FVector2D Local = WorkGeometry.AbsoluteToLocal(ScreenPosition);
	const FVector2D Size = WorkGeometry.GetLocalSize();
	return Local.X >= 0.0f && Local.Y >= 0.0f && Local.X <= Size.X && Local.Y <= Size.Y;
}

UPDInventoryDragDropOperation* UPDInventoryScreenWidget::BeginDrag(
	const FPDItemInstance& Item,
	const int32 SourceSlot,
	const bool bFromEquipment,
	const bool bFromContainer)
{
	QuickTransferPress.Reset();
	if (!GetInventory() || IsRequestPending() || (bFromContainer && !HasExternal()))
	{
		return nullptr;
	}

	HideItemMenu();
	HideTooltip();

	UPDInventoryDragDropOperation* Operation = NewObject<UPDInventoryDragDropOperation>(this);
	Operation->Item = Item;
	Operation->SourceSlot = SourceSlot;
	Operation->bFromEquipment = bFromEquipment;
	Operation->bFromContainer = bFromContainer;
	Operation->SourceLocation = bFromEquipment ? EPDInventoryLocation::Equipment : bFromContainer
		? (IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer) : EPDInventoryLocation::Inventory;
	Operation->SourceContainer = bFromContainer && !IsStashOpen() ? GetOpenedContainer() : nullptr;
	Operation->Pivot = EDragPivot::CenterCenter;
	Operation->OnDragCancelled.AddDynamic(this, &ThisClass::HandleDragCancelled);

	if (const TSubclassOf<UPDInventoryItemWidget> ItemClass = PDInventoryUI::GetPresentation(this).ItemClass.LoadSynchronous())
	{
		UPDInventoryItemWidget* Visual = CreateWidget<UPDInventoryItemWidget>(this, ItemClass);
		Visual->Setup(nullptr, Item, SourceSlot, PDInventoryUI::GetPresentation(this).GetItemPaintSize(GetCellSize()));
		Visual->MakeHitTestInvisibleRecursive();
		Visual->SetRenderOpacity(Visual->GetRenderOpacity() * .72f);
		Operation->DefaultDragVisual = Visual;
	}
	return Operation;
}

void UPDInventoryScreenWidget::HandleDragCancelled(UDragDropOperation* InOperation)
{
	// 상자·시체의 아이템은 내 것이 아니므로 화면 밖에 놓아도 버리지 않는다. 창고의 아이템도 바닥에 버리지 않는다.
	const UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	if (!Operation || Operation->bFromContainer || Operation->bFromSafePocket || Operation->bDroppedInsideScreen ||
		!Operation->bDroppedOutsideWorkArea || !IsActivated())
	{
		return;
	}

	if (CanIssueItemCommand()) ViewModel->SubmitDrop(Operation->Item, Operation->SourceSlot, Operation->bFromEquipment, Operation->Item.Quantity);
}

bool UPDInventoryScreenWidget::PrepareItemMenu(const FVector2D& ScreenPosition, FVector2D& OutViewportPosition)
{
	HideTooltip();
	if (!ItemMenu)
	{
	const TSubclassOf<UPDItemActionMenuWidget> MenuClass = PDInventoryUI::GetPresentation(this).ActionMenuClass.LoadSynchronous();
		if (!MenuClass)
		{
			UE_LOG(LogPDUI, Warning, TEXT("Item action menu class is not set. Check Project Settings > Game > PADO Inventory UI."));
			return false;
		}
		ItemMenu = CreateWidget<UPDItemActionMenuWidget>(this, MenuClass);
		ItemMenu->OnDismissed.AddDynamic(this, &ThisClass::HandleItemMenuDismissed);
	}

	// 위젯 트리는 화면에 올릴 때 만들어지므로 먼저 올린 뒤 내용을 채운다.
	if (!ItemMenu->IsInViewport())
	{
		CapturePopupFocus();
		ItemMenu->AddToPlayerScreen(PDInventoryScreen::ItemMenuZOrder);
	}

	// 메뉴 캔버스는 뷰포트 좌표(DPI 적용)를 쓴다. 누른 위치를 그 좌표로 바꾼다.
	FVector2D PixelPosition;
	USlateBlueprintLibrary::AbsoluteToViewport(this, ScreenPosition, PixelPosition, OutViewportPosition);
	return true;
}

void UPDInventoryScreenWidget::HideItemMenu()
{
	if (ItemMenu && ItemMenu->IsInViewport())
	{
		ItemMenu->RemoveFromParent();

		RestorePopupFocus();
	}
}

void UPDInventoryScreenWidget::HandleItemMenuDismissed()
{
	HideItemMenu();
}

void UPDInventoryScreenWidget::HideTooltip()
{
	bTooltipVisible = false;
	if (Tooltip)
	{
		Tooltip->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDInventoryScreenWidget::UpdateStashColumns(const FGeometry& ScreenGeometry)
{
	if (!PDInventoryUI::GetPresentation(this).bFitStashColumnsToWidth || !IsStashOpen() || !ExternalGrid || !Widget_ExternalInventory || !Widget_ExternalInventory->IsVisible())
	{
		return;
	}
	// 배치가 끝나 실제 크기를 알 때만 계산한다. 화면 크기가 바뀔 때만 다시 계산해 칸 수가 흔들리지 않는다.
	const FGeometry& PanelGeometry = Widget_ExternalInventory->GetCachedGeometry();
	const FGeometry& GridGeometry = ExternalGrid->GetCachedGeometry();
	if (GridGeometry.Scale <= 0.0f || PanelGeometry.GetAbsoluteSize().X <= 0.0f || GridGeometry.GetAbsoluteSize().X <= 0.0f)
	{
		return;
	}
	// 창고 패널은 화면 오른쪽 남는 공간을 채운다. 격자는 패널 안에서 왼쪽 여백과 같은 오른쪽 여백,
	// 세로 스크롤바 자리를 남기고 패널 오른쪽 끝까지 쓸 수 있다.
	const float PanelLeft = PanelGeometry.GetAbsolutePosition().X;
	const float PanelRight = PanelLeft + PanelGeometry.GetAbsoluteSize().X;
	const float GridLeft = GridGeometry.GetAbsolutePosition().X;
	const float Inset = FMath::Max(0.0f, GridLeft - PanelLeft);
	const float Available = (PanelRight - GridLeft - Inset) / GridGeometry.Scale - PDInventoryUI::GetPresentation(this).StashScrollbarAllowance;
	// Child geometry can lag a viewport resize by one frame. Cache the measured
	// usable width, so the following layout pass can correct the column count.
	if (FMath::IsNearlyEqual(Available, StashColumnsAvailableWidth, 1.0f)) return;
	const UPDInventoryPresentation& Presentation = PDInventoryUI::GetPresentation(this);
	const int32 Columns = PDInventoryUI::CalcGridColumns(Available, GetCellSize(), Presentation.StashMinColumns, Presentation.StashMaxColumns);
	StashColumnsAvailableWidth = Available;
	if (Columns != ExternalGrid->GetColumns())
	{
		UE_LOG(LogPDUI, Log, TEXT("Stash grid columns %d -> %d (available %.0f, cell %.0f)."), ExternalGrid->GetColumns(), Columns, Available, GetCellSize());
		ExternalGrid->SetColumnOverride(Columns);
		RefreshExternal();
	}
}

bool UPDInventoryScreenWidget::CanDropOnInventorySlot(
	const UPDInventoryDragDropOperation& Operation,
	const int32 TargetSlot,
	const bool bForceSwap) const
{
	return CanIssueItemCommand() && ViewModel->CanDropOnInventorySlot(Operation.GetIntent(), TargetSlot, bForceSwap);
}

bool UPDInventoryScreenWidget::DropOnInventorySlot(
	UPDInventoryDragDropOperation& Operation,
	const int32 TargetSlot,
	const bool bForceSwap)
{
	return CanIssueItemCommand() && ViewModel->DropOnInventorySlot(Operation.GetIntent(), TargetSlot, bForceSwap);
}

bool UPDInventoryScreenWidget::CanDropOnSafePocket(const UPDInventoryDragDropOperation& Operation) const
{
	return CanIssueItemCommand() && ViewModel->CanDropOnSafePocket(Operation.GetIntent());
}

bool UPDInventoryScreenWidget::DropOnSafePocket(UPDInventoryDragDropOperation& Operation, bool bForceSwap)
{
	return CanIssueItemCommand() && ViewModel->DropOnSafePocket(Operation.GetIntent(), bForceSwap);
}

bool UPDInventoryScreenWidget::CanDropOnEquipmentSlot(
	const UPDInventoryDragDropOperation& Operation,
	const int32 EquipmentSlot) const
{
	return CanIssueItemCommand() && ViewModel->CanDropOnEquipmentSlot(Operation.GetIntent(), EquipmentSlot);
}

bool UPDInventoryScreenWidget::DropOnEquipmentSlot(
	UPDInventoryDragDropOperation& Operation,
	const int32 EquipmentSlot)
{
	return CanIssueItemCommand() && ViewModel->DropOnEquipmentSlot(Operation.GetIntent(), EquipmentSlot);
}

bool UPDInventoryScreenWidget::CanDropOnContainerSlot(
	const UPDInventoryDragDropOperation& Operation,
	const int32 ContainerSlot,
	const bool bForceSwap) const
{
	return CanIssueItemCommand() && ViewModel->CanDropOnContainerSlot(Operation.GetIntent(), ContainerSlot, bForceSwap);
}

bool UPDInventoryScreenWidget::DropOnContainerSlot(
	UPDInventoryDragDropOperation& Operation,
	const int32 ContainerSlot,
	const bool bForceSwap)
{
	return CanIssueItemCommand() && ViewModel->DropOnContainerSlot(Operation.GetIntent(), ContainerSlot, bForceSwap);
}

bool UPDInventoryScreenWidget::DropOnFilteredStash(UPDInventoryDragDropOperation& Operation)
{
	return CanIssueItemCommand() && ViewModel->DropOnFilteredStash(Operation.GetIntent());
}

bool UPDInventoryScreenWidget::IsItemSelected(const FPDItemInstance& Item, const int32 SlotIndex) const
{
	return HasCurrentView() && ViewModel->IsItemSelected(Item, SlotIndex);
}

bool UPDInventoryScreenWidget::MoveStashPage(const int32 Step)
{
	return HasCurrentView() && ViewModel->MoveStashPage(Step);
}

void UPDInventoryScreenWidget::WithdrawSafePocket(const FPDItemInstance& Item, bool bChooseQuantity)
{
	if (CanIssueItemCommand()) ViewModel->WithdrawSafePocket(Item, bChooseQuantity);
}

void UPDInventoryScreenWidget::QuickMove(const FPDItemInstance& Item, const int32 SlotIndex, const bool bFromContainer)
{
	// The source tile may disappear before Slate sends a mouse-leave event.
	HideTooltip();
	if (CanIssueItemCommand()) ViewModel->QuickMove(Item, SlotIndex, bFromContainer);
}

void UPDInventoryScreenWidget::RequestHold(const int32 EquipmentSlot)
{
	if (CanIssueItemCommand()) ViewModel->RequestHold(EquipmentSlot);
}

FReply UPDInventoryScreenWidget::HandleItemLeftPress(UUserWidget& Source, const FPDItemInstance& Item,
	const int32 SlotIndex, const EPDInventoryLocation Location, const FPointerEvent& Event, const bool bDoubleClick)
{
	QuickTransferPress.Reset();
	HideItemMenu();
	// Slate can deliver a double click to a neighbouring tile. Only move the same item the first click selected.
	const bool bQuickDoubleClick = bDoubleClick && !Event.IsControlDown() && !Event.IsAltDown() && !Event.IsCommandDown()
		&& IsItemSelected(Item, SlotIndex) && ViewModel->GetSelectedLocation() == Location;
	if (Event.IsShiftDown() || bQuickDoubleClick)
	{
		if (!CanIssueItemCommand()) return FReply::Handled();
		// Drag takes precedence. Commit the shortcut only if the button is released on the same tile.
		QuickTransferPress = FQuickTransferPress{&Source, Item.InstanceId, SlotIndex, Location, Event.GetUserIndex(), Event.GetPointerIndex()};
		const auto Slate = Source.TakeWidget();
		return FReply::Handled().CaptureMouse(Slate).DetectDrag(Slate, EKeys::LeftMouseButton);
	}
	SelectItem(Item, SlotIndex, Location);
	return FReply::Handled().DetectDrag(Source.TakeWidget(), EKeys::LeftMouseButton);
}

FReply UPDInventoryScreenWidget::HandleItemLeftRelease(const UUserWidget& Source, const FPDItemInstance& Item,
	const int32 SlotIndex, const EPDInventoryLocation Location, const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!QuickTransferPress || QuickTransferPress->Source.Get() != &Source
		|| QuickTransferPress->UserIndex != Event.GetUserIndex() || QuickTransferPress->PointerIndex != Event.GetPointerIndex())
	{
		return FReply::Unhandled();
	}
	const FQuickTransferPress Press = QuickTransferPress.GetValue();
	QuickTransferPress.Reset();
	if (Press.ItemId == Item.InstanceId && Press.SlotIndex == SlotIndex && Press.Location == Location
		&& Geometry.IsUnderLocation(Event.GetScreenSpacePosition()))
	{
		RequestQuickTransfer(Item, SlotIndex, Location);
	}
	return FReply::Handled().ReleaseMouseCapture();
}

void UPDInventoryScreenWidget::CancelItemPress(const UUserWidget& Source)
{
	if (QuickTransferPress && QuickTransferPress->Source.Get() == &Source) QuickTransferPress.Reset();
}

void UPDInventoryScreenWidget::RequestQuickTransfer(const FPDItemInstance& Item, int32 SlotIndex, EPDInventoryLocation Source)
{
	if (!CanIssueItemCommand()) return;
	HideItemMenu(); HideTooltip();
	ViewModel->RequestQuickTransfer(Item, SlotIndex, Source);
}

void UPDInventoryScreenWidget::RequestEquip(const FPDItemInstance& Item, const int32 InventorySlot)
{
	if (CanIssueItemCommand()) ViewModel->RequestEquip(Item, InventorySlot);
}

void UPDInventoryScreenWidget::RequestUnequip(const FPDItemInstance& Item, const int32 EquipmentSlot)
{
	if (CanIssueItemCommand()) ViewModel->RequestUnequip(Item, EquipmentSlot);
}

void UPDInventoryScreenWidget::RequestSplit(const FPDItemInstance& Item, const int32 InventorySlot)
{
	if (CanIssueItemCommand()) ViewModel->RequestSplit(Item, InventorySlot);
}

void UPDInventoryScreenWidget::RequestStashSplit(const FPDItemInstance& Item, const int32 StashSlot)
{
	if (CanIssueItemCommand()) ViewModel->RequestStashSplit(Item, StashSlot);
}

void UPDInventoryScreenWidget::RequestDrop(const FPDItemInstance& Item, const int32 SlotIndex, const bool bEquipment)
{
	if (CanIssueItemCommand()) ViewModel->RequestDrop(Item, SlotIndex, bEquipment);
}

void UPDInventoryScreenWidget::RequestUnloadAmmo(const FPDItemInstance& Item,int32 SourceIndex,bool bStash)
{
	if(CanIssueItemCommand()) ViewModel->RequestUnloadAmmo(Item,SourceIndex,bStash);
}

void UPDInventoryScreenWidget::RequestItemAction(const EPDItemAction Action, const FPDItemInstance& Item,
	const int32 SlotIndex, const EPDInventoryLocation Location, const int32 Quickslot)
{
	if (CanIssueItemCommand()) ViewModel->RequestItemAction(Action, Item, SlotIndex, Location, Quickslot);
}

void UPDInventoryScreenWidget::RequestStashDrop(const FPDItemInstance& Item, const int32 StashSlot)
{
	if (CanIssueItemCommand()) ViewModel->RequestStashDrop(Item, StashSlot);
}

void UPDInventoryScreenWidget::RefreshStationStorageButton()
{
	if (auto* Button = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("StationTrashButton"))))
		Button->SetButtonText(GetOpenedContainer() ? INVTEXT("인벤토리") : INVTEXT("휴지통"));
}

void UPDInventoryScreenWidget::RequestRegisterQuickslot(
	const FPDItemInstance& Item,
	const int32 InventorySlot,
	const int32 Quickslot)
{
	if (CanIssueItemCommand()) ViewModel->RequestRegisterQuickslot(Item, InventorySlot, Quickslot);
}

void UPDInventoryScreenWidget::RequestUnregisterQuickslot(const int32 Quickslot)
{
	if (CanIssueItemCommand()) ViewModel->RequestUnregisterQuickslot(Quickslot);
}

void UPDInventoryScreenWidget::RequestUse(const FPDItemInstance& Item, const int32 InventorySlot)
{
	if (CanIssueItemCommand()) ViewModel->RequestUse(Item, InventorySlot);
}

void UPDInventoryScreenWidget::SelectItem(const FPDItemInstance& Item, const int32 SlotIndex, EPDInventoryLocation Location)
{
	if (HasCurrentView()) ViewModel->SelectItem(Item, SlotIndex, Location);
}

void UPDInventoryScreenWidget::ClearItemSelection()
{
	if (HasCurrentView()) ViewModel->ClearItemSelection();
}

void UPDInventoryScreenWidget::SetStashPage(const int32 Page)
{
	if (HasCurrentView()) ViewModel->SetStashPage(Page);
}

bool UPDInventoryScreenWidget::HasCurrentView() const
{
	return ViewModel && ViewModel->IsCurrentSession(ViewSession);
}

void UPDInventoryScreenWidget::EnsureViewModel()
{
	if (!ViewModel)
	{
		ULocalPlayer* Player = GetOwningLocalPlayer();
		// Standalone designer/test widgets may have a local player without an initialized game instance.
		UPDUISubsystem* UI = Player && Player->GetGameInstance() ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
		ViewModel = UI ? UI->FindOrCreateViewModel<UPDInventoryViewModel>() : NewObject<UPDInventoryViewModel>(this);
		if (!UI) ViewModel->InitializeViewModel(Player);
	}
	ViewModel->OnDataChanged.RemoveAll(this);
	ViewModel->OnSelectionChanged.RemoveAll(this);
	ViewModel->OnInteractionInvalidated.RemoveAll(this);
	ViewModel->OnContainerItemRevealed.RemoveAll(this);
	ViewModel->OnQuantityRequested.RemoveAll(this);
	ViewModel->OnQuantityDismissed.RemoveAll(this);
	ViewModel->OnDataChanged.AddUObject(this, &ThisClass::ApplyViewData);
	ViewModel->OnSelectionChanged.AddUObject(this, &ThisClass::RefreshSelection);
	ViewModel->OnInteractionInvalidated.AddUObject(this, &ThisClass::HideItemMenu);
	ViewModel->OnInteractionInvalidated.AddUObject(this, &ThisClass::HideTooltip);
	ViewModel->OnContainerItemRevealed.AddUObject(this, &ThisClass::HandleContainerRevealed);
	ViewModel->OnQuantityRequested.AddUObject(this, &ThisClass::HandleQuantityRequest);
	ViewModel->OnQuantityDismissed.AddUObject(this, &ThisClass::CloseQuantityDialog);
}

void UPDInventoryScreenWidget::UnbindViewModel()
{
	if (!ViewModel) return;
	ViewModel->OnDataChanged.RemoveAll(this);
	ViewModel->OnSelectionChanged.RemoveAll(this);
	ViewModel->OnInteractionInvalidated.RemoveAll(this);
	ViewModel->OnContainerItemRevealed.RemoveAll(this);
	ViewModel->OnQuantityRequested.RemoveAll(this);
	ViewModel->OnQuantityDismissed.RemoveAll(this);
	if (ViewModel->GetOuter() == this)
	{
		ViewModel->DeinitializeViewModel();
		ViewModel = nullptr;
	}
}

void UPDInventoryScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureViewModel();
	PDViewModelUtils::SetViewModel(this, ViewModel);
}

void UPDInventoryScreenWidget::NativeDestruct()
{
	QuickTransferPress.Reset();
	EndInventorySale(FText::GetEmpty(), false);
	CloseQuantityDialog();
	if (ViewModel) ViewModel->EndView(ViewSession);
	ViewSession = 0;
	UnbindViewModel();
	Super::NativeDestruct();
}

void UPDInventoryScreenWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (auto* Trash = GetWidgetFromName(TEXT("StationTrashButton")))
	{
		const auto* Player = GetOwningLocalPlayer();
		const auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
		Trash->SetVisibility(UI && UI->IsInStation() && !bDepartureReview ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	EnsureViewModel();
	ViewSession = ViewModel->BeginView(StatusDuration, PendingTimeout);
	StashColumnsAvailableWidth = -1.0f;
	RefreshAll();
}

void UPDInventoryScreenWidget::NativeOnDeactivated()
{
	QuickTransferPress.Reset();
	EndInventorySale(FText::GetEmpty(), false);
	DepartureReadyAction.Unbind();
	bDepartureReview = false;
	if (auto* Bar = GetWidgetFromName(TEXT("DepartureReviewBar"))) Bar->SetVisibility(ESlateVisibility::Collapsed);
	if (auto* Title = Cast<UTextBlock>(GetWidgetFromName(TEXT("InventoryTitle1080")))) Title->SetText(INVTEXT("인벤토리"));
	if (ExternalGrid) ExternalGrid->SetLootPresentationContext(nullptr);
	HideItemMenu();
	HideTooltip();
	if (Tooltip && Tooltip->IsInViewport()) Tooltip->RemoveFromParent();
	CloseQuantityDialog();
	if (ViewModel) ViewModel->EndView(ViewSession);
	ViewSession = 0;
	Super::NativeOnDeactivated();
}

void UPDInventoryScreenWidget::ConfigureDepartureReview(FSimpleDelegate ReadyAction)
{
	bDepartureReview = true;
	DepartureReadyAction = MoveTemp(ReadyAction);
	if (auto* Trash = GetWidgetFromName(TEXT("StationTrashButton"))) Trash->SetVisibility(ESlateVisibility::Collapsed);
	if (auto* Bar = GetWidgetFromName(TEXT("DepartureReviewBar"))) Bar->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (auto* Title = Cast<UTextBlock>(GetWidgetFromName(TEXT("InventoryTitle1080")))) Title->SetText(INVTEXT("로드아웃 확인"));
}

void UPDInventoryScreenWidget::SetDepartureReviewAction(const FText& Label, bool bEnabled, const FText& Reason)
{
	if (!bDepartureReview) return;
	if (auto* Ready = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("DepartureReadyButton"))))
	{
		Ready->SetButtonText(Label); Ready->SetIsEnabled(bEnabled); Ready->SetToolTipText(Reason);
	}
	if (auto* Hint = Cast<UTextBlock>(GetWidgetFromName(TEXT("DepartureReviewReason")))) Hint->SetText(Reason);
}

void UPDInventoryScreenWidget::NativeTick(const FGeometry& MyGeometry, const float DeltaTime)
{
	Super::NativeTick(MyGeometry, DeltaTime);
	if (HasCurrentView()) ViewModel->Advance(DeltaTime);
	AdvanceInventorySale(DeltaTime);
	// Pending state gates commands, not the visual enabled state of the entire work area.
	if (StashTabs) StashTabs->SetBulkStoreState(IsStashOpen(), !IsRequestPending() && GetInventory() && !GetInventory()->GetContainer().IsEmpty());
	UpdateStashColumns(MyGeometry);
	UpdateAuthoredLayout(MyGeometry);
	if (bTooltipVisible && Tooltip)
		Tooltip->PositionAtCursor(UWidgetLayoutLibrary::GetMousePositionOnViewport(this), UWidgetLayoutLibrary::GetViewportWidgetGeometry(this).GetLocalSize());
}

UPDInventoryComponent* UPDInventoryScreenWidget::GetInventory() const
{
	return HasCurrentView() ? ViewModel->GetInventory() : nullptr;
}

UPDLootContainerComponent* UPDInventoryScreenWidget::GetOpenedContainer() const
{
	return HasCurrentView() ? ViewModel->GetOpenedContainer() : nullptr;
}

bool UPDInventoryScreenWidget::IsRequestPending() const
{
	return bInventorySalePending || (HasCurrentView() && ViewModel->IsRequestPending());
}

bool UPDInventoryScreenWidget::IsStashOpen() const
{
	return HasCurrentView() && ViewModel->IsStashOpen();
}

bool UPDInventoryScreenWidget::HasExternal() const
{
	return HasCurrentView() && ViewModel->HasExternal();
}

int32 UPDInventoryScreenWidget::GetStashPage() const
{
	return ViewModel ? ViewModel->GetStashPage() : 0;
}

void UPDInventoryScreenWidget::ApplyViewData(const bool bExternalOnly)
{
	if (!HasCurrentView()) return;
	HideItemMenu();
	RefreshTooltip();
	RefreshStationStorageButton();
	const auto& Data = ViewModel->ViewData;
	if (!bExternalOnly)
	{
		Widget_EquipmentPanel->RefreshViewData(Data.Equipment);
		RefreshAuthoredQuickslots();
		if (BagSection) BagSection->SetSectionTitle(Data.BagTitle);
		if (BagGrid) BagGrid->RefreshViewData(Data.Bag, GetCellSize());
		if (BackpackSection) BackpackSection->SetVisibility(Data.bShowBackpack ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (BackpackSection && Data.bShowBackpack) BackpackSection->SetSectionTitle(Data.BackpackTitle);
		if (BackpackGrid && Data.bShowBackpack) BackpackGrid->RefreshViewData(Data.Backpack, GetCellSize());
		if (SafePocketSection) SafePocketSection->SetSectionTitle(Data.SafePocketTitle);
		if (SafePocketGrid)
		{
			SafePocketGrid->SetColumnOverride(1);
			SafePocketGrid->RefreshViewData(Data.SafePocket, GetCellSize());
		}
		if (BodyArmorSection) BodyArmorSection->SetVisibility(Data.bShowBodyArmor ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (BodyArmorSection && BodyArmorGrid && Data.bShowBodyArmor)
		{
			BodyArmorSection->SetSectionTitle(Data.BodyArmorTitle);
			BodyArmorGrid->RefreshViewData(Data.BodyArmor, GetCellSize());
		}
	}
	// Keep the authored stash frame steady while the sale temporarily owns the service endpoint.
	if (bInventorySalePending || !Widget_ExternalInventory || !ExternalGrid) return;
	if (UWidget* StashPanel = GetWidgetFromName(TEXT("InventoryStashPanel")))
		StashPanel->SetVisibility(Data.bShowExternal ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
	Widget_ExternalInventory->SetVisibility(Data.bShowExternal ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	Widget_ExternalInventory->SetPanelTitle(Data.ExternalTitle);
	if (ExternalSection) ExternalSection->SetSectionTitle(Data.ExternalSectionTitle);
	if (StashTabs)
	{
		StashTabs->SetSearchEnabled(Data.bStashOpen);
		StashTabs->SetPages(Data.bStashOpen ? Data.StashPageCount : 1, Data.StashPage);
		StashTabs->SetTabsEnabled(!Data.bSearching);
		StashTabs->SetSearchCount(Data.SearchCount);
		StashTabs->SetSearchText(Data.SearchText);
	}
	if (!Data.bStashOpen)
	{
		StashColumnsAvailableWidth = -1.0f;
		ExternalGrid->SetColumnOverride(0);
	}
	ExternalGrid->SetLootPresentationContext(Data.External.Location == EPDInventoryLocation::LootContainer ? GetOpenedContainer() : nullptr);
	ExternalGrid->RefreshViewData(Data.External, GetCellSize());
	RefreshSelection();
}

void UPDInventoryScreenWidget::RefreshAll() { ApplyViewData(false); }
void UPDInventoryScreenWidget::RefreshExternal() { ApplyViewData(true); }

void UPDInventoryScreenWidget::RefreshAuthoredQuickslots()
{
	const auto* Inventory = GetInventory();
	if (!Inventory) return;
	if (auto* Weight = Cast<UTextBlock>(GetWidgetFromName(TEXT("InventoryWeight1080"))))
		Weight->SetText(PDInventoryUI::MakeWeightText(*Inventory));
	const auto Entries = Inventory->GetEntries();
	for (int32 Index = 0; Index < UPDInventoryComponent::QuickslotCount; ++Index)
	{
		if (auto* Key = Cast<UTextBlock>(GetWidgetFromName(FName(*FString::Printf(TEXT("InventoryQuickslotKey%d"), Index)))))
			Key->SetText(PDInventoryUI::GetQuickslotKeyText(Index, this));
		auto* Tile = Cast<UPDInventoryItemWidget>(GetWidgetFromName(FName(*FString::Printf(TEXT("InventoryQuickslot%d"), Index))));
		if (!Tile) continue;
		const auto Id = Inventory->GetQuickslotItemId(Index);
		const auto* Entry = Entries.FindByPredicate([Id](const auto& Value) { return Value.Item.ItemId == Id; });
		Tile->SetVisibility(Entry ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (!Entry) continue;
		const auto* Definition = PDInventoryUI::FindDefinition(this, Entry->Item);
		auto Item = Entry->Item;
		Item.Quantity = Inventory->CountByItemId(Id);
		Tile->SetupPreview(Item, PDInventoryUI::GetDisplayName(Definition, Item), Definition ? Definition->Icon.Get() : nullptr, GetCellSize());
		Tile->SetQuickslot(INDEX_NONE, false);
		if (auto* Count = Cast<UTextBlock>(Tile->GetWidgetFromName(TEXT("Text_Count"))))
		{
			Count->SetText(FText::AsNumber(Item.Quantity));
			Count->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
	}
}

void UPDInventoryScreenWidget::UpdateAuthoredLayout(const FGeometry& Geometry)
{
	if (CompactLayoutBelowWidth <= 0.f || Geometry.GetLocalSize().X <= 0.f) return;
	const bool bCompact = Geometry.GetLocalSize().X < CompactLayoutBelowWidth;
	if (bCompactAuthoredLayout.IsSet() && bCompactAuthoredLayout.GetValue() == bCompact) return;
	bCompactAuthoredLayout = bCompact;
	const FVector Widths = bCompact ? CompactColumnWidths : WideColumnWidths;
	Widget_EquipmentPanel->SetColumnCount(bCompact ? CompactEquipmentColumns : WideEquipmentColumns);
	const TCHAR* Hosts[] = {TEXT("InventoryEquipmentWidth1080"), TEXT("InventoryCarriedWidth1080"), TEXT("InventoryUtilityWidth1080")};
	for (int32 Index = 0; Index < 3; ++Index)
		if (auto* Host = Cast<USizeBox>(GetWidgetFromName(Hosts[Index])); Host && Widths[Index] > 0.f) Host->SetWidthOverride(Widths[Index]);
	const int32 Columns = bCompact ? CompactInventoryColumns : PDInventoryUI::GetPresentation(this).GridColumns;
	if (BagGrid) BagGrid->SetColumnOverride(Columns);
	if (BackpackGrid) BackpackGrid->SetColumnOverride(Columns);
	if (HasCurrentView()) RefreshAll();
}

void UPDInventoryScreenWidget::RefreshSelection()
{
	if (!HasCurrentView()) return;
	if (BagGrid) BagGrid->RefreshSelection();
	if (BackpackGrid) BackpackGrid->RefreshSelection();
	if (BodyArmorGrid) BodyArmorGrid->RefreshSelection();
	if (SafePocketGrid) SafePocketGrid->RefreshSelection();
	if (ExternalGrid) ExternalGrid->RefreshSelection();
	const FPDItemInstance* Selected = FindSelectedItem();
	const FPDItemTooltipData Info = Selected ? PDItemPresentation::MakeTooltip(this, *Selected) : FPDItemTooltipData();
	const auto SetSummary = [this](const TCHAR* Name, const FText& Text)
	{
		if (auto* Label = Cast<UTextBlock>(GetWidgetFromName(Name))) Label->SetText(Text);
	};
	SetSummary(TEXT("Text_SelectedName"), Selected ? Info.Name : PDInventoryUI::GetText(TEXT("Selection.EmptyTitle")));
	SetSummary(TEXT("Text_SelectedCategory"), Selected ? Info.Category : FText::GetEmpty());
	SetSummary(TEXT("Text_SelectedDescription"), Selected ? Info.Description : PDInventoryUI::GetText(TEXT("Selection.EmptyHint")));
	FString FirstStatLine;
	Info.Stats.ToString().Split(TEXT("\n"), &FirstStatLine, nullptr);
	SetSummary(TEXT("Text_SelectedStats"), FText::FromString(FirstStatLine.IsEmpty() ? Info.Stats.ToString() : FirstStatLine));
}

void UPDInventoryScreenWidget::HandleStashSearchChanged(const FText& Text)
{
	if (HasCurrentView()) ViewModel->SetStashSearch(Text);
}

void UPDInventoryScreenWidget::HandleStashSortClicked()
{
	if (CanIssueItemCommand()) ViewModel->SortStash();
}

void UPDInventoryScreenWidget::HandleContainerRevealed(const FPDItemInstance& Item, const bool bHighlight)
{
	if (!HasCurrentView()) return;
	UPDLootContainerComponent* Container = GetOpenedContainer();
	if (ExternalGrid)
	{
		ExternalGrid->SetLootPresentationContext(Container);
		ExternalGrid->QueueDiscovery(Item.InstanceId);
	}
	if (Container && !Cast<APDStartingSupplyBoxActor>(Container->GetOwner()))
	{
		PDUIAudio::Play(this, bHighlight ? EPDUIFeedbackSound::DiscoveryRare : EPDUIFeedbackSound::Discovery);
	}
	OnContainerItemRevealed(Item, bHighlight);
}

void UPDInventoryScreenWidget::ShowItemMenu(const FPDItemInstance& Item, const int32 SlotIndex, const bool bEquipment, const FVector2D& ScreenPosition)
{
	ShowItemMenuAtLocation(Item, SlotIndex, bEquipment ? EPDInventoryLocation::Equipment : EPDInventoryLocation::Inventory, ScreenPosition);
}

void UPDInventoryScreenWidget::ShowStashItemMenu(const FPDItemInstance& Item, const int32 StashSlot, const FVector2D& ScreenPosition)
{
	ShowItemMenuAtLocation(Item, StashSlot, EPDInventoryLocation::Stash, ScreenPosition);
}

void UPDInventoryScreenWidget::ShowItemMenuAtLocation(const FPDItemInstance& Item, const int32 SlotIndex,
	const EPDInventoryLocation Location, const FVector2D& ScreenPosition)
{
	FVector2D Position;
	if (!HasCurrentView() || !GetInventory() || IsRequestPending()) return;
	if (Location == EPDInventoryLocation::Stash && !IsStashOpen()) return;
	if (Location == EPDInventoryLocation::LootContainer)
	{
		const auto* Container = GetOpenedContainer();
		const auto* Controller = GetOwningPlayer();
		if (!Container || !Container->IsRevealedFor(Controller ? Controller->PlayerState.Get() : nullptr, Item.InstanceId)) return;
	}
	if (!PrepareItemMenu(ScreenPosition, Position)) return;
	ItemMenu->ConfigureForLocation(this, Item, SlotIndex, Location, Position,
		Location == EPDInventoryLocation::Equipment && ViewModel->IsHeldEquipment(SlotIndex),
		Location == EPDInventoryLocation::Inventory ? ViewModel->FindQuickslot(Item) : INDEX_NONE);
}

void UPDInventoryScreenWidget::ShowTooltip(const FPDItemInstance& Item, const EPDInventoryLocation Location)
{
	if (!HasCurrentView() || !GetInventory()) return;
	if (Location == EPDInventoryLocation::Stash && !IsStashOpen()) return;
	if (Location == EPDInventoryLocation::LootContainer)
	{
		const auto* Container = GetOpenedContainer();
		const auto* Controller = GetOwningPlayer();
		if (!Container || !Container->GetContainer().FindByInstanceId(Item.InstanceId)
			|| !Container->IsRevealedFor(Controller ? Controller->PlayerState.Get() : nullptr, Item.InstanceId)) return;
	}
	// A hovered slot can receive another enter event while the modal is being mounted.
	if (IsRequestPending() || (QuantityDialog.IsValid() && QuantityDialog->IsActivated())) return;
	if (ItemMenu && ItemMenu->IsInViewport()) return;
	if (!Tooltip)
	{
		const auto Class = PDInventoryUI::GetPresentation(this).TooltipClass.LoadSynchronous();
		if (!Class) return;
		Tooltip = CreateWidget<UPDItemTooltipWidget>(this, Class);
	}
	if (!Tooltip->IsInViewport()) Tooltip->AddToPlayerScreen(PDInventoryScreen::TooltipZOrder);
	const bool bExternal = Location == EPDInventoryLocation::Stash || Location == EPDInventoryLocation::LootContainer;
	TooltipItem = Item;
	TooltipLocation = Location;
	const auto* Row = FindTooltipRow();
	TooltipSlot = Row ? Row->SlotIndex : INDEX_NONE;
	TooltipQuickslot = Location == EPDInventoryLocation::Inventory ? ViewModel->FindQuickslot(Item) : INDEX_NONE;
	TooltipExternalTitle = bExternal ? ViewModel->ViewData.ExternalTitle : FText::GetEmpty();
	TooltipQuickTransferHint = ViewModel->GetQuickTransferHint(Item, Location);
	Tooltip->ConfigureForLocation(Item, Location, TooltipQuickslot, TooltipExternalTitle, TooltipQuickTransferHint);
	Tooltip->BeginEntrance();
	Tooltip->SetVisibility(ESlateVisibility::HitTestInvisible);
	Tooltip->ForceLayoutPrepass();
	Tooltip->PositionAtCursor(UWidgetLayoutLibrary::GetMousePositionOnViewport(this), UWidgetLayoutLibrary::GetViewportWidgetGeometry(this).GetLocalSize());
	bTooltipVisible = true;
}

const FPDInventoryItemViewData* UPDInventoryScreenWidget::FindTooltipRow() const
{
	if (!HasCurrentView()) return nullptr;
	const auto& Data = ViewModel->ViewData;
	const auto Find = [this](const auto& Rows)
	{
		return Rows.FindByPredicate([this](const auto& Row) { return Row.SourceItem.InstanceId == TooltipItem.InstanceId; });
	};
	if (TooltipLocation == EPDInventoryLocation::Equipment) return Find(Data.Equipment);
	if (TooltipLocation == EPDInventoryLocation::SafePocket) return Find(Data.SafePocket.Items);
	if (TooltipLocation != EPDInventoryLocation::Inventory)
		return Data.bShowExternal && Data.External.Location == TooltipLocation ? Find(Data.External.Items) : nullptr;
	if (auto* Row = Find(Data.Bag.Items)) return Row;
	if (Data.bShowBackpack) if (auto* Row = Find(Data.Backpack.Items)) return Row;
	return Data.bShowBodyArmor ? Find(Data.BodyArmor.Items) : nullptr;
}

void UPDInventoryScreenWidget::RefreshTooltip()
{
	if (!bTooltipVisible || !Tooltip) return;
	const auto* Row = FindTooltipRow();
	if (!Row || Row->bUnrevealed || Row->SlotIndex != TooltipSlot) { HideTooltip(); return; }
	const int32 Quickslot = TooltipLocation == EPDInventoryLocation::Inventory ? Row->Quickslot : INDEX_NONE;
	const bool bExternal = TooltipLocation == EPDInventoryLocation::Stash || TooltipLocation == EPDInventoryLocation::LootContainer;
	const FText Title = bExternal ? ViewModel->ViewData.ExternalTitle : FText::GetEmpty();
	const FText QuickTransferHint = ViewModel->GetQuickTransferHint(Row->SourceItem, TooltipLocation);
	if (TooltipItem == Row->SourceItem && TooltipQuickslot == Quickslot
		&& TooltipExternalTitle.EqualTo(Title) && TooltipQuickTransferHint.EqualTo(QuickTransferHint)) return;
	TooltipItem = Row->SourceItem;
	TooltipQuickslot = Quickslot;
	TooltipExternalTitle = Title;
	TooltipQuickTransferHint = QuickTransferHint;
	Tooltip->ConfigureForLocation(TooltipItem, TooltipLocation, Quickslot, Title, QuickTransferHint);
}

const FPDItemInstance* UPDInventoryScreenWidget::FindHoveredBagItem(int32& OutSlot) const
{
	OutSlot = BagGrid && GetInventory() ? BagGrid->GetSlotUnderCursor() : INDEX_NONE;
	if (OutSlot == INDEX_NONE && GetInventory() && BackpackGrid && BackpackSection && BackpackSection->IsVisible())
		OutSlot = BackpackGrid->GetSlotUnderCursor();
	if (OutSlot == INDEX_NONE && GetInventory() && BodyArmorGrid && BodyArmorSection && BodyArmorSection->IsVisible())
		OutSlot = BodyArmorGrid->GetSlotUnderCursor();
	return HasCurrentView() ? ViewModel->FindBagItem(OutSlot) : nullptr;
}

const FPDItemInstance* UPDInventoryScreenWidget::FindSelectedItem() const
{
	return HasCurrentView() ? ViewModel->FindSelectedItem() : nullptr;
}

void UPDInventoryScreenWidget::HandleQuantityRequest(const FPDInventoryQuantityRequest& Request)
{
	if (!HasCurrentView()) return;
	const auto Prompt = Request;
	CloseQuantityDialog();
	HideItemMenu();
	HideTooltip();
	const auto* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const auto Class = GetDefault<UPDInventoryUISettings>()->QuantityDialogClass.LoadSynchronous();
	CapturePopupFocus();
	UPDQuantityDialogWidget* Dialog = UI && Class ? Cast<UPDQuantityDialogWidget>(UI->PushWidgetToLayer(EPDUILayer::Modal, Class)) : nullptr;
	if (!Dialog)
	{
		UE_LOG(LogPDUI, Error, TEXT("Cannot open the configured inventory quantity WBP."));
		ViewModel->CancelQuantity(Prompt.Id);
		RestorePopupFocus();
		return;
	}
	const TWeakObjectPtr<UPDInventoryViewModel> WeakModel(ViewModel);
	Dialog->Setup(Prompt.Title, Prompt.ItemName, Prompt.MinQuantity, Prompt.MaxQuantity, Prompt.DefaultQuantity,
		[WeakModel, Id = Prompt.Id](int32 Quantity) { if (auto* Model = WeakModel.Get()) Model->ConfirmQuantity(Id, Quantity); },
		[WeakModel, Id = Prompt.Id]() { if (auto* Model = WeakModel.Get()) Model->CancelQuantity(Id); });
	QuantityDialog = Dialog;
	OpenQuantityRequestId = Prompt.Id;
}

void UPDInventoryScreenWidget::CloseQuantityDialog()
{
	UPDQuantityDialogWidget* Dialog = QuantityDialog.Get();
	const int64 Id = OpenQuantityRequestId;
	OpenQuantityRequestId = 0;
	QuantityDialog.Reset();
	if (Dialog && Dialog->IsActivated()) Dialog->Cancel();
	if (ViewModel && Id) ViewModel->CancelQuantity(Id);
	if (Dialog || Id) RestorePopupFocus();
}
