// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/ViewModel/PDInventoryViewModel.h"
#include "UI/PDUISettings.h"
#include "UI/Common/PDUIAudio.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "Character/PDPlayerState.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryUICommands.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/PDUILog.h"

using PDInventoryUICommands::MakeCommand;

UWorld* UPDInventoryViewModel::GetWorld() const
{
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
		if (UWorld* World = Player->GetWorld()) return World;
	return Inventory ? Inventory->GetWorld() : nullptr;
}

ESlateVisibility UPDInventoryViewModel::GetStatusVisibility() const
{
	return StatusText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
}

int32 UPDInventoryViewModel::BeginView(const float InStatusDuration, const float InPendingTimeout)
{
	if (ActiveSession) EndView(ActiveSession);
	ActiveSession = ++SessionSerial;
	StatusDuration = FMath::Max(InStatusDuration, 0.5f);
	PendingTimeout = FMath::Max(InPendingTimeout, 0.5f);
	TryBindInventory();
	Refresh();
	// Defer opening until the screen's first tick, after the controller remembers its active screen.
	bInventoryStashPending = true;
	return ActiveSession;
}

void UPDInventoryViewModel::EndView(const int32 Session)
{
	if (!IsCurrentSession(Session)) return;
	ActiveSession = 0;
	UPDInventoryCommandComponent* PreviousCommands = Commands;
	UnbindInventory();
	if (PreviousCommands) PreviousCommands->CloseInventoryStorage();
	ResetContext();
	Refresh();
}

void UPDInventoryViewModel::OnViewModelDeinitialized()
{
	EndView(ActiveSession);
	UnbindInventory();
}

void UPDInventoryViewModel::OnPlayerControllerChanged(APlayerController*)
{
	OnWorldChanged();
}

void UPDInventoryViewModel::OnWorldChanged()
{
	UnbindInventory();
	ResetContext();
	StashPage = 0;
	if (ActiveSession)
	{
		TryBindInventory();
		bInventoryStashPending = true;
	}
	Refresh();
}

void UPDInventoryViewModel::ResetContext()
{
	CancelQuantity(0);
	ClearPending();
	SynchronousResults.Reset();
	ClearItemSelection();
	StashFilter.Reset();
	StatusRemaining = 0.0f;
	UsingItemName = FText::GetEmpty();
	bShowingUseProgress = false;
	bInventoryStashPending = false;
	SetStatusText(FText::GetEmpty());
	OnInteractionInvalidated.Broadcast();
}

bool UPDInventoryViewModel::TryBindInventory()
{
	APlayerController* Controller = GetOwningPlayerController();
	const APDPlayerState* State = Controller ? Controller->GetPlayerState<APDPlayerState>() : nullptr;
	UPDInventoryComponent* FoundInventory = State ? State->GetInventoryComponent() : nullptr;
	UPDInventoryCommandComponent* FoundCommands = Controller ? Controller->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	if (!FoundInventory || !FoundCommands)
	{
		FoundInventory = nullptr;
		FoundCommands = nullptr;
	}
	if (Inventory == FoundInventory && Commands == FoundCommands) return Inventory && Commands;
	BindSources(FoundInventory, FoundCommands);
	return Inventory && Commands;
}

void UPDInventoryViewModel::BindSources(UPDInventoryComponent* InInventory, UPDInventoryCommandComponent* InCommands)
{
	UnbindInventory();
	CancelQuantity(0);
	ClearPending();
	SynchronousResults.Reset();
	Inventory = InInventory;
	Commands = InCommands;
	if (Inventory) Inventory->OnInventoryChanged.AddUniqueDynamic(this, &ThisClass::HandleInventoryChanged);
	if (Commands)
	{
		Commands->OnCommandCompleted.AddUniqueDynamic(this, &ThisClass::HandleCommandCompleted);
		Commands->OnOpenedContainerChanged.AddUniqueDynamic(this, &ThisClass::HandleOpenedContainerChanged);
		BindContainer(Commands->GetOpenedContainer());
	}
	Refresh();
}

void UPDInventoryViewModel::UnbindInventory()
{
	if (Inventory) Inventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleInventoryChanged);
	if (Commands)
	{
		Commands->OnCommandCompleted.RemoveDynamic(this, &ThisClass::HandleCommandCompleted);
		Commands->OnOpenedContainerChanged.RemoveDynamic(this, &ThisClass::HandleOpenedContainerChanged);
	}
	if (BoundContainer) BoundContainer->OnContainerChanged.RemoveDynamic(this, &ThisClass::HandleContainerChanged);
	BoundContainer = nullptr;
	KnownRevealedIds.Reset();
	Inventory = nullptr;
	Commands = nullptr;
}

