// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryScreenWidget.h"

#include "AbilitySystemGlobals.h"
#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDUITheme.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Inventory/Stash/PDStashAccessComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemRevealHighlightTrait.h"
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
#include "UI/Inventory/PDQuantityDialogWidget.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"

namespace PDInventoryScreen
{
	/** 주요 레이아웃(0) 위에 띄운다. 툴팁이 메뉴보다 위다. */
	constexpr int32 ItemMenuZOrder = 50;
	constexpr int32 TooltipZOrder = 60;

	/** 창고 칸 수를 정할 때 패널 오른쪽에 남겨 두는 세로 스크롤바 자리다(격자 좌표). */
	constexpr float StashScrollbarAllowance = 16.0f;

	/** 툴팁을 커서에서 살짝 떨어뜨린다. */
	const FVector2D TooltipOffset(16.0f, 18.0f);

	/** Source를 Target 스택에 더 합칠 수 있는가. 같은 종류이고 Target이 아직 차지 않아야 한다. */
	bool CanMerge(const UObject* WorldContext, const FPDItemInstance& Source, const FPDItemInstance& Target)
	{
		return PDInventoryUI::CanMergeStacks(WorldContext, Source, Target);
	}
}

UPDInventoryScreenWidget::UPDInventoryScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;
	InputMode = EPDUIInputMode::Menu;
	SetIsFocusable(true);
}

float UPDInventoryScreenWidget::GetCellSize() const
{
	return GetDefault<UPDInventoryUISettings>()->CellSize;
}

void UPDInventoryScreenWidget::NativePreConstruct()
{
	// 공통 화면 테마 다음에 인벤토리 규칙(화면 어둡게·안내 글자 강조색)을 덧칠한다.
	Super::NativePreConstruct();
	PDInventoryUI::ApplyTheme(*this);
	ApplyScreenLayoutTheme();
}

void UPDInventoryScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Widget_EquipmentPanel->SetScreen(this);
	BuildScreenLayout();
	Widget_PlayerInventory->SetPanelTitle(PDInventoryUI::GetText(TEXT("Carried.Title")));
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
	const TSubclassOf<UPDInventorySectionWidget> SectionClass = Settings->SectionWidgetClass.LoadSynchronous();
	const TSubclassOf<UPDInventorySlotGridWidget> GridClass = Settings->SlotGridWidgetClass.LoadSynchronous();
	if (!SectionClass || !GridClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Inventory section or grid widget class is not set. Check Project Settings > Game > PADO Inventory UI."));
		return;
	}

	BagSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass, TEXT("InventoryBaseSection"));
	BagGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass, TEXT("InventoryBaseGrid"));
	BagGrid->SetScreen(this);
	BagGrid->SetColumnOverride(Settings->ScreenGridColumns);
	BagSection->SetContent(BagGrid);
	Widget_PlayerInventory->AddSection(BagSection);
	BackpackSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass, TEXT("InventoryBackpackSection"));
	BackpackGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass, TEXT("InventoryBackpackGrid"));
	BackpackGrid->SetScreen(this);
	BackpackGrid->SetColumnOverride(Settings->ScreenGridColumns);
	BackpackSection->SetContent(BackpackGrid);
	Widget_PlayerInventory->AddSection(BackpackSection);
	BodyArmorSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass, TEXT("InventoryVestSection"));
	BodyArmorGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass, TEXT("InventoryVestGrid"));
	BodyArmorGrid->SetScreen(this);
	BodyArmorGrid->SetColumnOverride(Settings->ScreenGridColumns);
	BodyArmorSection->SetContent(BodyArmorGrid);
	BodyArmorSection->SetVisibility(ESlateVisibility::Collapsed);
	Widget_PlayerInventory->AddSection(BodyArmorSection);
	SafePocketSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass, TEXT("InventorySafePocketSection"));
	SafePocketGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass, TEXT("InventorySafePocketGrid"));
	SafePocketGrid->SetScreen(this);
	SafePocketSection->SetContent(SafePocketGrid);
	SafePocketSection->SetToolTipText(PDInventoryUI::GetText(TEXT("SafePocket.Hint")));
	Widget_PlayerInventory->AddSection(SafePocketSection);

	if (Widget_ExternalInventory)
	{
		ExternalSection = CreateWidget<UPDInventorySectionWidget>(this, SectionClass);
		ExternalGrid = CreateWidget<UPDInventorySlotGridWidget>(this, GridClass);
		ExternalGrid->SetScreen(this);
		ExternalGrid->SetColumnOverride(FMath::Max(1, Settings->ScreenGridColumns - 2));
		// 제목·사용 칸 수·검색은 고정하고 아이템 격자만 스크롤한다.
		BuildStashSearch();
		UVerticalBox* ExternalContent = WidgetTree->ConstructWidget<UVerticalBox>();
		ExternalContent->AddChildToVerticalBox(StashSearchRow)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
		ExternalItemsScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ExternalItemsScroll"));
		ExternalItemsScroll->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
		ExternalItemsScroll->SetAllowOverscroll(false);
		ExternalItemsScroll->AddChild(ExternalGrid);
		ExternalContent->AddChildToVerticalBox(ExternalItemsScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ExternalSection->SetContent(ExternalContent, true);
		Widget_ExternalInventory->SetFixedContent(ExternalSection);
	}
}

void UPDInventoryScreenWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	TryBindInventory();
	RefreshAll();
	bInventoryStashPending = true;
}

void UPDInventoryScreenWidget::NativeOnDeactivated()
{
	HideItemMenu();
	HideTooltip();
	SelectedSlotIndex = INDEX_NONE;
	SelectedItemId.Invalidate();
	if (Tooltip && Tooltip->IsInViewport())
	{
		Tooltip->RemoveFromParent();
	}
	CloseQuantityDialog();
	ResetStashSearch();
	bInventoryStashPending = false;

	// 화면을 닫으면 연 상자·시체·창고도 닫는다. 서버가 정체 확인을 멈춘다. 결과가 오기 전인 창고 요청도 닫는다.
	if (Commands)
	{
		Commands->CloseContainer();
	}
	UnbindInventory();
	ClearPending();

	Super::NativeOnDeactivated();
}

void UPDInventoryScreenWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 접속 직후에는 PlayerState가 아직 복제되지 않았을 수 있다.
	if (!Inventory && IsActivated() && TryBindInventory())
	{
		RefreshAll();
	}
	if (bInventoryStashPending && IsActivated() && Commands)
	{
		bInventoryStashPending = false;
		TryOpenInventoryStash();
	}
	UpdateStashColumns(MyGeometry);

	if (IsRequestPending())
	{
		PendingElapsed += InDeltaTime;
		if (PendingElapsed >= PendingTimeout)
		{
			UE_LOG(LogPDUI, Warning, TEXT("Inventory request %d got no result in %.1fs. Accepting input again."), PendingRequestId, PendingTimeout);
			ClearPending();
		}
	}

	if (StatusRemaining > 0.0f)
	{
		StatusRemaining -= InDeltaTime;
		if (StatusRemaining <= 0.0f && Text_Status)
		{
			Text_Status->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	RefreshUseProgress();

	if (bTooltipVisible && Tooltip)
	{
		Tooltip->SetPositionInViewport(UWidgetLayoutLibrary::GetMousePositionOnViewport(this) + PDInventoryScreen::TooltipOffset, false);
	}
}

bool UPDInventoryScreenWidget::NativeOnHandleBackAction()
{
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
	const bool bTyping = StashSearchBox && (StashSearchBox->HasKeyboardFocus() || StashSearchBox->HasFocusedDescendants());
	if ((Key == EKeys::Tab || Key == EKeys::I) && !bTyping)
	{
		if (!InKeyEvent.IsRepeat())
		{
			DeactivateWidget();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UPDInventoryScreenWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();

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
				RequestRegisterQuickslot(MenuItem, MenuSlot, Quickslot);
			}
		}
		else if (const FPDItemInstance* Hovered = FindHoveredBagItem(HoveredSlot))
		{
			RequestRegisterQuickslot(*Hovered, HoveredSlot, Quickslot);
		}
		else if (const FPDItemInstance* Selected = FindSelectedItem())
		{
			RequestRegisterQuickslot(*Selected, SelectedSlotIndex, Quickslot);
		}
		return FReply::Handled();
	}

	// 메뉴 입력 모드라 게임의 열기 입력은 오지 않는다. 연 키로 닫을 수 있게 여기서 받는다(Tab·I는 미리 받기에서도 받는다).
	if (Key == EKeys::Tab || Key == EKeys::I || Key == EKeys::Escape)
	{
		if (!InKeyEvent.IsRepeat())
		{
			DeactivateWidget();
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

bool UPDInventoryScreenWidget::TryBindInventory()
{
	APlayerController* PlayerController = GetOwningPlayer();
	const APDPlayerState* PlayerState = PlayerController ? PlayerController->GetPlayerState<APDPlayerState>() : nullptr;
	UPDInventoryComponent* FoundInventory = PlayerState ? PlayerState->GetInventoryComponent() : nullptr;
	UPDInventoryCommandComponent* FoundCommands = PlayerController ? PlayerController->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	if (!FoundInventory || !FoundCommands)
	{
		return false;
	}

	if (Inventory == FoundInventory && Commands == FoundCommands)
	{
		return true;
	}

	UnbindInventory();
	Inventory = FoundInventory;
	Commands = FoundCommands;
	Inventory->OnInventoryChanged.AddDynamic(this, &ThisClass::HandleInventoryChanged);
	Commands->OnCommandCompleted.AddDynamic(this, &ThisClass::HandleCommandCompleted);
	Commands->OnOpenedContainerChanged.AddDynamic(this, &ThisClass::HandleOpenedContainerChanged);
	BindContainer(Commands->GetOpenedContainer());
	return true;
}

void UPDInventoryScreenWidget::UnbindInventory()
{
	if (Inventory)
	{
		Inventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleInventoryChanged);
	}
	if (Commands)
	{
		Commands->OnCommandCompleted.RemoveDynamic(this, &ThisClass::HandleCommandCompleted);
		Commands->OnOpenedContainerChanged.RemoveDynamic(this, &ThisClass::HandleOpenedContainerChanged);
	}
	BindContainer(nullptr);
	Inventory = nullptr;
	Commands = nullptr;
}

void UPDInventoryScreenWidget::HandleOpenedContainerChanged()
{
	BindContainer(Commands ? Commands->GetOpenedContainer() : nullptr);
}

void UPDInventoryScreenWidget::BindContainer(UPDLootContainerComponent* Container)
{
	if (BoundContainer == Container)
	{
		RefreshExternal();
		return;
	}

	if (BoundContainer)
	{
		BoundContainer->OnContainerChanged.RemoveDynamic(this, &ThisClass::HandleContainerChanged);
	}

	BoundContainer = Container;
	KnownRevealedIds.Reset();
	if (BoundContainer)
	{
		BoundContainer->OnContainerChanged.AddDynamic(this, &ThisClass::HandleContainerChanged);

		// 이미 드러나 있던 아이템은 새로 드러난 것으로 알리지 않는다.
		const APlayerController* PlayerController = GetOwningPlayer();
		const APlayerState* Viewer = PlayerController ? PlayerController->PlayerState.Get() : nullptr;
		for (const FPDItemContainerEntry& Entry : BoundContainer->GetContainer().GetEntries())
		{
			if (BoundContainer->IsRevealedFor(Viewer, Entry.Item.InstanceId))
			{
				KnownRevealedIds.Add(Entry.Item.InstanceId);
			}
		}
	}
	HideItemMenu();
	RefreshExternal();
}

void UPDInventoryScreenWidget::HandleContainerChanged()
{
	RefreshExternal();
}

bool UPDInventoryScreenWidget::IsStashOpen() const
{
	return Commands && Commands->IsStashOpen();
}

void UPDInventoryScreenWidget::RefreshExternal()
{
	if (!Widget_ExternalInventory)
	{
		return;
	}

	if (IsStashOpen() && ExternalGrid)
	{
		RefreshStashPanel();
		return;
	}

	// 상자·시체도 오른쪽 컬럼 너비에 맞는 격자로 그린다.
	ResetStashSearch();
	if (ExternalGrid)
	{
		ExternalGrid->SetColumnOverride(FMath::Max(1, GetDefault<UPDInventoryUISettings>()->ScreenGridColumns - 2));
	}

	if (!BoundContainer || !ExternalGrid)
	{
		Widget_ExternalInventory->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const APlayerController* PlayerController = GetOwningPlayer();
	const APlayerState* Viewer = PlayerController ? PlayerController->PlayerState.Get() : nullptr;

	const FText Title = BoundContainer->GetDisplayName().IsEmpty()
		? PDInventoryUI::GetText(TEXT("Container.Title"))
		: BoundContainer->GetDisplayName();
	Widget_ExternalInventory->SetPanelTitle(Title);
	Widget_ExternalInventory->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	const FPDItemContainer& Container = BoundContainer->GetContainer();
	if (ExternalSection)
	{
		ExternalSection->SetSectionTitle(Container.GetSlotCapacity() > 0
			? FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")), FText::AsNumber(Container.GetUsedSlotCount()), FText::AsNumber(Container.GetSlotCapacity()))
			: FText::Format(PDInventoryUI::GetText(TEXT("Format.SlotsUnlimited")), FText::AsNumber(Container.GetUsedSlotCount())));
	}
	ExternalGrid->RefreshContainer(*BoundContainer, Viewer, GetCellSize());

	// 새로 드러난 아이템을 알린다. 소리·효과는 WBP가 이 알림에 붙인다.
	for (const FPDItemContainerEntry& Entry : Container.GetEntries())
	{
		if (!KnownRevealedIds.Contains(Entry.Item.InstanceId) && BoundContainer->IsRevealedFor(Viewer, Entry.Item.InstanceId))
		{
			KnownRevealedIds.Add(Entry.Item.InstanceId);
			const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Entry.Item);
			OnContainerItemRevealed(Entry.Item, Definition && Definition->FindTrait<UPDItemRevealHighlightTrait>() != nullptr);
		}
	}
}

void UPDInventoryScreenWidget::RefreshStashPanel()
{
	const UPDStashAccessComponent* Access = Commands ? Commands->GetOpenedStashAccess() : nullptr;
	const FText Title = Access && !Access->GetDisplayName().IsEmpty()
		? Access->GetDisplayName()
		: PDInventoryUI::GetText(TEXT("Stash.Title"));
	Widget_ExternalInventory->SetPanelTitle(Title);
	Widget_ExternalInventory->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (!Inventory)
	{
		return;
	}

	const FPDItemContainer& Stash = Inventory->GetStash();
	if (ExternalSection)
	{
		ExternalSection->SetSectionTitle(FText::Format(
			PDInventoryUI::GetText(TEXT("Format.Slots")),
			FText::AsNumber(Stash.GetUsedSlotCount()),
			FText::AsNumber(Stash.GetSlotCapacity())));
	}
	if (StashSearchRow)
	{
		StashSearchRow->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}

	// 창고 전체를 한 격자로 표시한다. 검색 결과도 같은 격자 영역에서 스크롤한다.
	const bool bSearching = !StashFilter.TrimStartAndEnd().IsEmpty();
	if (bSearching)
	{
		const int32 Matches = ExternalGrid->RefreshStash(*Inventory, GetCellSize(), StashFilter);
		if (StashSearchCount)
		{
			StashSearchCount->SetText(FText::Format(PDInventoryUI::GetText(TEXT("Stash.SearchCount")), FText::AsNumber(Matches)));
		}
		return;
	}
	ExternalGrid->RefreshStash(*Inventory, GetCellSize());
	if (StashSearchCount)
	{
		StashSearchCount->SetText(FText::GetEmpty());
	}
}

void UPDInventoryScreenWidget::BuildStashSearch()
{
	const UPDUITheme* Theme = UPDUITheme::Resolve(this);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();

	StashSearchBox = WidgetTree->ConstructWidget<UEditableTextBox>();
	StashSearchBox->SetHintText(PDInventoryUI::GetText(TEXT("Stash.SearchHint")));
	FEditableTextBoxStyle Style = StashSearchBox->GetWidgetStyle();
	Style.BackgroundImageNormal.TintColor = Theme->Surface;
	Style.BackgroundImageHovered.TintColor = Theme->Surface;
	Style.BackgroundImageFocused.TintColor = Theme->Surface;
	Style.ForegroundColor = Theme->Foreground;
	Style.TextStyle.Font.Size = PDInventoryUI::GetLabelFontSize(*Theme);
	StashSearchBox->SetWidgetStyle(Style);
	StashSearchBox->OnTextChanged.AddDynamic(this, &ThisClass::HandleStashSearchChanged);
	Row->AddChildToHorizontalBox(StashSearchBox)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	StashSearchCount = WidgetTree->ConstructWidget<UTextBlock>();
	FSlateFontInfo CountFont = StashSearchCount->GetFont();
	CountFont.Size = PDInventoryUI::GetSmallFontSize(*Theme);
	StashSearchCount->SetFont(CountFont);
	StashSearchCount->SetColorAndOpacity(Theme->Muted);
	UHorizontalBoxSlot* CountSlot = Row->AddChildToHorizontalBox(StashSearchCount);
	CountSlot->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 0.0f));
	CountSlot->SetVerticalAlignment(VAlign_Center);

	StashSortButton = WidgetTree->ConstructWidget<UButton>();
	FButtonStyle ButtonStyle = StashSortButton->GetStyle();
	ButtonStyle.Normal.TintColor = FSlateColor(Theme->Surface);
	ButtonStyle.Hovered.TintColor = FSlateColor(Theme->Accent);
	ButtonStyle.Pressed.TintColor = FSlateColor(Theme->Accent);
	StashSortButton->SetStyle(ButtonStyle);
	UTextBlock* SortLabel = WidgetTree->ConstructWidget<UTextBlock>();
	SortLabel->SetText(PDInventoryUI::GetText(TEXT("Stash.Sort")));
	FSlateFontInfo SortFont = SortLabel->GetFont();
	SortFont.Size = PDInventoryUI::GetLabelFontSize(*Theme);
	SortLabel->SetFont(SortFont);
	SortLabel->SetColorAndOpacity(Theme->Foreground);
	StashSortButton->SetContent(SortLabel);
	StashSortButton->OnClicked.AddDynamic(this, &ThisClass::HandleStashSortClicked);
	UHorizontalBoxSlot* SortSlot = Row->AddChildToHorizontalBox(StashSortButton);
	SortSlot->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 0.0f));
	SortSlot->SetVerticalAlignment(VAlign_Center);

	Row->SetVisibility(ESlateVisibility::Collapsed);
	StashSearchRow = Row;
}

