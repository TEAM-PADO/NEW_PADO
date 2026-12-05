// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/ViewModel/PDInventoryViewModel.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/PDUISettings.h"
#include "UI/Common/PDUIAudio.h"
#include "UI/Common/PDQuantityRules.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "Character/PDPlayerState.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Loot/PDStartingSupplyBoxActor.h"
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
			ShowStatus(NSLOCTEXT("PADO.Inventory", "RequestTimeout", "응답이 늦어지고 있습니다. 아이템 상태를 확인한 뒤 다시 시도하세요."));
			return; // Preserve the notice for its full duration, even after a long frame.
		}
	}
	if (StatusRemaining > 0.0f && !IsRequestPending())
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

void UPDInventoryViewModel::ShowServiceStatus(const FText& Message)
{
	if (!ActiveSession) return;
	if (!Message.IsEmpty()) ShowStatus(Message);
}

void UPDInventoryViewModel::Refresh(const bool bExternalOnly)
{
	if (SelectedSlotIndex != INDEX_NONE && !FindSelectedItem()) ClearItemSelection();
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
	ViewData.SearchCount = FText::GetEmpty();
	if (ViewData.bStashOpen && Inventory)
	{
		const UPDStashAccessComponent* Access = Commands->GetOpenedStashAccess();
		ViewData.ExternalTitle = Access && !Access->GetDisplayName().IsEmpty() ? Access->GetDisplayName() : PDInventoryUI::GetText(TEXT("Stash.Title"));
		const auto& Stash = Inventory->GetStash();
		ViewData.ExternalSectionTitle = FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")),
			FText::AsNumber(Stash.GetUsedSlotCount()), FText::AsNumber(Stash.GetSlotCapacity()));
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
			// 상자 종류 이름(탄약 상자 등)이 내용물을 오해하게 하므로 파밍 상자는 "상자", 시체는 "시체"로 통일한다.
			// 출격 보급 상자처럼 따로 이름을 정한 상자만 자기 이름을 쓴다.
			const AActor* ContainerOwner = BoundContainer->GetOwner();
			if (BoundContainer->IsA<UPDCorpseLootComponent>()) ViewData.ExternalTitle = PDInventoryUI::GetText(TEXT("Container.CorpseTitle"));
			else if (ContainerOwner && ContainerOwner->GetClass()->IsChildOf(APDLootBoxActor::StaticClass()) && !ContainerOwner->IsA<APDStartingSupplyBoxActor>()) ViewData.ExternalTitle = PDInventoryUI::GetText(TEXT("Container.LootBoxTitle"));
			else ViewData.ExternalTitle = BoundContainer->GetDisplayName().IsEmpty() ? PDInventoryUI::GetText(TEXT("Container.Title")) : BoundContainer->GetDisplayName();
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
	ViewData.SearchText = FText::FromString(StashFilter);
}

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

void UPDInventoryViewModel::StoreAllInStash()
{
	if (!Inventory || !IsStashOpen() || Inventory->GetContainer().IsEmpty()) return;
	auto Command = MakeCommand(EPDInventoryCommandType::StoreAllInStash, FPDItemInstance(), INDEX_NONE);
	Command.ExpectedRevision = Inventory->GetRevision();
	Submit(Command);
}

void UPDInventoryViewModel::HandleInventoryChanged()
{
	if (PendingRevision != INDEX_NONE && Inventory && Inventory->GetRevision() >= PendingRevision) ClearPending();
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
	const FText Message = PendingCommandType == EPDInventoryCommandType::StoreAllInStash && Result.Status == EPDInventoryCommandStatus::Applied
		? FText::Format(NSLOCTEXT("PADO.Inventory", "BulkStoreResult", "창고에 {0}묶음 보관 · 가방에 {1}묶음 남음"), Result.AffectedStacks, Result.RemainingStacks)
		: PDInventoryUI::DescribeResult(Result);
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
	if (RequestId <= 0)
	{
		SynchronousResults.Reset();
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.NotReady")));
		return false;
	}
	PendingRequestId = RequestId;
	PendingCommandType = Command.Type;
	PendingRevision = INDEX_NONE;
	PendingElapsed = 0.0f;
	ShowStatus(PDInventoryUI::GetText(TEXT("Status.Pending")));
	// A listen host can answer during SubmitCommand. Match the returned ID before handling any queued result.
	const auto Completed = MoveTemp(SynchronousResults);
	SynchronousResults.Reset();
	for (const auto& Result : Completed) HandleCommandCompleted(Result);
	PublishPending();
	return true;
}