void UPDInventoryViewModel::BindContainer(UPDLootContainerComponent* Container)
{
	if (BoundContainer != Container)
	{
		if (BoundContainer) BoundContainer->OnContainerChanged.RemoveDynamic(this, &ThisClass::HandleContainerChanged);
		BoundContainer = Container;
		KnownRevealedIds.Reset();
		if (BoundContainer)
		{
			BoundContainer->OnContainerChanged.AddUniqueDynamic(this, &ThisClass::HandleContainerChanged);
			const auto* Controller = GetOwningPlayerController();
			const APlayerState* Viewer = Controller ? Controller->PlayerState.Get() : nullptr;
			for (const auto& Entry : BoundContainer->GetContainer().GetEntries())
				if (BoundContainer->IsRevealedFor(Viewer, Entry.Item.InstanceId)) KnownRevealedIds.Add(Entry.Item.InstanceId);
		}
		CancelQuantity(0);
		OnInteractionInvalidated.Broadcast();
	}
	Refresh(true);
}

void UPDInventoryViewModel::HandleOpenedContainerChanged()
{
	if (ViewData.bStashOpen != IsStashOpen())
	{
		CancelQuantity(0);
		OnInteractionInvalidated.Broadcast();
	}
	BindContainer(Commands ? Commands->GetOpenedContainer() : nullptr);
}

void UPDInventoryViewModel::HandleContainerChanged()
{
	Refresh(true);
}

bool UPDInventoryViewModel::IsStashOpen() const
{
	return Commands && Commands->IsStashOpen();
}

void UPDInventoryViewModel::Advance(const float DeltaTime)
{
	if (!ActiveSession) return;
	TryBindInventory();
	if (bInventoryStashPending && Commands)
	{
		bInventoryStashPending = false;
		TryOpenInventoryStash();
	}
	if (IsRequestPending())
	{
		PendingElapsed += DeltaTime;
		if (PendingElapsed >= PendingTimeout)
		{
			UE_LOG(LogPDUI, Warning, TEXT("Inventory request %d got no result in %.1fs. Accepting input again."), PendingRequestId, PendingTimeout);
			ClearPending();
		}
	}
	if (StatusRemaining > 0.0f)
	{
		StatusRemaining -= DeltaTime;
		if (StatusRemaining <= 0.0f) SetStatusText(FText::GetEmpty());
	}
	RefreshUseProgress();
}

void UPDInventoryViewModel::TryOpenInventoryStash()
{
	if (Commands && !HasExternal() && UPDStashAccessComponent::FindInventoryStash(GetWorld()))
	{
		if (Commands->IsStationServiceLocked())
		{
			ShowStatus(PDInventoryUI::GetText(TEXT("Stash.ReadyLocked")));
			return;
		}
		Commands->RequestOpenInventoryStash();
	}
}

void UPDInventoryViewModel::ShowServiceStatus(const FText& Message, const bool bReopenStash)
{
	if (!ActiveSession) return;
	if (!Message.IsEmpty()) ShowStatus(Message);
	if (bReopenStash) TryOpenInventoryStash();
}