void UPDInventoryScreenWidget::HandleStashSearchChanged(const FText& Text)
{
	StashFilter = Text.ToString();
	if (ExternalItemsScroll) ExternalItemsScroll->ScrollToStart();
	if (IsStashOpen())
	{
		RefreshStashPanel();
	}
}

void UPDInventoryScreenWidget::HandleStashSortClicked()
{
	if (!Inventory || !IsStashOpen() || Inventory->GetStash().IsEmpty())
	{
		return;
	}
	HideItemMenu();
	Submit(MakeCommand(EPDInventoryCommandType::SortStash, FPDItemInstance(), INDEX_NONE));
}

void UPDInventoryScreenWidget::ResetStashSearch()
{
	StashColumnsScreenWidth = -1.0f;
	if (StashSearchRow)
	{
		StashSearchRow->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (!StashFilter.IsEmpty())
	{
		StashFilter.Reset();
		if (StashSearchBox)
		{
			StashSearchBox->SetText(FText::GetEmpty());
		}
	}
}

void UPDInventoryScreenWidget::UpdateStashColumns(const FGeometry& ScreenGeometry)
{
	if (!IsStashOpen() || !ExternalGrid || !Widget_ExternalInventory || !Widget_ExternalInventory->IsVisible())
	{
		return;
	}
	const float ScreenWidth = ScreenGeometry.GetLocalSize().X;
	if (FMath::IsNearlyEqual(ScreenWidth, StashColumnsScreenWidth, 1.0f))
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
	const float Available = (PanelRight - GridLeft - Inset) / GridGeometry.Scale - PDInventoryScreen::StashScrollbarAllowance;
	const UPDInventoryUISettings* Settings = GetDefault<UPDInventoryUISettings>();
	const int32 Columns = PDInventoryUI::CalcGridColumns(Available, GetCellSize(), Settings->GridColumns, Settings->StashMaxColumns);
	StashColumnsScreenWidth = ScreenWidth;
	if (Columns != ExternalGrid->GetColumns())
	{
		UE_LOG(LogPDUI, Log, TEXT("Stash grid columns %d -> %d (available %.0f, cell %.0f)."), ExternalGrid->GetColumns(), Columns, Available, GetCellSize());
		ExternalGrid->SetColumnOverride(Columns);
		RefreshStashPanel();
	}
}

bool UPDInventoryScreenWidget::DropOnFilteredStash(UPDInventoryDragDropOperation& Operation)
{
	if (!Inventory || !IsStashOpen())
	{
		return false;
	}
	if (Operation.bFromSafePocket) return TransferSafePocket(Operation, EPDInventoryLocation::Stash, INDEX_NONE, false);
	if (Operation.bFromContainer)
	{
		// 검색 보기의 칸은 실제 자리가 아니다. 창고 안 정리는 검색을 지운 뒤에 한다.
		ShowStatus(PDInventoryUI::GetText(TEXT("Stash.SearchMoveBlocked")));
		return true;
	}
	FPDInventoryCommand Command = MakeCommand(
		Operation.bFromEquipment ? EPDInventoryCommandType::PutEquipmentIntoStash : EPDInventoryCommandType::PutIntoStash,
		Operation.Item,
		Operation.SourceSlot);
	Command.TargetSlot = INDEX_NONE;
	return Submit(Command);
}

void UPDInventoryScreenWidget::TryOpenInventoryStash()
{
	// 거점·정거장에는 인벤토리와 함께 여는 창고가 있다. 상자·시체를 열어 둔 상태면 그것이 먼저다.
	if (Commands && !Commands->GetOpenedContainer() && !Commands->IsStashOpen() &&
		UPDStashAccessComponent::FindInventoryStash(GetWorld()))
	{
		// 정거장에서 출격 준비를 마쳤으면 서버가 창고를 열지 않는다. 요청 대신 이유를 보인다.
		if (Commands->IsStationServiceLocked())
		{
			ShowStatus(PDInventoryUI::GetText(TEXT("Stash.ReadyLocked")));
			return;
		}
		Commands->RequestOpenInventoryStash();
	}
}

void UPDInventoryScreenWidget::HandleInventoryChanged()
{
	if (PendingRevision != INDEX_NONE && Inventory && Inventory->GetRevision() >= PendingRevision)
	{
		ClearPending();
	}

	// 메뉴가 가리키던 아이템이 바뀌었을 수 있다.
	HideItemMenu();
	RefreshAll();
}

void UPDInventoryScreenWidget::HandleCommandCompleted(const FPDInventoryCommandResult& Result)
{
	const bool bOwnRequest = bSubmitting || Result.RequestId == PendingRequestId;
	LastCompletedRequestId = FMath::Max(LastCompletedRequestId, Result.RequestId);
	if (!bOwnRequest)
	{
		return;
	}

	if (Result.RequestId == PendingRequestId)
	{
		// 결과가 복제보다 먼저 올 수 있다. 결과의 Revision이 화면에 도착할 때까지 기다린다.
		if (Inventory && Inventory->GetRevision() < Result.Revision)
		{
			PendingRevision = Result.Revision;
		}
		else
		{
			ClearPending();
		}
	}

	const FText Message = PDInventoryUI::DescribeResult(Result);
	if (!Message.IsEmpty())
	{
		ShowStatus(Message);
	}
}

void UPDInventoryScreenWidget::RefreshAll()
{
	if (!Inventory)
	{
		if (BagSection)
		{
			BagSection->SetSectionTitle(PDInventoryUI::GetText(TEXT("Bag.Loading")));
		}
		return;
	}

	// 선택한 아이템이 옮겨지거나 사라졌으면 선택을 푼다.
	if (SelectedSlotIndex != INDEX_NONE && !FindSelectedItem())
	{
		SelectedSlotIndex = INDEX_NONE;
		SelectedItemId.Invalidate();
	}

	Widget_EquipmentPanel->Refresh(*Inventory);
	if (SafePocketSection && SafePocketGrid)
	{
		SafePocketGrid->RefreshSafePocket(*Inventory, GetCellSize());
		SafePocketSection->SetSectionTitle(FText::Format(PDInventoryUI::GetText(TEXT("SafePocket.Title")),
			FText::AsNumber(Inventory->GetSafePocket().GetUsedSlotCount())));
	}
	if (BagGrid)
	{
		BagGrid->Refresh(*Inventory, GetCellSize());
	}
	if (BackpackSection && BackpackGrid)
	{
		const int32 Capacity = Inventory->GetStorageSlotCapacity(UPDInventoryComponent::BackpackSlot);
		BackpackSection->SetVisibility(Capacity > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (Capacity > 0)
		{
			BackpackGrid->Refresh(*Inventory, GetCellSize(), UPDInventoryComponent::BackpackSlot);
			int32 Used = 0;
			for (const FPDItemContainerEntry& Entry : Inventory->GetEntries())
				Used += Inventory->FindStorageEquipmentSlot(Entry.SlotIndex) == UPDInventoryComponent::BackpackSlot ? 1 : 0;
			BackpackSection->SetSectionTitle(FText::Format(PDInventoryUI::GetText(TEXT("Backpack.Title")), FText::AsNumber(Used), FText::AsNumber(Capacity)));
		}
	}
	if (BodyArmorSection && BodyArmorGrid)
	{
		const int32 Capacity = Inventory->GetStorageSlotCapacity(UPDInventoryComponent::BodyArmorSlot);
		BodyArmorSection->SetVisibility(Capacity > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (Capacity > 0)
		{
			BodyArmorGrid->Refresh(*Inventory, GetCellSize(), UPDInventoryComponent::BodyArmorSlot);
			int32 Used = 0;
			for (const FPDItemContainerEntry& Entry : Inventory->GetEntries())
			{
				Used += Inventory->FindStorageEquipmentSlot(Entry.SlotIndex) == UPDInventoryComponent::BodyArmorSlot ? 1 : 0;
			}
			BodyArmorSection->SetSectionTitle(FText::Format(PDInventoryUI::GetText(TEXT("BodyArmor.Title")), FText::AsNumber(Used), FText::AsNumber(Capacity)));
		}
	}
	RefreshSectionTitle();
	RefreshExternal();
}

void UPDInventoryScreenWidget::RefreshSectionTitle()
{
	if (!BagSection || !Inventory)
	{
		return;
	}
	const int32 Capacity = Inventory->GetBaseSlotCapacity();
	int32 Used = 0;
	for (const FPDItemContainerEntry& Entry : Inventory->GetEntries())
		Used += Capacity == 0 || Entry.SlotIndex < Capacity ? 1 : 0;
	BagSection->SetSectionTitle(Capacity > 0
		? FText::Format(PDInventoryUI::GetText(TEXT("Base.Title")), FText::AsNumber(Used), FText::AsNumber(Capacity))
		: FText::Format(PDInventoryUI::GetText(TEXT("Base.UnlimitedTitle")), FText::AsNumber(Used)));
	Widget_PlayerInventory->SetPanelTitle(FText::Format(PDInventoryUI::GetText(TEXT("Carried.WeightTitle")), PDInventoryUI::MakeWeightText(*Inventory)));
}

bool UPDInventoryScreenWidget::Submit(const FPDInventoryCommand& Command)
{
	if (!Inventory || !Commands)
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.NotReady")));
		return false;
	}

	if (IsRequestPending())
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.Pending")));
		return false;
	}

	HideItemMenu();

	int32 RequestId = INDEX_NONE;
	{
		TGuardValue<bool> SubmittingGuard(bSubmitting, true);
		RequestId = Commands->SubmitCommand(Command);
	}

	// 리슨 호스트는 보내는 도중에 결과까지 끝난다. 결과가 아직 없을 때만 기다린다.
	if (RequestId > LastCompletedRequestId)
	{
		PendingRequestId = RequestId;
		PendingRevision = INDEX_NONE;
		PendingElapsed = 0.0f;
	}
	return true;
}

void UPDInventoryScreenWidget::ClearPending()
{
	PendingRequestId = INDEX_NONE;
	PendingRevision = INDEX_NONE;
	PendingElapsed = 0.0f;
}

void UPDInventoryScreenWidget::ShowStatus(const FText& Message)
{
	UE_LOG(LogPDUI, Log, TEXT("Inventory status: %s"), *Message.ToString());
	if (!Text_Status)
	{
		return;
	}

	Text_Status->SetText(Message);
	Text_Status->SetVisibility(ESlateVisibility::HitTestInvisible);
	StatusRemaining = StatusDuration;
}

FPDInventoryCommand UPDInventoryScreenWidget::MakeCommand(
	const EPDInventoryCommandType Type,
	const FPDItemInstance& Source,
	const int32 SourceSlot)
{
	FPDInventoryCommand Command;
	Command.Type = Type;
	Command.SourceSlot = SourceSlot;
	Command.ExpectedSourceId = Source.InstanceId;
	Command.ExpectedSourceQuantity = Source.Quantity;
	return Command;
}

UPDInventoryDragDropOperation* UPDInventoryScreenWidget::BeginDrag(
	const FPDItemInstance& Item,
	const int32 SourceSlot,
	const bool bFromEquipment,
	const bool bFromContainer)
{
	if (!Inventory || IsRequestPending() || (bFromContainer && !HasExternal()))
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
	Operation->Pivot = EDragPivot::CenterCenter;
	Operation->OnDragCancelled.AddDynamic(this, &ThisClass::HandleDragCancelled);

	if (const TSubclassOf<UPDInventoryItemWidget> ItemClass = GetDefault<UPDInventoryUISettings>()->ItemWidgetClass.LoadSynchronous())
	{
		UPDInventoryItemWidget* Visual = CreateWidget<UPDInventoryItemWidget>(this, ItemClass);
		Visual->Setup(nullptr, Item, SourceSlot, PDInventoryUI::GetSlotPaintSize(GetCellSize()));
		Visual->MakeHitTestInvisibleRecursive();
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

	SubmitDrop(Operation->Item, Operation->SourceSlot, Operation->bFromEquipment, Operation->Item.Quantity);
}

bool UPDInventoryScreenWidget::CanDropOnInventorySlot(
	const UPDInventoryDragDropOperation& Operation,
	const int32 TargetSlot,
	const bool bForceSwap) const
{
	if (!Inventory || IsRequestPending())
	{
		return false;
	}

	// 상자·창고의 아이템은 빈 칸이면 그 자리, 아니면 같은 종류부터 채워 가져온다.
	if (Operation.bFromContainer)
	{
		return HasExternal();
	}

	const FPDItemInstance* Target = Inventory->GetContainer().FindBySlot(TargetSlot);
	if (Operation.bFromEquipment)
	{
		// 빈 슬롯이면 해제, 무기가 있으면 그 무기와 맞바꾼다.
		return !Target || Inventory->CanEquipToSlot(*Target, Operation.SourceSlot);
	}

	// 같은 자리(그대로), 빈 슬롯(옮기기), 같은 종류(합치기), 다른 아이템(바꾸기) 모두 놓을 수 있다.
	return true;
}

bool UPDInventoryScreenWidget::DropOnInventorySlot(
	UPDInventoryDragDropOperation& Operation,
	const int32 TargetSlot,
	const bool bForceSwap)
{
	if (!Inventory)
	{
		return false;
	}
	if (Operation.bFromSafePocket) return TransferSafePocket(Operation, EPDInventoryLocation::Inventory, TargetSlot, bForceSwap);

	if (Operation.bFromContainer)
	{
		const EPDInventoryCommandType Type = IsStashOpen() ? EPDInventoryCommandType::TakeFromStash : EPDInventoryCommandType::TakeFromContainer;
		FPDInventoryCommand Command = MakeCommand(Type, Operation.Item, Operation.SourceSlot);
		Command.TargetSlot = TargetSlot;
		return Submit(Command);
	}

	const FPDItemInstance* Target = Inventory->GetContainer().FindBySlot(TargetSlot);
	if (!Operation.bFromEquipment)
	{
		if (TargetSlot == Operation.SourceSlot)
		{
			return true;
		}

		EPDInventoryCommandType Type = EPDInventoryCommandType::Move;
		if (Target)
		{
			// Ctrl을 누르고 놓으면 같은 종류여도 합치지 않고 자리를 바꾼다.
			Type = !bForceSwap && PDInventoryScreen::CanMerge(this, Operation.Item, *Target)
				? EPDInventoryCommandType::Merge
				: EPDInventoryCommandType::Swap;
		}

		FPDInventoryCommand Command = MakeCommand(Type, Operation.Item, Operation.SourceSlot);
		Command.TargetSlot = TargetSlot;
		Command.ExpectedTargetId = Target ? Target->InstanceId : FGuid();
		return Submit(Command);
	}

	if (!Target)
	{
		FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Unequip, Operation.Item, Operation.SourceSlot);
		Command.TargetSlot = TargetSlot;
		return Submit(Command);
	}

	if (!Inventory->CanEquipToSlot(*Target, Operation.SourceSlot))
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.SwapNeedsWeapon")));
		return false;
	}

	// 그 슬롯의 무기를 장착하고, 끌어 온 장착 무기는 그 슬롯으로 간다.
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Equip, *Target, TargetSlot);
	Command.TargetSlot = Operation.SourceSlot;
	Command.ExpectedTargetId = Operation.Item.InstanceId;
	return Submit(Command);
}