void UPDInventoryViewModel::ClearPending()
{
	if (StatusText.EqualTo(PDInventoryUI::GetText(TEXT("Status.Pending"))))
	{
		StatusRemaining = 0.f;
		SetStatusText(FText::GetEmpty());
	}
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
	if (bActive && StatusRemaining <= 0.0f && !IsRequestPending())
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

void UPDInventoryViewModel::SelectItem(const FPDItemInstance& Item, const int32 SlotIndex, EPDInventoryLocation Location)
{
	SelectedItemId = Item.InstanceId;
	SelectedLocation = Location;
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
	const FPDQuantityRange Range(QuantityRequest.MaxQuantity, QuantityRequest.MinQuantity);
	if (!Range.IsAvailable()) return false;
	Command.Quantity = Range.Clamp(Quantity);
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
	RequestItemAction(EPDItemAction::UnloadAmmo, Item, Slot, bStash ? EPDInventoryLocation::Stash : EPDInventoryLocation::Inventory);
}

void UPDInventoryViewModel::RequestItemAction(const EPDItemAction Action, const FPDItemInstance& Item,
	const int32 Slot, const EPDInventoryLocation Location, const int32 Quickslot)
{
	if (!ActiveSession || !Inventory) return;
	if (IsRequestPending()) { ShowStatus(PDInventoryUI::GetText(TEXT("Status.Pending"))); return; }
	const bool bStash = Location == EPDInventoryLocation::Stash;
	const bool bLoot = Location == EPDInventoryLocation::LootContainer;
	const bool bEquipment = Location == EPDInventoryLocation::Equipment;
	if ((bStash && !IsStashOpen()) || (bLoot && !BoundContainer)) return;
	if (bLoot)
	{
		const auto* Controller = GetOwningPlayerController();
		if (!BoundContainer->IsRevealedFor(Controller ? Controller->PlayerState.Get() : nullptr, Item.InstanceId)) return;
	}
	const auto Actions = PDItemPresentation::MakeActions(this, Item, Location,
		bEquipment && IsHeldEquipment(Slot), Location == EPDInventoryLocation::Inventory ? FindQuickslot(Item) : INDEX_NONE,
		GetOwningLocalPlayer());
	if (!PDItemPresentation::CanPerformAction(Actions, Action)) return;
	const auto CommandFor = [&](const EPDInventoryCommandType Type)
	{
		auto Command = MakeCommand(Type, Item, Slot);
		if (bLoot) Command.ExpectedContainer = BoundContainer;
		return Command;
	};
	switch (Action)
	{
	case EPDItemAction::Hold: RequestHold(Slot); break;
	case EPDItemAction::Use: RequestUse(Item, Slot); break;
	case EPDItemAction::Take:
		TransferFromLocation(Item, Slot, Location, EPDInventoryLocation::Inventory);
		break;
	case EPDItemAction::Equip:
		if (bEquipment) RequestUnequip(Item, Slot);
		else EquipFromLocation(Item, Slot, Location);
		break;
	case EPDItemAction::Split:
		if (bStash) RequestStashSplit(Item, Slot);
		else if (bLoot) AskQuantity(PDInventoryUI::GetText(TEXT("Dialog.SplitTitle")), Item, 1, Item.Quantity - 1, Item.Quantity / 2,
			CommandFor(EPDInventoryCommandType::SplitInContainer));
		else RequestSplit(Item, Slot);
		break;
	case EPDItemAction::Drop:
		if (bStash) RequestStashDrop(Item, Slot);
		else RequestDrop(Item, Slot, bEquipment);
		break;
	case EPDItemAction::UnloadAmmo:
		Submit(CommandFor(bEquipment ? EPDInventoryCommandType::UnloadAmmoFromEquipment
			: bStash ? EPDInventoryCommandType::UnloadAmmoInStash
			: bLoot ? EPDInventoryCommandType::UnloadAmmoInContainer : EPDInventoryCommandType::UnloadAmmo));
		break;
	case EPDItemAction::RegisterQuickslot: RequestRegisterQuickslot(Item, Slot, Quickslot); break;
	case EPDItemAction::UnregisterQuickslot: RequestUnregisterQuickslot(FindQuickslot(Item)); break;
	}
}

EPDInventoryLocation UPDInventoryViewModel::GetDragSourceLocation(const FPDInventoryDragData& Operation) const
{
	return Operation.bFromSafePocket ? EPDInventoryLocation::SafePocket : Operation.SourceLocation.Get(
		Operation.bFromEquipment ? EPDInventoryLocation::Equipment : Operation.bFromContainer
			? (IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer) : EPDInventoryLocation::Inventory);
}

bool UPDInventoryViewModel::IsDragSourceCurrent(const FPDInventoryDragData& Operation) const
{
	if (!Inventory || IsRequestPending()) return false;
	const auto Source = GetDragSourceLocation(Operation);
	if (Source == EPDInventoryLocation::Stash) return IsStashOpen();
	if (Source == EPDInventoryLocation::LootContainer)
		return BoundContainer && (!Operation.SourceLocation.IsSet() || Operation.SourceContainer.Get() == BoundContainer);
	return true;
}

bool UPDInventoryViewModel::BuildEquipmentCommand(const FPDItemInstance& Item, const int32 SourceSlot,
	const EPDInventoryLocation Source, const int32 EquipmentSlot, FPDInventoryCommand& OutCommand) const
{
	if (!Inventory || IsRequestPending() || !Inventory->CanEquipToSlot(Item, EquipmentSlot)) return false;
	FPDItemInstance Current;
	const bool bOccupied = Inventory->GetEquippedItem(EquipmentSlot, Current);
	EPDInventoryCommandType Type;
	switch (Source)
	{
	case EPDInventoryLocation::Inventory: Type = EPDInventoryCommandType::Equip; break;
	case EPDInventoryLocation::Equipment:
		if (bOccupied && SourceSlot != EquipmentSlot && !Inventory->CanEquipToSlot(Current, SourceSlot)) return false;
		Type = EPDInventoryCommandType::MoveEquipment;
		break;
	case EPDInventoryLocation::Stash:
		if (!IsStashOpen()) return false;
		Type = EPDInventoryCommandType::TakeFromStashToEquipment;
		break;
	case EPDInventoryLocation::LootContainer:
	{
		const auto* Controller = GetOwningPlayerController();
		if (!BoundContainer || !BoundContainer->IsRevealedFor(Controller ? Controller->PlayerState.Get() : nullptr, Item.InstanceId)) return false;
		Type = EPDInventoryCommandType::TakeFromContainerToEquipment;
		break;
	}
	default: return false;
	}
	OutCommand = MakeCommand(Type, Item, SourceSlot);
	OutCommand.TargetSlot = EquipmentSlot;
	OutCommand.ExpectedTargetId = bOccupied ? Current.InstanceId : FGuid();
	OutCommand.bAllowEquipmentSwap = Source != EPDInventoryLocation::Equipment;
	if (Source == EPDInventoryLocation::LootContainer) OutCommand.ExpectedContainer = BoundContainer;
	return true;
}

bool UPDInventoryViewModel::EquipFromLocation(const FPDItemInstance& Item, const int32 SourceSlot,
	const EPDInventoryLocation Source, const int32 EquipmentSlot)
{
	const int32 Target = EquipmentSlot == INDEX_NONE ? FindEquipmentSlotForAction(Item) : EquipmentSlot;
	FPDInventoryCommand Command;
	return BuildEquipmentCommand(Item, SourceSlot, Source, Target, Command) && Submit(Command);
}

bool UPDInventoryViewModel::BuildTransferCommand(const FPDItemInstance& Item, const int32 SourceSlot,
	const EPDInventoryLocation Source, const EPDInventoryLocation Target, const int32 TargetSlot, FPDInventoryCommand& OutCommand) const
{
	if (!Inventory || IsRequestPending()) return false;
	const bool bStash = Source == EPDInventoryLocation::Stash || Target == EPDInventoryLocation::Stash;
	const bool bLoot = Source == EPDInventoryLocation::LootContainer || Target == EPDInventoryLocation::LootContainer;
	if ((bStash && !IsStashOpen()) || (bLoot && !BoundContainer)) return false;
	EPDInventoryCommandType Type;
	if (Target == EPDInventoryLocation::Inventory && (Source == EPDInventoryLocation::Stash || Source == EPDInventoryLocation::LootContainer))
		Type = bStash ? EPDInventoryCommandType::TakeFromStash : EPDInventoryCommandType::TakeFromContainer;
	else if ((Source == EPDInventoryLocation::Inventory || Source == EPDInventoryLocation::Equipment) &&
		(Target == EPDInventoryLocation::Stash || Target == EPDInventoryLocation::LootContainer))
		Type = Source == EPDInventoryLocation::Equipment
			? (bStash ? EPDInventoryCommandType::PutEquipmentIntoStash : EPDInventoryCommandType::PutEquipmentIntoContainer)
			: (bStash ? EPDInventoryCommandType::PutIntoStash : EPDInventoryCommandType::PutIntoContainer);
	else return false;
	OutCommand = MakeCommand(Type, Item, SourceSlot);
	OutCommand.TargetSlot = TargetSlot;
	if (bLoot) OutCommand.ExpectedContainer = BoundContainer;
	return true;
}

bool UPDInventoryViewModel::TransferFromLocation(const FPDItemInstance& Item, const int32 SourceSlot,
	const EPDInventoryLocation Source, const EPDInventoryLocation Target, const int32 TargetSlot)
{
	FPDInventoryCommand Command;
	return BuildTransferCommand(Item, SourceSlot, Source, Target, TargetSlot, Command) && Submit(Command);
}

bool UPDInventoryViewModel::CanDropOnInventorySlot(
	const FPDInventoryDragData& Operation,
	const int32 TargetSlot,
	const bool bForceSwap) const
{
	if (!IsDragSourceCurrent(Operation))
	{
		return false;
	}

	// 상자·창고의 아이템은 빈 칸이면 그 자리, 아니면 같은 종류부터 채워 가져온다.
	if (Operation.bFromContainer)
	{
		FPDInventoryCommand Command;
		return BuildTransferCommand(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation), EPDInventoryLocation::Inventory, TargetSlot, Command);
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
	if (!IsDragSourceCurrent(Operation))
	{
		return false;
	}
	if (Operation.bFromSafePocket) return TransferSafePocket(Operation, EPDInventoryLocation::Inventory, TargetSlot, bForceSwap);

	if (Operation.bFromContainer)
	{
		return TransferFromLocation(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation), EPDInventoryLocation::Inventory, TargetSlot);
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
		return UnequipToInventory(Operation.Item, Operation.SourceSlot, TargetSlot);
	}

	if (!Inventory->CanEquipToSlot(*Target, Operation.SourceSlot))
	{
		ShowStatus(PDInventoryUI::GetText(TEXT("Status.SwapNeedsWeapon")));
		return false;
	}

	// 그 슬롯의 무기를 장착하고, 끌어 온 장착 무기는 그 슬롯으로 간다.
	FPDInventoryCommand Command;
	if (!BuildEquipmentCommand(*Target, TargetSlot, EPDInventoryLocation::Inventory, Operation.SourceSlot, Command)) return false;
	Command.ExpectedTargetId = Operation.Item.InstanceId;
	return Submit(Command);
}