void UPDInventoryViewModel::Refresh(const bool bExternalOnly)
{
	if (!bExternalOnly)
	{
		ViewData = FPDInventoryScreenViewData();
		ViewData.BagTitle = PDInventoryUI::GetText(TEXT("Bag.Loading"));
		ViewData.SafePocket.Location = EPDInventoryLocation::SafePocket;
		ViewData.SafePocket.SlotCount = 1;
		if (Inventory)
		{
			ViewData.bReady = true;
			if (SelectedSlotIndex != INDEX_NONE && !FindSelectedItem()) ClearItemSelection();
			const int32 BaseCount = Inventory->GetBaseSlotCapacity();
			ViewData.Bag = PDInventoryViewData::MakeCarriedRange(*Inventory, 0, BaseCount);
			ViewData.BagTitle = FText::Format(PDInventoryUI::GetText(TEXT("Inventory.BaseTitle")), FText::AsNumber(BaseCount), PDInventoryUI::MakeWeightText(*Inventory));
			const int32 BackpackCount = Inventory->GetBackpackSlotCapacity();
			ViewData.bShowBackpack = BackpackCount > 0;
			if (BackpackCount > 0)
				ViewData.Backpack = PDInventoryViewData::MakeCarriedRange(*Inventory, BaseCount, BackpackCount);
			ViewData.BackpackTitle = FText::Format(PDInventoryUI::GetText(TEXT("Inventory.BackpackTitle")), FText::AsNumber(BackpackCount));
			ViewData.SafePocket = PDInventoryViewData::MakeRange(Inventory->GetSafePocket(), EPDInventoryLocation::SafePocket, 0, 1);
			ViewData.SafePocketTitle = FText::Format(PDInventoryUI::GetText(TEXT("SafePocket.Title")), FText::AsNumber(Inventory->GetSafePocket().GetUsedSlotCount()));
			const int32 ArmorSlot = UPDInventoryComponent::BodyArmorSlot;
			const int32 Capacity = Inventory->GetStorageSlotCapacity(ArmorSlot);
			ViewData.bShowBodyArmor = Capacity > 0;
			if (Capacity > 0)
			{
				ViewData.BodyArmor = PDInventoryViewData::MakeCarriedRange(*Inventory, Inventory->GetStorageFirstSlot(ArmorSlot), Capacity);
				ViewData.BodyArmorTitle = FText::Format(PDInventoryUI::GetText(TEXT("BodyArmor.Title")),
					FText::AsNumber(ViewData.BodyArmor.Items.Num()), FText::AsNumber(Capacity));
			}
			for (int32 Slot = 0; Slot < UPDInventoryComponent::EquipmentSlotCount; ++Slot)
			{
				FPDItemInstance Item;
				if (!Inventory->GetEquippedItem(Slot, Item)) continue;
				auto& Row = ViewData.Equipment.AddDefaulted_GetRef();
				Row.SourceItem = Item;
				Row.Location = EPDInventoryLocation::Equipment;
				Row.SlotIndex = Slot;
				Row.VisibleQuantity = Item.Quantity;
				Row.bHeld = Inventory->GetSelectedEquipmentSlot() == Slot;
			}
		}
	}
	RefreshExternalData();
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ViewData);
	OnDataChanged.Broadcast(bExternalOnly);
}

void UPDInventoryViewModel::RefreshExternalData()
{
	ViewData.External = FPDInventoryGridViewData();
	ViewData.ExternalTitle = FText::GetEmpty();
	ViewData.ExternalSectionTitle = FText::GetEmpty();
	ViewData.bStashOpen = IsStashOpen();
	ViewData.bShowExternal = Inventory && HasExternal();
	ViewData.bSearching = false;
	ViewData.StashPageCount = 1;
	ViewData.SearchCount = FText::GetEmpty();
	if (ViewData.bStashOpen && Inventory)
	{
		const UPDStashAccessComponent* Access = Commands->GetOpenedStashAccess();
		ViewData.ExternalTitle = Access && !Access->GetDisplayName().IsEmpty() ? Access->GetDisplayName() : PDInventoryUI::GetText(TEXT("Stash.Title"));
		const auto& Stash = Inventory->GetStash();
		ViewData.ExternalSectionTitle = FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")),
			FText::AsNumber(Stash.GetUsedSlotCount()), FText::AsNumber(Stash.GetSlotCapacity()));
		StashPage = 0;
		ViewData.bSearching = !StashFilter.TrimStartAndEnd().IsEmpty();
		if (ViewData.bSearching)
		{
			ViewData.External = PDInventoryViewData::MakeStash(Stash, this, StashFilter);
			ViewData.SearchCount = FText::Format(PDInventoryUI::GetText(TEXT("Stash.SearchCount")), FText::AsNumber(ViewData.External.Items.Num()));
		}
		else
		{
			ViewData.External = PDInventoryViewData::MakeRange(Stash, EPDInventoryLocation::Stash);
		}
	}
	else
	{
		StashFilter.Reset();
		if (BoundContainer)
		{
			const auto* Controller = GetOwningPlayerController();
			const APlayerState* Viewer = Controller ? Controller->PlayerState.Get() : nullptr;
			ViewData.ExternalTitle = BoundContainer->GetDisplayName().IsEmpty() ? PDInventoryUI::GetText(TEXT("Container.Title")) : BoundContainer->GetDisplayName();
			const auto& Container = BoundContainer->GetContainer();
			ViewData.ExternalSectionTitle = Container.GetSlotCapacity() > 0
				? FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")), FText::AsNumber(Container.GetUsedSlotCount()), FText::AsNumber(Container.GetSlotCapacity()))
				: FText::Format(PDInventoryUI::GetText(TEXT("Format.SlotsUnlimited")), FText::AsNumber(Container.GetUsedSlotCount()));
			ViewData.External = PDInventoryViewData::MakeLoot(*BoundContainer, Viewer, this);
			for (const auto& Row : ViewData.External.Items)
			{
				if (!Row.bUnrevealed && !KnownRevealedIds.Contains(Row.SourceItem.InstanceId))
				{
					KnownRevealedIds.Add(Row.SourceItem.InstanceId);
					OnContainerItemRevealed.Broadcast(Row.SourceItem, Row.bHighlight);
				}
			}
		}
	}
	ViewData.StashPage = StashPage;
	ViewData.SearchText = FText::FromString(StashFilter);
}