bool UPDInventoryScreenWidget::CanDropOnSafePocket(const UPDInventoryDragDropOperation& Operation) const
{
	if (!Inventory || IsRequestPending() || Operation.bFromSafePocket) return false;
	const FPDItemInstance* Stored = Inventory->GetSafePocket().FindBySlot(0);
	return !Operation.bFromEquipment || !Stored || Inventory->CanEquipToSlot(*Stored, Operation.SourceSlot);
}

bool UPDInventoryScreenWidget::DropOnSafePocket(UPDInventoryDragDropOperation& Operation, bool bForceSwap)
{
	return CanDropOnSafePocket(Operation) && TransferSafePocket(Operation, EPDInventoryLocation::SafePocket, 0, bForceSwap);
}

bool UPDInventoryScreenWidget::TransferSafePocket(const UPDInventoryDragDropOperation& Operation,
	EPDInventoryLocation Target, int32 TargetSlot, bool bForceSwap)
{
	if (!Inventory || IsRequestPending()) return false;
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::TransferSafePocket, Operation.Item, Operation.SourceSlot);
	Command.SourceLocation = Operation.bFromSafePocket ? EPDInventoryLocation::SafePocket :
		Operation.bFromEquipment ? EPDInventoryLocation::Equipment : Operation.bFromContainer ?
		(IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer) : EPDInventoryLocation::Inventory;
	Command.TargetLocation = Target;
	Command.TargetSlot = TargetSlot;
	Command.bForceSwap = bForceSwap;
	const FPDItemContainer* Container = nullptr;
	switch (Target)
	{
	case EPDInventoryLocation::SafePocket: Container = &Inventory->GetSafePocket(); break;
	case EPDInventoryLocation::Inventory: Container = &Inventory->GetContainer(); break;
	case EPDInventoryLocation::Equipment: Container = &Inventory->GetEquipment(); break;
	case EPDInventoryLocation::Stash: Container = &Inventory->GetStash(); break;
	case EPDInventoryLocation::LootContainer: Container = BoundContainer ? &BoundContainer->GetContainer() : nullptr; break;
	}
	if (!Container) return false;
	if (const FPDItemInstance* Existing = Container->FindBySlot(TargetSlot)) Command.ExpectedTargetId = Existing->InstanceId;
	if (Operation.bChooseQuantity && Operation.Item.Quantity > 1)
	{
		AskQuantity(PDInventoryUI::GetText(TEXT("SafePocket.TransferTitle")), Operation.Item, 1, Operation.Item.Quantity, Operation.Item.Quantity,
			[WeakThis = TWeakObjectPtr<ThisClass>(this), Command](int32 Quantity) mutable
			{
				Command.Quantity = Quantity;
				if (ThisClass* Screen = WeakThis.Get()) Screen->Submit(Command);
			});
		return true;
	}
	return Submit(Command);
}