bool UPDInventoryViewModel::CanDropOnSafePocket(const FPDInventoryDragData& Operation) const
{
	if (!IsDragSourceCurrent(Operation) || Operation.bFromSafePocket) return false;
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
	if (!IsDragSourceCurrent(Operation)) return false;
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::TransferSafePocket, Operation.Item, Operation.SourceSlot);
	Command.SourceLocation = GetDragSourceLocation(Operation);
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
	if (!IsDragSourceCurrent(Operation)) return false;
	if (Operation.bFromSafePocket) return Inventory->CanEquipToSlot(Operation.Item, EquipmentSlot);
	FPDInventoryCommand Command;
	return BuildEquipmentCommand(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation), EquipmentSlot, Command);
}

bool UPDInventoryViewModel::DropOnEquipmentSlot(
	const FPDInventoryDragData& Operation,
	const int32 EquipmentSlot)
{
	if (!IsDragSourceCurrent(Operation) || EquipmentSlot == INDEX_NONE) return false;
	if (Operation.bFromSafePocket) return TransferSafePocket(Operation, EPDInventoryLocation::Equipment, EquipmentSlot, false);
	if (Operation.bFromEquipment && EquipmentSlot == Operation.SourceSlot) return true;
	return EquipFromLocation(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation), EquipmentSlot);
}