// Compatibility for older Blueprint callers: the stash is one continuous scroll surface.
void UPDInventoryViewModel::SetStashPage(const int32 Page) { StashPage = 0; }
bool UPDInventoryViewModel::MoveStashPage(const int32 Step) { return false; }

void UPDInventoryViewModel::SetStashSearch(const FText& Text)
{
	const FString Next = Text.ToString();
	if (StashFilter == Next) return;
	StashFilter = Next;
	if (IsStashOpen()) Refresh(true);
}

void UPDInventoryViewModel::SortStash()
{
	if (Inventory && IsStashOpen() && !Inventory->GetStash().IsEmpty())
		Submit(MakeCommand(EPDInventoryCommandType::SortStash, FPDItemInstance(), INDEX_NONE));
}

void UPDInventoryViewModel::HandleInventoryChanged()
{
	if (PendingRevision != INDEX_NONE && Inventory && Inventory->GetRevision() >= PendingRevision) ClearPending();
	OnInteractionInvalidated.Broadcast();
	Refresh();
}

void UPDInventoryViewModel::HandleCommandCompleted(const FPDInventoryCommandResult& Result)
{
	if (!ActiveSession) return;
	if (bSubmitting)
	{
		SynchronousResults.Add(Result);
		return;
	}
	if (Result.RequestId != PendingRequestId) return;
	if (Result.Status != EPDInventoryCommandStatus::Applied)
	{
		PDUIAudio::Play(GetOwningPlayerController(), EPDUIFeedbackSound::ActionFailure);
	}
	else if (PendingCommandType != EPDInventoryCommandType::UseItem)
	{
		PDUIAudio::Play(GetOwningPlayerController(), EPDUIFeedbackSound::ItemAction);
	}
	if (Inventory && Inventory->GetRevision() < Result.Revision) PendingRevision = Result.Revision;
	else ClearPending();
	const FText Message = PDInventoryUI::DescribeResult(Result);
	if (!Message.IsEmpty()) ShowStatus(Message);
}

bool UPDInventoryViewModel::Submit(const FPDInventoryCommand& Command)
{
	if (!ActiveSession || !Inventory || !Commands)
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.NotReady")));
		return false;
	}
	if (IsRequestPending())
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.Pending")));
		return false;
	}
	OnInteractionInvalidated.Broadcast();
	SynchronousResults.Reset();
	const int32 Session = ActiveSession;
	UPDInventoryCommandComponent* Sender = Commands;
	int32 RequestId;
	{
		TGuardValue<bool> Submitting(bSubmitting, true);
#if WITH_DEV_AUTOMATION_TESTS
		RequestId = CommandSenderOverride ? CommandSenderOverride(Command) : Sender->SubmitCommand(Command);
#else
		RequestId = Sender->SubmitCommand(Command);
#endif
	}
	if (!IsCurrentSession(Session) || Sender != Commands)
	{
		SynchronousResults.Reset();
		return false;
	}
	PendingRequestId = RequestId;
	PendingCommandType = Command.Type;
	PendingRevision = INDEX_NONE;
	PendingElapsed = 0.0f;
	// A listen host can answer during SubmitCommand. Match the returned ID before handling any queued result.
	const auto Completed = MoveTemp(SynchronousResults);
	SynchronousResults.Reset();
	for (const auto& Result : Completed) HandleCommandCompleted(Result);
	PublishPending();
	return true;
}