void UPDInventoryScreenWidget::WithdrawSafePocket(const FPDItemInstance& Item, bool bChooseQuantity)
{
	UPDInventoryDragDropOperation* Operation = NewObject<UPDInventoryDragDropOperation>(this);
	Operation->Item = Item;
	Operation->SourceSlot = 0;
	Operation->bFromSafePocket = true;
	Operation->bChooseQuantity = bChooseQuantity;
	TransferSafePocket(*Operation, EPDInventoryLocation::Inventory, INDEX_NONE, false);
}

bool UPDInventoryScreenWidget::CanDropOnEquipmentSlot(
	const UPDInventoryDragDropOperation& Operation,
	const int32 EquipmentSlot) const
{
	if (!Inventory || IsRequestPending() || EquipmentSlot == INDEX_NONE)
	{
		return false;
	}

	// 상자·창고의 무기는 빈 장착칸에만 넣는다.
	if (Operation.bFromContainer)
	{
		FPDItemInstance Current;
		return HasExternal() && Inventory->CanEquipToSlot(Operation.Item, EquipmentSlot) && !Inventory->GetEquippedItem(EquipmentSlot, Current);
	}
	if (!Inventory->CanEquipToSlot(Operation.Item, EquipmentSlot)) return false;
	FPDItemInstance Other;
	return !Operation.bFromEquipment || !Inventory->GetEquippedItem(EquipmentSlot, Other) || Inventory->CanEquipToSlot(Other, Operation.SourceSlot);
}