bool UPDInventoryViewModel::CanDropOnContainerSlot(
	const FPDInventoryDragData& Operation,
	const int32 ContainerSlot,
	const bool bForceSwap) const
{
	if (!IsDragSourceCurrent(Operation) || !HasExternal() || ContainerSlot == INDEX_NONE) return false;
	if (Operation.bFromContainer || Operation.bFromSafePocket) return true;
	FPDInventoryCommand Command;
	return BuildTransferCommand(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation),
		IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer, ContainerSlot, Command);
}

bool UPDInventoryViewModel::DropOnContainerSlot(
	const FPDInventoryDragData& Operation,
	const int32 ContainerSlot,
	const bool bForceSwap)
{
	if (!IsDragSourceCurrent(Operation) || !HasExternal())
	{
		return false;
	}
	if (Operation.bFromSafePocket) return TransferSafePocket(Operation,
		IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer, ContainerSlot, bForceSwap);

	if (IsStashOpen())
	{
		if (!Operation.bFromContainer)
		{
			return TransferFromLocation(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation), EPDInventoryLocation::Stash, ContainerSlot);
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

	return TransferFromLocation(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation), EPDInventoryLocation::LootContainer, ContainerSlot);
}

bool UPDInventoryViewModel::DropOnFilteredStash(const FPDInventoryDragData& Operation)
{
	if (!IsDragSourceCurrent(Operation) || !IsStashOpen())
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
	return TransferFromLocation(Operation.Item, Operation.SourceSlot, GetDragSourceLocation(Operation), EPDInventoryLocation::Stash);
}