void UPDInventoryViewModel::ClearPending()
{
	PendingRequestId = INDEX_NONE;
	PendingRevision = INDEX_NONE;
	PendingElapsed = 0.0f;
	PublishPending();
}

void UPDInventoryViewModel::PublishPending()
{
	UE_MVVM_SET_PROPERTY_VALUE(bRequestPending, PendingRequestId != INDEX_NONE);
}

void UPDInventoryViewModel::SetStatusText(const FText& Message)
{
	if (StatusText.EqualTo(Message)) return;
	StatusText = Message;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(StatusText);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetStatusVisibility);
}

void UPDInventoryViewModel::ShowStatus(const FText& Message)
{
	UE_LOG(LogPDUI, Log, TEXT("Inventory status: %s"), *Message.ToString());
	SetStatusText(Message);
	StatusRemaining = StatusDuration;
}

void UPDInventoryViewModel::RefreshUseProgress()
{
	const auto* Controller = GetOwningPlayerController();
	const auto* AbilitySystem = Cast<UPDAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Controller ? Controller->GetPawn() : nullptr));
	float Remaining = 0.0f, Duration = 0.0f;
	const bool bActive = AbilitySystem && AbilitySystem->GetTimedActionProgress(Remaining, Duration) && Duration > 0.0f;
	if (bActive && StatusRemaining <= 0.0f)
	{
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 1;
		Format.MaximumFractionalDigits = 1;
		const FText Action = UsingItemName.IsEmpty() ? PDInventoryUI::GetText(TEXT("TimedAction.Using"))
			: FText::Format(PDInventoryUI::GetText(TEXT("TimedAction.UsingItem")), UsingItemName);
		SetStatusText(FText::Format(PDInventoryUI::GetText(TEXT("TimedAction.Progress")), Action, FText::AsNumber(Remaining, &Format)));
		bShowingUseProgress = true;
	}
	else if (!bActive && bShowingUseProgress)
	{
		bShowingUseProgress = false;
		UsingItemName = FText::GetEmpty();
		if (StatusRemaining <= 0.0f) SetStatusText(FText::GetEmpty());
	}
}

void UPDInventoryViewModel::SelectItem(const FPDItemInstance& Item, const int32 SlotIndex)
{
	SelectedItemId = Item.InstanceId;
	UE_MVVM_SET_PROPERTY_VALUE(SelectedSlotIndex, SlotIndex);
	OnSelectionChanged.Broadcast();
}

void UPDInventoryViewModel::ClearItemSelection()
{
	SelectedItemId.Invalidate();
	UE_MVVM_SET_PROPERTY_VALUE(SelectedSlotIndex, INDEX_NONE);
	OnSelectionChanged.Broadcast();
}

const FPDItemInstance* UPDInventoryViewModel::FindBagItem(const int32 SlotIndex) const
{
	return Inventory ? Inventory->GetContainer().FindBySlot(SlotIndex) : nullptr;
}

int32 UPDInventoryViewModel::FindQuickslot(const FPDItemInstance& Item) const
{
	return Inventory ? Inventory->FindQuickslotFor(Item.ItemId) : INDEX_NONE;
}

bool UPDInventoryViewModel::IsHeldEquipment(const int32 SlotIndex) const
{
	return Inventory && Inventory->GetSelectedEquipmentSlot() == SlotIndex;
}

void UPDInventoryViewModel::AskQuantity(const FText& Title, const FPDItemInstance& Item, const int32 Min,
	const int32 Max, const int32 Default, const FPDInventoryCommand& Command)
{
	if (!ActiveSession || IsRequestPending())
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.Pending")));
		return;
	}
	CancelQuantity(0);
	QuantityCommand = Command;
	QuantityRequest.Id = ++QuantitySerial;
	QuantityRequest.Title = Title;
	QuantityRequest.ItemName = PDInventoryUI::GetDisplayName(PDInventoryUI::FindDefinition(this, Item), Item);
	QuantityRequest.MinQuantity = Min;
	QuantityRequest.MaxQuantity = Max;
	QuantityRequest.DefaultQuantity = Default;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(QuantityRequest);
	OnQuantityRequested.Broadcast(QuantityRequest);
}

bool UPDInventoryViewModel::ConfirmQuantity(const int64 RequestId, const int32 Quantity)
{
	if (!ActiveSession || RequestId == 0 || RequestId != QuantityRequest.Id) return false;
	FPDInventoryCommand Command = QuantityCommand;
	Command.Quantity = FMath::Clamp(Quantity, QuantityRequest.MinQuantity, QuantityRequest.MaxQuantity);
	CancelQuantity(RequestId);
	return Submit(Command);
}