bool UPDInventoryScreenWidget::DropOnEquipmentSlot(
	UPDInventoryDragDropOperation& Operation,
	const int32 EquipmentSlot)
{
	if (!Inventory || EquipmentSlot == INDEX_NONE)
	{
		return false;
	}
	if (Operation.bFromSafePocket) return TransferSafePocket(Operation, EPDInventoryLocation::Equipment, EquipmentSlot, false);

	FPDItemInstance Current;
	const bool bOccupied = Inventory->GetEquippedItem(EquipmentSlot, Current);

	if (Operation.bFromContainer)
	{
		if (!Inventory->CanEquipToSlot(Operation.Item, EquipmentSlot))
		{
			ShowStatus(PDInventoryUI::GetText(TEXT("Status.EquipNeedsWeapon")));
			return false;
		}
		if (bOccupied)
		{
			ShowStatus(PDInventoryUI::GetText(TEXT("Status.TakeNeedsEmptyEquipment")));
			return false;
		}

		const EPDInventoryCommandType Type = IsStashOpen()
			? EPDInventoryCommandType::TakeFromStashToEquipment
			: EPDInventoryCommandType::TakeFromContainerToEquipment;
		FPDInventoryCommand Command = MakeCommand(Type, Operation.Item, Operation.SourceSlot);
		Command.TargetSlot = EquipmentSlot;
		return Submit(Command);
	}

	if (Operation.bFromEquipment)
	{
		if (EquipmentSlot == Operation.SourceSlot)
		{
			return true;
		}

		FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::MoveEquipment, Operation.Item, Operation.SourceSlot);
		Command.TargetSlot = EquipmentSlot;
		Command.ExpectedTargetId = bOccupied ? Current.InstanceId : FGuid();
		return Submit(Command);
	}

	if (!Inventory->CanEquipToSlot(Operation.Item, EquipmentSlot))
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.EquipNeedsWeapon")));
		return false;
	}

	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Equip, Operation.Item, Operation.SourceSlot);
	Command.TargetSlot = EquipmentSlot;
	Command.ExpectedTargetId = bOccupied ? Current.InstanceId : FGuid();
	return Submit(Command);
}

bool UPDInventoryScreenWidget::CanDropOnContainerSlot(
	const UPDInventoryDragDropOperation& Operation,
	const int32 ContainerSlot,
	const bool bForceSwap) const
{
	return Inventory && HasExternal() && !IsRequestPending() && ContainerSlot != INDEX_NONE;
}

bool UPDInventoryScreenWidget::DropOnContainerSlot(
	UPDInventoryDragDropOperation& Operation,
	const int32 ContainerSlot,
	const bool bForceSwap)
{
	if (!Inventory || !HasExternal())
	{
		return false;
	}
	if (Operation.bFromSafePocket) return TransferSafePocket(Operation,
		IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer, ContainerSlot, bForceSwap);

	if (IsStashOpen())
	{
		if (!Operation.bFromContainer)
		{
			FPDInventoryCommand Command = MakeCommand(
				Operation.bFromEquipment ? EPDInventoryCommandType::PutEquipmentIntoStash : EPDInventoryCommandType::PutIntoStash,
				Operation.Item,
				Operation.SourceSlot);
			Command.TargetSlot = ContainerSlot;
			return Submit(Command);
		}

		// 창고 안 정리는 인벤토리 안과 같다. 빈 칸은 옮기기, 같은 종류는 합치기, 그 밖은 바꾸기다.
		if (ContainerSlot == Operation.SourceSlot)
		{
			return true;
		}

		const FPDItemInstance* Target = Inventory->GetStash().FindBySlot(ContainerSlot);
		EPDInventoryCommandType Type = EPDInventoryCommandType::MoveInStash;
		if (Target)
		{
			// Ctrl을 누르고 놓으면 같은 종류여도 합치지 않고 자리를 바꾼다.
			Type = !bForceSwap && PDInventoryScreen::CanMerge(this, Operation.Item, *Target)
				? EPDInventoryCommandType::MergeInStash
				: EPDInventoryCommandType::SwapInStash;
		}

		FPDInventoryCommand Command = MakeCommand(Type, Operation.Item, Operation.SourceSlot);
		Command.TargetSlot = ContainerSlot;
		Command.ExpectedTargetId = Target ? Target->InstanceId : FGuid();
		return Submit(Command);
	}

	// 상자 안의 정리는 하지 않는다. 끈 아이템은 제자리다.
	if (Operation.bFromContainer)
	{
		return true;
	}

	FPDInventoryCommand Command = MakeCommand(
		Operation.bFromEquipment ? EPDInventoryCommandType::PutEquipmentIntoContainer : EPDInventoryCommandType::PutIntoContainer,
		Operation.Item,
		Operation.SourceSlot);
	Command.TargetSlot = ContainerSlot;
	return Submit(Command);
}

void UPDInventoryScreenWidget::QuickMove(const FPDItemInstance& Item, const int32 SlotIndex, const bool bFromContainer)
{
	// 반대쪽 보관함이 열려 있지 않으면 옮기지 않는다.
	if (!Inventory || !HasExternal())
	{
		return;
	}

	HideItemMenu();
	const bool bStash = IsStashOpen();
	if (!bFromContainer)
	{
		FPDInventoryCommand Command = MakeCommand(
			bStash ? EPDInventoryCommandType::PutIntoStash : EPDInventoryCommandType::PutIntoContainer,
			Item,
			SlotIndex);
		Command.TargetSlot = INDEX_NONE;
		Submit(Command);
		return;
	}

	// 무기는 바닥에서 주울 때처럼 빈 장착칸이 먼저다. 없으면 인벤토리로 가져온다.
	const bool bToEquipment = Inventory->FindEquipmentSlotFor(Item) != INDEX_NONE;
	EPDInventoryCommandType Type = bToEquipment
		? EPDInventoryCommandType::TakeFromContainerToEquipment
		: EPDInventoryCommandType::TakeFromContainer;
	if (bStash)
	{
		Type = bToEquipment ? EPDInventoryCommandType::TakeFromStashToEquipment : EPDInventoryCommandType::TakeFromStash;
	}
	FPDInventoryCommand Command = MakeCommand(Type, Item, SlotIndex);
	Command.TargetSlot = INDEX_NONE;
	Submit(Command);
}