void UPDInventoryViewModel::QuickMove(const FPDItemInstance& Item, const int32 SlotIndex, const bool bFromContainer)
{
	RequestQuickTransfer(Item, SlotIndex, bFromContainer ? (IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer) : EPDInventoryLocation::Inventory);
}

void UPDInventoryViewModel::RequestQuickTransfer(const FPDItemInstance& Item, const int32 SlotIndex, const EPDInventoryLocation Source)
{
	if (!Inventory || IsRequestPending()) return;
	if (Source == EPDInventoryLocation::SafePocket) { WithdrawSafePocket(Item); return; }
	const auto EquipmentSlot = GetQuickTransferEquipmentSlot(Item, Source);
	if (EquipmentSlot && *EquipmentSlot != INDEX_NONE)
	{
		FPDInventoryCommand Command;
		if (BuildEquipmentCommand(Item, SlotIndex, Source, *EquipmentSlot, Command))
		{
			Command.ExpectedTargetId.Invalidate();
			Command.bAllowEquipmentSwap = false;
			Submit(Command);
		}
		return;
	}

	if (const auto Target = GetQuickTransferStorageTarget(Source))
		TransferFromLocation(Item, SlotIndex, Source, *Target);
	else if (Source == EPDInventoryLocation::Inventory || Source == EPDInventoryLocation::Equipment)
	{
		ShowStatus(EquipmentSlot ? NSLOCTEXT("PADO.Inventory", "QuickTransferEquipmentFull", "착용할 빈 장착칸이 없습니다.")
			: PDInventoryUI::GetText(TEXT("Status.QuickTransferNeedsStorage")));
	}
}

TOptional<int32> UPDInventoryViewModel::GetQuickTransferEquipmentSlot(const FPDItemInstance& Item, const EPDInventoryLocation Source) const
{
	if (!Inventory || (Source != EPDInventoryLocation::Inventory
		&& GetQuickTransferStorageTarget(Source) != EPDInventoryLocation::Inventory)) return {};
	const int32 Slot = Inventory->FindEquipmentSlotFor(Item);
	if (Slot == INDEX_NONE && Inventory->FindEquipmentSlotFor(Item, false) == INDEX_NONE) return {};
	return Slot;
}