void UPDInventoryViewModel::CancelQuantity(const int64 RequestId)
{
	if (!QuantityRequest.Id || (RequestId && RequestId != QuantityRequest.Id)) return;
	QuantityRequest = FPDInventoryQuantityRequest();
	QuantityCommand = FPDInventoryCommand();
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(QuantityRequest);
	OnQuantityDismissed.Broadcast();
}

void UPDInventoryViewModel::RequestSplit(const FPDItemInstance& Item, const int32 InventorySlot)
{
	if (Item.Quantity < 2) return;
	AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.SplitTitle")), Item, 1, Item.Quantity - 1, Item.Quantity / 2,
		MakeCommand(EPDInventoryCommandType::Split, Item, InventorySlot));
}

void UPDInventoryViewModel::RequestStashSplit(const FPDItemInstance& Item, const int32 StashSlot)
{
	if (Item.Quantity < 2) return;
	AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.SplitTitle")), Item, 1, Item.Quantity - 1, Item.Quantity / 2,
		MakeCommand(EPDInventoryCommandType::SplitInStash, Item, StashSlot));
}

void UPDInventoryViewModel::RequestDrop(const FPDItemInstance& Item, const int32 SlotIndex, const bool bEquipment)
{
	if (bEquipment || Item.Quantity < 2) SubmitDrop(Item, SlotIndex, bEquipment, Item.Quantity);
	else AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.DropTitle")), Item, 1, Item.Quantity, Item.Quantity,
		MakeCommand(EPDInventoryCommandType::Drop, Item, SlotIndex));
}

void UPDInventoryViewModel::RequestStashDrop(const FPDItemInstance& Item, const int32 StashSlot)
{
	if (!IsStashOpen()) return;
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::DropFromStash, Item, StashSlot);
	if (Item.Quantity < 2) { Command.Quantity = Item.Quantity; Submit(Command); }
	else AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.DropTitle")), Item, 1, Item.Quantity, Item.Quantity, Command);
}

void UPDInventoryViewModel::RequestUnloadAmmo(const FPDItemInstance& Item,int32 Slot,bool bStash)
{
	if(Item.LoadedAmmo>0 && (!bStash || IsStashOpen()))
		Submit(MakeCommand(bStash?EPDInventoryCommandType::UnloadAmmoInStash:EPDInventoryCommandType::UnloadAmmo,Item,Slot));
}