void UPDInventoryScreenWidget::ShowItemMenu(
	const FPDItemInstance& Item,
	const int32 SlotIndex,
	const bool bEquipment,
	const FVector2D& ScreenPosition)
{
	FVector2D ViewportPosition;
	if (!Inventory || IsRequestPending() || !PrepareItemMenu(ScreenPosition, ViewportPosition))
	{
		return;
	}

	const bool bHeld = bEquipment && Inventory->GetSelectedEquipmentSlot() == SlotIndex;
	const int32 RegisteredQuickslot = bEquipment ? INDEX_NONE : Inventory->FindQuickslotFor(Item.ItemId);
	ItemMenu->Configure(this, Item, SlotIndex, bEquipment, bHeld, RegisteredQuickslot, ViewportPosition);
}

bool UPDInventoryScreenWidget::PrepareItemMenu(const FVector2D& ScreenPosition, FVector2D& OutViewportPosition)
{
	HideTooltip();
	if (!ItemMenu)
	{
		const TSubclassOf<UPDItemActionMenuWidget> MenuClass = GetDefault<UPDInventoryUISettings>()->ActionMenuClass.LoadSynchronous();
		if (!MenuClass)
		{
			UE_LOG(LogPDUI, Warning, TEXT("Item action menu class is not set. Check Project Settings > Game > PADO Inventory UI."));
			return false;
		}
		ItemMenu = CreateWidget<UPDItemActionMenuWidget>(GetOwningPlayer(), MenuClass);
		ItemMenu->OnDismissed.AddDynamic(this, &ThisClass::HandleItemMenuDismissed);
	}

	// 위젯 트리는 화면에 올릴 때 만들어지므로 먼저 올린 뒤 내용을 채운다.
	if (!ItemMenu->IsInViewport())
	{
		ItemMenu->AddToPlayerScreen(PDInventoryScreen::ItemMenuZOrder);
	}

	// 메뉴 캔버스는 뷰포트 좌표(DPI 적용)를 쓴다. 누른 위치를 그 좌표로 바꾼다.
	FVector2D PixelPosition;
	USlateBlueprintLibrary::AbsoluteToViewport(this, ScreenPosition, PixelPosition, OutViewportPosition);
	return true;
}

void UPDInventoryScreenWidget::ShowStashItemMenu(
	const FPDItemInstance& Item,
	const int32 StashSlot,
	const FVector2D& ScreenPosition)
{
	// 창고 아이템의 동작은 나누기뿐이다. 나눌 수 없으면 메뉴를 띄우지 않는다.
	FVector2D ViewportPosition;
	if (!Inventory || IsRequestPending() || Item.Quantity < 2 || !PrepareItemMenu(ScreenPosition, ViewportPosition))
	{
		return;
	}

	ItemMenu->ConfigureForStash(this, Item, StashSlot, ViewportPosition);
}

void UPDInventoryScreenWidget::HideItemMenu()
{
	if (ItemMenu && ItemMenu->IsInViewport())
	{
		ItemMenu->RemoveFromParent();

		// 메뉴 버튼이 가져간 초점을 돌려받아야 Tab·I로 닫을 수 있다.
		if (IsActivated())
		{
			SetFocus();
		}
	}
}

void UPDInventoryScreenWidget::HandleItemMenuDismissed()
{
	HideItemMenu();
}

void UPDInventoryScreenWidget::ShowTooltip(const FPDItemInstance& Item)
{
	if (ItemMenu && ItemMenu->IsInViewport())
	{
		return;
	}

	if (!Tooltip)
	{
		const TSubclassOf<UPDItemTooltipWidget> TooltipClass = GetDefault<UPDInventoryUISettings>()->TooltipClass.LoadSynchronous();
		if (!TooltipClass)
		{
			return;
		}
		Tooltip = CreateWidget<UPDItemTooltipWidget>(GetOwningPlayer(), TooltipClass);
	}

	if (!Tooltip->IsInViewport())
	{
		Tooltip->AddToPlayerScreen(PDInventoryScreen::TooltipZOrder);
	}

	Tooltip->Configure(Item, Inventory ? Inventory->FindQuickslotFor(Item.ItemId) : INDEX_NONE);
	Tooltip->SetVisibility(ESlateVisibility::HitTestInvisible);
	Tooltip->SetPositionInViewport(UWidgetLayoutLibrary::GetMousePositionOnViewport(this) + PDInventoryScreen::TooltipOffset, false);
	bTooltipVisible = true;
}

void UPDInventoryScreenWidget::HideTooltip()
{
	bTooltipVisible = false;
	if (Tooltip)
	{
		Tooltip->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDInventoryScreenWidget::RequestHold(const int32 EquipmentSlot)
{
	if (Commands)
	{
		HideItemMenu();
		Commands->SelectEquipmentSlot(EquipmentSlot);
	}
}

void UPDInventoryScreenWidget::RequestEquip(const FPDItemInstance& Item, const int32 InventorySlot)
{
	if (!Inventory)
	{
		return;
	}

	int32 TargetSlot = Inventory->FindEquipmentSlotFor(Item);
	if (TargetSlot == INDEX_NONE)
	{
		const int32 Selected = Inventory->GetSelectedEquipmentSlot();
		TargetSlot = Inventory->CanEquipToSlot(Item, Selected) ? Selected : Inventory->FindEquipmentSlotFor(Item, false);
	}
	if (TargetSlot == INDEX_NONE) return;

	FPDItemInstance Current;
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Equip, Item, InventorySlot);
	Command.TargetSlot = TargetSlot;
	Command.ExpectedTargetId = Inventory->GetEquippedItem(TargetSlot, Current) ? Current.InstanceId : FGuid();
	Submit(Command);
}

void UPDInventoryScreenWidget::RequestUnequip(const FPDItemInstance& Item, const int32 EquipmentSlot)
{
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Unequip, Item, EquipmentSlot);
	Command.TargetSlot = INDEX_NONE;
	Submit(Command);
}

void UPDInventoryScreenWidget::RequestSplit(const FPDItemInstance& Item, const int32 InventorySlot)
{
	if (Item.Quantity < 2)
	{
		return;
	}

	AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.SplitTitle")), Item, 1, Item.Quantity - 1, Item.Quantity / 2,
		[WeakThis = TWeakObjectPtr<ThisClass>(this), Item, InventorySlot](const int32 Quantity)
		{
			if (ThisClass* Screen = WeakThis.Get())
			{
				FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Split, Item, InventorySlot);
				Command.Quantity = Quantity;
				Screen->Submit(Command);
			}
		});
}

void UPDInventoryScreenWidget::RequestStashSplit(const FPDItemInstance& Item, const int32 StashSlot)
{
	if (Item.Quantity < 2)
	{
		return;
	}

	AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.SplitTitle")), Item, 1, Item.Quantity - 1, Item.Quantity / 2,
		[WeakThis = TWeakObjectPtr<ThisClass>(this), Item, StashSlot](const int32 Quantity)
		{
			if (ThisClass* Screen = WeakThis.Get())
			{
				FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::SplitInStash, Item, StashSlot);
				Command.Quantity = Quantity;
				Screen->Submit(Command);
			}
		});
}

void UPDInventoryScreenWidget::RequestDrop(const FPDItemInstance& Item, const int32 SlotIndex, const bool bEquipment)
{
	if (bEquipment || Item.Quantity < 2)
	{
		SubmitDrop(Item, SlotIndex, bEquipment, Item.Quantity);
		return;
	}

	AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.DropTitle")), Item, 1, Item.Quantity, Item.Quantity,
		[WeakThis = TWeakObjectPtr<ThisClass>(this), Item, SlotIndex](const int32 Quantity)
		{
			if (ThisClass* Screen = WeakThis.Get())
			{
				Screen->SubmitDrop(Item, SlotIndex, false, Quantity);
			}
		});
}