TOptional<EPDInventoryLocation> UPDInventoryViewModel::GetQuickTransferStorageTarget(const EPDInventoryLocation Source) const
{
	if (!HasExternal()) return {};
	const auto External = IsStashOpen() ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer;
	if (Source == External) return EPDInventoryLocation::Inventory;
	if (Source == EPDInventoryLocation::Inventory || Source == EPDInventoryLocation::Equipment) return External;
	return {};
}

FText UPDInventoryViewModel::GetQuickTransferHint(const FPDItemInstance& Item, const EPDInventoryLocation Source) const
{
	if (const auto Slot = GetQuickTransferEquipmentSlot(Item, Source); Slot && *Slot != INDEX_NONE)
		return FText::Format(NSLOCTEXT("PADO.Inventory", "QuickTransferEquipHint", "빠른 이동 · {0} 장착"),
			PDInventoryUI::GetEquipmentSlotLabel(*Slot));
	const auto Target = GetQuickTransferStorageTarget(Source);
	if (!Target) return FText::GetEmpty();
	if (*Target == EPDInventoryLocation::Inventory)
		return NSLOCTEXT("PADO.Inventory", "QuickTransferToBagHint", "빠른 이동 · 가방");
	return FText::Format(NSLOCTEXT("PADO.Inventory", "QuickTransferToStorageHint", "빠른 이동 · {0}"), ViewData.ExternalTitle);
}

void UPDInventoryViewModel::RequestHold(const int32 EquipmentSlot)
{
	if (IsRequestPending()) { ShowStatus(PDInventoryUI::GetText(TEXT("Status.Pending"))); return; }
	if (Commands)
	{
		OnInteractionInvalidated.Broadcast();
		Commands->SelectEquipmentSlot(EquipmentSlot);
	}
}

int32 UPDInventoryViewModel::FindEquipmentSlotForAction(const FPDItemInstance& Item) const
{
	if (!Inventory) return INDEX_NONE;
	int32 TargetSlot = Inventory->FindEquipmentSlotFor(Item);
	if (TargetSlot == INDEX_NONE)
	{
		const int32 Selected = Inventory->GetSelectedEquipmentSlot();
		TargetSlot = Inventory->CanEquipToSlot(Item, Selected) ? Selected : Inventory->FindEquipmentSlotFor(Item, false);
	}
	return TargetSlot;
}

void UPDInventoryViewModel::RequestEquip(const FPDItemInstance& Item, const int32 InventorySlot)
{
	EquipFromLocation(Item, InventorySlot, EPDInventoryLocation::Inventory);
}

void UPDInventoryViewModel::RequestUnequip(const FPDItemInstance& Item, const int32 EquipmentSlot)
{
	UnequipToInventory(Item, EquipmentSlot);
}

bool UPDInventoryViewModel::UnequipToInventory(const FPDItemInstance& Item, const int32 EquipmentSlot, const int32 TargetSlot)
{
	FPDInventoryCommand Command = MakeCommand(EPDInventoryCommandType::Unequip, Item, EquipmentSlot);
	Command.TargetSlot = TargetSlot;
	return Submit(Command);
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
	if (!Inventory || SelectedSlotIndex == INDEX_NONE) return nullptr;
	const FPDItemContainer* Store = nullptr;
	switch (SelectedLocation)
	{
	case EPDInventoryLocation::Inventory: Store = &Inventory->GetContainer(); break;
	case EPDInventoryLocation::Equipment: Store = &Inventory->GetEquipment(); break;
	case EPDInventoryLocation::SafePocket: Store = &Inventory->GetSafePocket(); break;
	case EPDInventoryLocation::Stash: if (IsStashOpen()) Store = &Inventory->GetStash(); break;
	case EPDInventoryLocation::LootContainer: if (BoundContainer) Store = &BoundContainer->GetContainer(); break;
	}
	const FPDItemInstance* Item = Store ? Store->FindBySlot(SelectedSlotIndex) : nullptr;
	return Item && Item->InstanceId == SelectedItemId ? Item : nullptr;
}

void UPDInventoryViewModel::SubmitDrop(const FPDItemInstance& Item, const int32 SlotIndex, const bool bEquipment, const int32 Quantity)
{
	FPDInventoryCommand Command = MakeCommand(bEquipment ? EPDInventoryCommandType::DropEquipment : EPDInventoryCommandType::Drop, Item, SlotIndex);
	Command.Quantity = bEquipment ? 0 : Quantity;
	Submit(Command);
}