bool UPDInventoryViewModel::CanDropOnInventorySlot(
	const FPDInventoryDragData& Operation,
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

bool UPDInventoryViewModel::DropOnInventorySlot(
	const FPDInventoryDragData& Operation,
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
		FPDInventoryCommand Command = IsStashOpen()
			? PDInventoryUICommands::MakeStashTransferCommand(Operation.Item, Operation.SourceSlot, TargetSlot, true)
			: MakeCommand(EPDInventoryCommandType::TakeFromContainer, Operation.Item, Operation.SourceSlot);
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

		// Ctrl preserves the existing forced-swap behavior in the shared command builder.
		return Submit(PDInventoryUICommands::MakeSlotMoveCommand(Operation.Item, Operation.SourceSlot,
			Target, TargetSlot, false, Target && PDInventoryUI::CanMergeStacks(this, Operation.Item, *Target), bForceSwap));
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

bool UPDInventoryViewModel::CanDropOnSafePocket(const FPDInventoryDragData& Operation) const
{
	if (!Inventory || IsRequestPending() || Operation.bFromSafePocket) return false;
	const FPDItemInstance* Stored = Inventory->GetSafePocket().FindBySlot(0);
	return !Operation.bFromEquipment || !Stored || Inventory->CanEquipToSlot(*Stored, Operation.SourceSlot);
}

bool UPDInventoryViewModel::DropOnSafePocket(const FPDInventoryDragData& Operation, bool bForceSwap)
{
	return CanDropOnSafePocket(Operation) && TransferSafePocket(Operation, EPDInventoryLocation::SafePocket, 0, bForceSwap);
}

bool UPDInventoryViewModel::TransferSafePocket(const FPDInventoryDragData& Operation,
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
		AskQuantity(PDInventoryUI::GetText(TEXT("SafePocket.TransferTitle")), Operation.Item,
			1, Operation.Item.Quantity, Operation.Item.Quantity, Command);
		return true;
	}
	return Submit(Command);
}

void UPDInventoryViewModel::WithdrawSafePocket(const FPDItemInstance& Item, bool bChooseQuantity)
{
	FPDInventoryDragData Operation;
	Operation.Item = Item;
	Operation.SourceSlot = 0;
	Operation.bFromSafePocket = true;
	Operation.bChooseQuantity = bChooseQuantity;
	TransferSafePocket(Operation, EPDInventoryLocation::Inventory, INDEX_NONE, false);
}

bool UPDInventoryViewModel::CanDropOnEquipmentSlot(
	const FPDInventoryDragData& Operation,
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

bool UPDInventoryViewModel::DropOnEquipmentSlot(
	const FPDInventoryDragData& Operation,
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

bool UPDInventoryViewModel::CanDropOnContainerSlot(
	const FPDInventoryDragData& Operation,
	const int32 ContainerSlot,
	const bool bForceSwap) const
{
	return Inventory && HasExternal() && !IsRequestPending() && ContainerSlot != INDEX_NONE;
}

bool UPDInventoryViewModel::DropOnContainerSlot(
	const FPDInventoryDragData& Operation,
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
		return Submit(PDInventoryUICommands::MakeSlotMoveCommand(Operation.Item, Operation.SourceSlot,
			Target, ContainerSlot, true, Target && PDInventoryUI::CanMergeStacks(this, Operation.Item, *Target), bForceSwap));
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

bool UPDInventoryViewModel::DropOnFilteredStash(const FPDInventoryDragData& Operation)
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

void UPDInventoryViewModel::QuickMove(const FPDItemInstance& Item, const int32 SlotIndex, const bool bFromContainer)
{
	// 반대쪽 보관함이 열려 있지 않으면 옮기지 않는다.
	if (!Inventory || !HasExternal())
	{
		return;
	}

	OnInteractionInvalidated.Broadcast();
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

void UPDInventoryViewModel::RequestHold(const int32 EquipmentSlot)
{
	if (Commands)
	{
		OnInteractionInvalidated.Broadcast();
		Commands->SelectEquipmentSlot(EquipmentSlot);
	}
}

void UPDInventoryViewModel::RequestEquip(const FPDItemInstance& Item, const int32 InventorySlot)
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

void UPDInventoryViewModel::RequestUnequip(const FPDItemInstance& Item, const int32 EquipmentSlot)
{
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Unequip, Item, EquipmentSlot);
	Command.TargetSlot = INDEX_NONE;
	Submit(Command);
}

void UPDInventoryViewModel::RequestRegisterQuickslot(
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
		ShowStatus(FText::Format(PDInventoryUI::GetText(TEXT("Status.QuickslotAlreadyHere")), PDInventoryUI::GetQuickslotKeyTextForPlayer(Quickslot, GetOwningLocalPlayer())));
		return;
	}
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::RegisterQuickslot, Item, InventorySlot);
	Command.TargetSlot = Quickslot;
	Submit(Command);
}

void UPDInventoryViewModel::RequestUnregisterQuickslot(const int32 Quickslot)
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

void UPDInventoryViewModel::RequestUse(const FPDItemInstance& Item, const int32 InventorySlot)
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

bool UPDInventoryViewModel::IsItemSelected(const FPDItemInstance& Item, const int32 SlotIndex) const
{
	return SelectedSlotIndex != INDEX_NONE && SlotIndex == SelectedSlotIndex && Item.InstanceId == SelectedItemId;
}

const FPDItemInstance* UPDInventoryViewModel::FindSelectedItem() const
{
	const FPDItemInstance* Item = Inventory && SelectedSlotIndex != INDEX_NONE
		? Inventory->GetContainer().FindBySlot(SelectedSlotIndex)
		: nullptr;
	return Item && Item->InstanceId == SelectedItemId ? Item : nullptr;
}

void UPDInventoryViewModel::SubmitDrop(const FPDItemInstance& Item, const int32 SlotIndex, const bool bEquipment, const int32 Quantity)
{
	FPDInventoryCommand Command = MakeCommand(bEquipment ? EPDInventoryCommandType::DropEquipment : EPDInventoryCommandType::Drop, Item, SlotIndex);
	Command.Quantity = bEquipment ? 0 : Quantity;
	Submit(Command);
}