void UPDInventoryScreenWidget::RequestRegisterQuickslot(
	const FPDItemInstance& Item,
	const int32 InventorySlot,
	const int32 Quickslot)
{
	if (!Inventory)
	{
		return;
	}

	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);
	if (!Definition || !Definition->CanRegisterQuickslot())
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.QuickslotNotUsable")));
		return;
	}

	// 같은 번호면 그대로 둔다. 다른 번호의 기존 등록은 서버가 한 요청 안에서 옮긴다.
	const int32 Registered = Inventory->FindQuickslotFor(Item.ItemId);
	if (Registered == Quickslot)
	{
		ShowStatus(FText::Format(PDInventoryUI::GetText(TEXT("Status.QuickslotAlreadyHere")), PDInventoryUI::GetQuickslotKeyText(Quickslot, this)));
		return;
	}
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::RegisterQuickslot, Item, InventorySlot);
	Command.TargetSlot = Quickslot;
	Submit(Command);
}

void UPDInventoryScreenWidget::RequestUnregisterQuickslot(const int32 Quickslot)
{
	if (Quickslot == INDEX_NONE)
	{
		return;
	}

	FPDInventoryCommand Command;
	Command.Type = EPDInventoryCommandType::UnregisterQuickslot;
	Command.TargetSlot = Quickslot;
	Submit(Command);
}

void UPDInventoryScreenWidget::SelectItem(const FPDItemInstance& Item, const int32 SlotIndex)
{
	SelectedSlotIndex = SlotIndex;
	SelectedItemId = Item.InstanceId;
	if (BagGrid)
	{
		BagGrid->RefreshSelection();
	}
	if (BodyArmorGrid) BodyArmorGrid->RefreshSelection();
	if (BackpackGrid) BackpackGrid->RefreshSelection();
}

void UPDInventoryScreenWidget::ClearItemSelection()
{
	SelectedSlotIndex = INDEX_NONE;
	SelectedItemId.Invalidate();
	if (BagGrid)
	{
		BagGrid->RefreshSelection();
	}
	if (BodyArmorGrid) BodyArmorGrid->RefreshSelection();
	if (BackpackGrid) BackpackGrid->RefreshSelection();
}

bool UPDInventoryScreenWidget::IsItemSelected(const FPDItemInstance& Item, const int32 SlotIndex) const
{
	return SelectedSlotIndex != INDEX_NONE && SlotIndex == SelectedSlotIndex && Item.InstanceId == SelectedItemId;
}

void UPDInventoryScreenWidget::RequestUse(const FPDItemInstance& Item, const int32 InventorySlot)
{
	if (!Inventory)
	{
		return;
	}

	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);
	if (!Definition || !Definition->CanRegisterQuickslot() || !Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()))
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.UseNotUsable")));
		return;
	}

	if (Submit(MakeCommand(EPDInventoryCommandType::UseItem, Item, InventorySlot)))
	{
		UsingItemName = Definition->DisplayName;
	}
}

void UPDInventoryScreenWidget::RefreshUseProgress()
{
	if (!Text_Status)
	{
		return;
	}

	const UPDAbilitySystemComponent* AbilitySystem = Cast<UPDAbilitySystemComponent>(
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwningPlayerPawn()));
	float Remaining = 0.0f;
	float Duration = 0.0f;
	const bool bActive = AbilitySystem && AbilitySystem->GetTimedActionProgress(Remaining, Duration) && Duration > 0.0f;
	if (bActive && StatusRemaining <= 0.0f)
	{
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 1;
		Format.MaximumFractionalDigits = 1;
		const FText Action = UsingItemName.IsEmpty()
			? PDInventoryUI::GetText(TEXT("TimedAction.Using"))
			: FText::Format(PDInventoryUI::GetText(TEXT("TimedAction.UsingItem")), UsingItemName);
		Text_Status->SetText(FText::Format(PDInventoryUI::GetText(TEXT("TimedAction.Progress")), Action, FText::AsNumber(Remaining, &Format)));
		Text_Status->SetVisibility(ESlateVisibility::HitTestInvisible);
		bShowingUseProgress = true;
	}
	else if (!bActive && bShowingUseProgress)
	{
		bShowingUseProgress = false;
		UsingItemName = FText::GetEmpty();
		if (StatusRemaining <= 0.0f)
		{
			Text_Status->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

const FPDItemInstance* UPDInventoryScreenWidget::FindHoveredBagItem(int32& OutSlot) const
{
	OutSlot = BagGrid && Inventory ? BagGrid->GetSlotUnderCursor() : INDEX_NONE;
	if (OutSlot == INDEX_NONE && Inventory && BackpackGrid && BackpackSection && BackpackSection->IsVisible())
	{
		OutSlot = BackpackGrid->GetSlotUnderCursor();
	}
	if (OutSlot == INDEX_NONE && Inventory && BodyArmorGrid && BodyArmorSection && BodyArmorSection->IsVisible())
	{
		OutSlot = BodyArmorGrid->GetSlotUnderCursor();
	}
	return OutSlot != INDEX_NONE ? Inventory->GetContainer().FindBySlot(OutSlot) : nullptr;
}

const FPDItemInstance* UPDInventoryScreenWidget::FindSelectedItem() const
{
	const FPDItemInstance* Item = Inventory && SelectedSlotIndex != INDEX_NONE
		? Inventory->GetContainer().FindBySlot(SelectedSlotIndex)
		: nullptr;
	return Item && Item->InstanceId == SelectedItemId ? Item : nullptr;
}

void UPDInventoryScreenWidget::SubmitDrop(const FPDItemInstance& Item, const int32 SlotIndex, const bool bEquipment, const int32 Quantity)
{
	FPDInventoryCommand Command = MakeCommand(bEquipment ? EPDInventoryCommandType::DropEquipment : EPDInventoryCommandType::Drop, Item, SlotIndex);
	Command.Quantity = bEquipment ? 0 : Quantity;
	Submit(Command);
}

void UPDInventoryScreenWidget::AskQuantity(
	const FText& Title,
	const FPDItemInstance& Item,
	const int32 MinQuantity,
	const int32 MaxQuantity,
	const int32 DefaultQuantity,
	TFunction<void(int32)> OnConfirmed)
{
	if (IsRequestPending())
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.Pending")));
		return;
	}

	CloseQuantityDialog();
	HideItemMenu();
	HideTooltip();

	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	UPDUISubsystem* UISubsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	TSubclassOf<UPDQuantityDialogWidget> DialogClass = GetDefault<UPDInventoryUISettings>()->QuantityDialogClass.LoadSynchronous();
	if (!DialogClass)
	{
		DialogClass = UPDQuantityDialogWidget::StaticClass();
	}

	UPDQuantityDialogWidget* Dialog = UISubsystem
		? Cast<UPDQuantityDialogWidget>(UISubsystem->PushWidgetToLayer(EPDUILayer::Modal, DialogClass))
		: nullptr;
	if (!Dialog)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Cannot open the quantity dialog."));
		return;
	}

	const FText ItemName = PDInventoryUI::GetDisplayName(PDInventoryUI::FindDefinition(this, Item), Item);
	Dialog->Setup(Title, ItemName, MinQuantity, MaxQuantity, DefaultQuantity, MoveTemp(OnConfirmed));
	QuantityDialog = Dialog;
}

void UPDInventoryScreenWidget::CloseQuantityDialog()
{
	if (UPDQuantityDialogWidget* Dialog = QuantityDialog.Get(); Dialog && Dialog->IsActivated())
	{
		Dialog->Cancel();
	}
	QuantityDialog.Reset();
}

