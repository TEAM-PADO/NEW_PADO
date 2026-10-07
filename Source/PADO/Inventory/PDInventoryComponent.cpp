#include "PADO/Inventory/PDInventoryComponent.h"

#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"

namespace PDInventory
{
	bool IsEquipmentCommand(EPDInventoryCommandType Type)
	{
		return Type == EPDInventoryCommandType::Equip ||
			Type == EPDInventoryCommandType::Unequip ||
			Type == EPDInventoryCommandType::MoveEquipment ||
			Type == EPDInventoryCommandType::DropEquipment;
	}

	/** 장착칸에는 무기만 들어간다. */
	bool IsWeapon(const FPDItemInstance& Item, const UPDItemCatalog& Catalog)
	{
		const UPDItemDefinition* Definition = Catalog.FindDefinition(Item.ItemId);
		return Definition && Definition->IsWeapon();
	}
}

UPDInventoryComponent::UPDInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = true;
	SetIsReplicatedByDefault(true);
	WorldItemClass = APDWorldItemActor::StaticClass();
}

void UPDInventoryComponent::InitializeComponent()
{
	Super::InitializeComponent();

	// 한도는 서버가 정하고 컨테이너와 함께 복제한다. 클라이언트는 받은 값을 쓴다.
	if (HasServerAuthority())
	{
		State.Container = FPDItemContainer(SlotCapacity, MaxWeight);
		State.Equipment = FPDItemContainer(EquipmentSlotCount, FPDItemContainer::UnlimitedWeight);
	}
}

void UPDInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 개인 물품은 본인만 본다. 동료의 가방 내용은 보내지 않는다. 손에 든 무기는 액터로 보인다.
	DOREPLIFETIME_CONDITION(UPDInventoryComponent, State, COND_OwnerOnly);
}

UPDInventoryComponent* UPDInventoryComponent::FindForPawn(const APawn* Pawn)
{
	const APDPlayerState* PlayerState = Pawn ? Pawn->GetPlayerState<APDPlayerState>() : nullptr;
	return PlayerState ? PlayerState->GetInventoryComponent() : nullptr;
}

bool UPDInventoryComponent::GetItemAtSlot(int32 SlotIndex, FPDItemInstance& OutItem) const
{
	const FPDItemInstance* Item = State.Container.FindBySlot(SlotIndex);
	if (!Item)
	{
		OutItem = FPDItemInstance();
		return false;
	}
	OutItem = *Item;
	return true;
}

float UPDInventoryComponent::GetTotalWeight() const
{
	const UPDItemCatalog* Catalog = GetCatalog();
	return Catalog ? State.Container.GetTotalWeight(*Catalog) : 0.0f;
}

bool UPDInventoryComponent::GetEquippedItem(int32 EquipmentSlot, FPDItemInstance& OutItem) const
{
	const FPDItemInstance* Item = State.Equipment.FindBySlot(EquipmentSlot);
	if (!Item)
	{
		OutItem = FPDItemInstance();
		return false;
	}
	OutItem = *Item;
	return true;
}

EPDItemContainerResult UPDInventoryComponent::ServerAddItem(const FPDItemInstance& Item)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDItemContainer Plan = State.Container;
	const EPDItemContainerResult Result = Plan.TryAddAll(Item, *Catalog);
	if (Result == EPDItemContainerResult::Success)
	{
		CommitContainer(MoveTemp(Plan));
	}
	return Result;
}

EPDItemContainerResult UPDInventoryComponent::ServerCreateItem(FGameplayTag ItemId, int32 Quantity)
{
	return ServerAddItem(FPDItemInstance::MakeNew(ItemId, Quantity));
}

EPDItemContainerResult UPDInventoryComponent::ServerConsumeByItemId(FGameplayTag ItemId, int32 Quantity)
{
	if (!HasServerAuthority())
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDItemContainer Plan = State.Container;
	const EPDItemContainerResult Result = Plan.TryConsumeByItemId(ItemId, Quantity);
	if (Result == EPDItemContainerResult::Success)
	{
		CommitContainer(MoveTemp(Plan));
	}
	return Result;
}

EPDItemContainerResult UPDInventoryComponent::ServerRemoveFromSlot(
	int32 SlotIndex,
	int32 Quantity,
	FPDItemInstance& OutRemoved)
{
	OutRemoved = FPDItemInstance();
	if (!HasServerAuthority())
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDItemContainer Plan = State.Container;
	const EPDItemContainerResult Result = Plan.TryRemove(SlotIndex, Quantity, OutRemoved);
	if (Result == EPDItemContainerResult::Success)
	{
		CommitContainer(MoveTemp(Plan));
	}
	return Result;
}

bool UPDInventoryComponent::ServerRestore(const TArray<FPDItemContainerEntry>& Entries, FString& OutError)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog)
	{
		OutError = TEXT("서버 권한이나 아이템 카탈로그가 없습니다.");
		return false;
	}

	FPDItemContainer Plan = State.Container;
	if (!Plan.TryRestore(Entries, *Catalog, OutError))
	{
		return false;
	}
	CommitContainer(MoveTemp(Plan));
	return true;
}

FPDInventoryCommandResult UPDInventoryComponent::ServerExecuteCommand(
	const FPDInventoryCommand& Command,
	const FPDInventoryDropHandler& DropHandler)
{
	FPDInventoryCommandResult Result;
	Result.Revision = State.Revision;
	if (!HasServerAuthority())
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}

	const UPDItemCatalog* Catalog = GetCatalog();
	if (!Catalog)
	{
		Result.Status = EPDInventoryCommandStatus::NotReady;
		return Result;
	}

	const EPDInventoryCommandType Type = Command.Type;
	const bool bSourceIsEquipment = Type == EPDInventoryCommandType::Unequip ||
		Type == EPDInventoryCommandType::MoveEquipment ||
		Type == EPDInventoryCommandType::DropEquipment;
	const bool bTargetIsEquipment = Type == EPDInventoryCommandType::Equip ||
		Type == EPDInventoryCommandType::MoveEquipment;
	const FPDItemContainer& SourceContainer = bSourceIsEquipment ? State.Equipment : State.Container;
	const FPDItemContainer& TargetContainer = bTargetIsEquipment ? State.Equipment : State.Container;

	// 요청을 만들 때 본 원본이 그대로일 때만 처리한다. 그사이 내용이 바뀌었으면 다른 아이템을
	// 옮기지 않도록 거부하고, 클라이언트가 최신 상태로 다시 요청하게 한다.
	const FPDItemInstance* Source = SourceContainer.FindBySlot(Command.SourceSlot);
	const bool bSourceMatches = Source &&
		Source->InstanceId == Command.ExpectedSourceId &&
		Source->Quantity == Command.ExpectedSourceQuantity;

	const FPDItemInstance* Target = TargetContainer.FindBySlot(Command.TargetSlot);
	const bool bTargetMatches = Command.ExpectedTargetId.IsValid()
		? Target && Target->InstanceId == Command.ExpectedTargetId
		: Target == nullptr;

	const bool bUsesTarget = Type == EPDInventoryCommandType::Move ||
		Type == EPDInventoryCommandType::Swap ||
		Type == EPDInventoryCommandType::Merge ||
		Type == EPDInventoryCommandType::Equip ||
		Type == EPDInventoryCommandType::MoveEquipment ||
		(Type == EPDInventoryCommandType::Unequip && Command.TargetSlot != INDEX_NONE);
	if (!bSourceMatches || (bUsesTarget && !bTargetMatches))
	{
		Result.Status = EPDInventoryCommandStatus::Stale;
		return Result;
	}

	const bool bDrops = Type == EPDInventoryCommandType::Drop || Type == EPDInventoryCommandType::DropEquipment;
	if (bDrops && !DropHandler.IsBound())
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}

	// 손에 든 장착 무기를 내려놓는 것은 손 드롭과 같다. 무기 액터가 바닥에 놓이면서 장착칸에서 빠진다.
	if (Type == EPDInventoryCommandType::DropEquipment && Command.SourceSlot == State.SelectedEquipmentSlot)
	{
		UPDHeldItemComponent* Hand = FindBodyHand();
		const APDWorldItemActor* Held = Hand ? Hand->GetHeldItem() : nullptr;
		if (!Held || !Held->IsEquippedBy(this) ||
			Held->GetItemInstance().InstanceId != Source->InstanceId ||
			!Hand->DropHeldItemUsingSettings(FVector::ZeroVector))
		{
			Result.Status = EPDInventoryCommandStatus::DropFailed;
			return Result;
		}

		Result.Status = EPDInventoryCommandStatus::Applied;
		Result.Revision = State.Revision;
		return Result;
	}

	FPDInventoryReplicatedState Plan = State;
	EPDItemContainerResult ContainerResult = EPDItemContainerResult::InvalidRequest;
	bool bDropFailed = false;
	switch (Type)
	{
	case EPDInventoryCommandType::Move:
		ContainerResult = Plan.Container.TryMove(Command.SourceSlot, Command.TargetSlot);
		break;

	case EPDInventoryCommandType::Swap:
		ContainerResult = Plan.Container.TrySwap(Command.SourceSlot, Command.TargetSlot);
		break;

	case EPDInventoryCommandType::Merge:
		{
			int32 MovedQuantity = 0;
			ContainerResult = Plan.Container.TryMerge(Command.SourceSlot, Command.TargetSlot, *Catalog, MovedQuantity);
			break;
		}

	case EPDInventoryCommandType::Split:
		{
			int32 NewSlot = INDEX_NONE;
			ContainerResult = Plan.Container.TrySplit(Command.SourceSlot, Command.Quantity, *Catalog, NewSlot);
			break;
		}

	case EPDInventoryCommandType::Drop:
		{
			// 꺼내기를 사본에서 먼저 확인하고, 바닥 아이템이 생긴 뒤에만 반영한다.
			// 생성에 실패하면 꺼낸 아이템이 사라지지 않도록 인벤토리를 그대로 둔다.
			FPDItemInstance Removed;
			ContainerResult = Plan.Container.TryRemove(Command.SourceSlot, Command.Quantity, Removed);
			bDropFailed = ContainerResult == EPDItemContainerResult::Success && !DropHandler.Execute(Removed);
			break;
		}

	case EPDInventoryCommandType::Equip:
	case EPDInventoryCommandType::Unequip:
	case EPDInventoryCommandType::MoveEquipment:
	case EPDInventoryCommandType::DropEquipment:
		ContainerResult = PlanEquipmentCommand(Command, *Catalog, Plan, DropHandler, bDropFailed);
		break;
	}

	if (bDropFailed)
	{
		Result.Status = EPDInventoryCommandStatus::DropFailed;
		return Result;
	}

	Result.ContainerResult = ContainerResult;
	if (ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = EPDInventoryCommandStatus::Rejected;
		return Result;
	}

	CommitState(MoveTemp(Plan));
	if (PDInventory::IsEquipmentCommand(Type))
	{
		SyncHandWithSelection();
	}
	Result.Status = EPDInventoryCommandStatus::Applied;
	Result.Revision = State.Revision;
	return Result;
}

bool UPDInventoryComponent::ServerSelectEquipmentSlot(int32 EquipmentSlot)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	UPDHeldItemComponent* Hand = FindBodyHand();
	if (!HasServerAuthority() || !Catalog || !Hand || Hand->AreHandsBlocked() ||
		IsHandHoldingOtherItem(*Hand))
	{
		return false;
	}

	// 빈 칸과 이미 든 칸은 아무것도 바꾸지 않는다.
	if (EquipmentSlot == State.SelectedEquipmentSlot || !State.Equipment.FindBySlot(EquipmentSlot))
	{
		return false;
	}

	FPDInventoryReplicatedState Plan = State;
	RecordHeldWeaponAmmo(Plan, *Catalog);
	Plan.SelectedEquipmentSlot = EquipmentSlot;
	CommitState(MoveTemp(Plan));
	SyncHandWithSelection();
	return State.SelectedEquipmentSlot == EquipmentSlot;
}

EPDItemContainerResult UPDInventoryComponent::ServerPickUpWeapon(
	APDWorldItemActor& Weapon,
	UPDHeldItemComponent& Hand,
	bool& bOutHeld)
{
	bOutHeld = false;
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const FPDItemInstance Instance = Weapon.GetItemInstance();
	if (!PDInventory::IsWeapon(Instance, *Catalog) || State.Equipment.FindFirstEmptySlot() == INDEX_NONE)
	{
		// 빈 장착칸이 없으면 인벤토리에 담는다.
		return ServerAddItem(Instance);
	}

	FPDInventoryReplicatedState Plan = State;
	const EPDItemContainerResult Result = Plan.Equipment.TryAddAll(Instance, *Catalog);
	if (Result != EPDItemContainerResult::Success)
	{
		return Result;
	}

	// 손이 비어 있으면 그 칸을 골라 바닥의 액터를 그대로 든다. 손의 물건은 줍기로 바뀌지 않는다.
	if (Hand.CanPickUpItem(&Weapon) && Hand.TryPickUp(&Weapon))
	{
		Plan.Equipment.FindByInstanceId(Instance.InstanceId, &Plan.SelectedEquipmentSlot);
		Weapon.SetEquippedInventory(this);
		bOutHeld = true;
	}
	CommitState(MoveTemp(Plan));
	return EPDItemContainerResult::Success;
}

void UPDInventoryComponent::HandleEquippedWeaponLeftHand(const FPDItemInstance& Weapon, bool bLeftOnGround)
{
	int32 EquipmentSlot = INDEX_NONE;
	const FPDItemInstance* Stored = State.Equipment.FindByInstanceId(Weapon.InstanceId, &EquipmentSlot);
	if (!HasServerAuthority() || !Stored)
	{
		// 이미 장착칸을 떠났다(해제, 교체 장착).
		return;
	}

	FPDInventoryReplicatedState Plan = State;
	if (bLeftOnGround)
	{
		// 무기는 이제 바닥 액터가 갖는다. 장착칸에 남기면 같은 무기가 두 곳에 있게 된다.
		FPDItemInstance Removed;
		Plan.Equipment.TryRemove(EquipmentSlot, Stored->Quantity, Removed);
	}
	else if (const UPDItemCatalog* Catalog = GetCatalog())
	{
		Plan.Equipment.TrySetLoadedAmmo(Weapon.InstanceId, Weapon.LoadedAmmo, *Catalog);
	}

	if (Plan.SelectedEquipmentSlot == EquipmentSlot)
	{
		Plan.SelectedEquipmentSlot = INDEX_NONE;
	}
	CommitState(MoveTemp(Plan));
}

void UPDInventoryComponent::RecordEquippedAmmo(const FGuid& InstanceId, int32 LoadedAmmo)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	const FPDItemInstance* Stored = State.Equipment.FindByInstanceId(InstanceId);
	if (!HasServerAuthority() || !Catalog || !Stored || Stored->LoadedAmmo == LoadedAmmo)
	{
		return;
	}

	FPDInventoryReplicatedState Plan = State;
	if (Plan.Equipment.TrySetLoadedAmmo(InstanceId, LoadedAmmo, *Catalog) == EPDItemContainerResult::Success)
	{
		CommitState(MoveTemp(Plan));
	}
}

TSubclassOf<APDWorldItemActor> UPDInventoryComponent::GetWorldItemClass() const
{
	return WorldItemClass ? WorldItemClass : TSubclassOf<APDWorldItemActor>(APDWorldItemActor::StaticClass());
}

const UPDItemCatalog* UPDInventoryComponent::GetCatalog() const
{
	return CatalogOverride ? CatalogOverride.Get() : UPDItemCatalogSubsystem::GetCatalog(this);
}

void UPDInventoryComponent::OnRep_State()
{
	OnInventoryChanged.Broadcast();
}

bool UPDInventoryComponent::HasServerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority() && GetNetMode() != NM_Client;
}

void UPDInventoryComponent::CommitState(FPDInventoryReplicatedState&& NewState)
{
	NewState.Revision = State.Revision + 1;
	State = MoveTemp(NewState);
	OnInventoryChanged.Broadcast();
}

void UPDInventoryComponent::CommitContainer(FPDItemContainer&& NewContainer)
{
	FPDInventoryReplicatedState Plan = State;
	Plan.Container = MoveTemp(NewContainer);
	CommitState(MoveTemp(Plan));
}

EPDItemContainerResult UPDInventoryComponent::PlanEquipmentCommand(
	const FPDInventoryCommand& Command,
	const UPDItemCatalog& Catalog,
	FPDInventoryReplicatedState& Plan,
	const FPDInventoryDropHandler& DropHandler,
	bool& bOutDropFailed) const
{
	bOutDropFailed = false;

	// 손에 든 무기가 옮겨질 수 있으므로 지금 장전 탄부터 적어 둔다.
	RecordHeldWeaponAmmo(Plan, Catalog);

	const int32 SourceSlot = Command.SourceSlot;
	const int32 TargetSlot = Command.TargetSlot;
	switch (Command.Type)
	{
	case EPDInventoryCommandType::Equip:
		{
			const FPDItemInstance* Incoming = Plan.Container.FindBySlot(SourceSlot);
			if (!Incoming || !PDInventory::IsWeapon(*Incoming, Catalog) ||
				!Plan.Equipment.IsValidSlotIndex(TargetSlot))
			{
				return EPDItemContainerResult::InvalidRequest;
			}

			// 넣을 무기를 잠시 빼 두고, 장착칸에 있던 무기를 비게 된 인벤토리 슬롯으로 보낸 뒤 넣는다.
			FPDItemContainer Carried(1, FPDItemContainer::UnlimitedWeight);
			EPDItemContainerResult Result =
				FPDItemContainer::TryTransferToSlot(Plan.Container, SourceSlot, Carried, 0, Catalog);
			if (Result == EPDItemContainerResult::Success && Plan.Equipment.FindBySlot(TargetSlot))
			{
				Result = FPDItemContainer::TryTransferToSlot(Plan.Equipment, TargetSlot, Plan.Container, SourceSlot, Catalog);
			}
			if (Result == EPDItemContainerResult::Success)
			{
				Result = FPDItemContainer::TryTransferToSlot(Carried, 0, Plan.Equipment, TargetSlot, Catalog);
			}

			// 손이 비어 있으면 넣은 무기를 바로 든다. 줍기와 같은 규칙이다.
			const UPDHeldItemComponent* Hand = FindBodyHand();
			if (Result == EPDItemContainerResult::Success && Plan.SelectedEquipmentSlot == INDEX_NONE &&
				Hand && !Hand->HasHeldItem() && !Hand->AreHandsBlocked())
			{
				Plan.SelectedEquipmentSlot = TargetSlot;
			}
			return Result;
		}

	case EPDInventoryCommandType::Unequip:
		{
			const EPDItemContainerResult Result = TargetSlot == INDEX_NONE
				? FPDItemContainer::TryTransferAll(Plan.Equipment, SourceSlot, Plan.Container, Catalog)
				: FPDItemContainer::TryTransferToSlot(Plan.Equipment, SourceSlot, Plan.Container, TargetSlot, Catalog);
			if (Result == EPDItemContainerResult::Success && Plan.SelectedEquipmentSlot == SourceSlot)
			{
				Plan.SelectedEquipmentSlot = INDEX_NONE;
			}
			return Result;
		}

	case EPDInventoryCommandType::MoveEquipment:
		{
			if (SourceSlot == TargetSlot || !Plan.Equipment.IsValidSlotIndex(TargetSlot))
			{
				return EPDItemContainerResult::InvalidRequest;
			}

			const bool bTargetOccupied = Plan.Equipment.FindBySlot(TargetSlot) != nullptr;
			const EPDItemContainerResult Result = bTargetOccupied
				? Plan.Equipment.TrySwap(SourceSlot, TargetSlot)
				: Plan.Equipment.TryMove(SourceSlot, TargetSlot);
			if (Result == EPDItemContainerResult::Success)
			{
				// 손에 든 무기를 따라 선택도 옮긴다. 손의 무기는 그대로다.
				if (Plan.SelectedEquipmentSlot == SourceSlot)
				{
					Plan.SelectedEquipmentSlot = TargetSlot;
				}
				else if (bTargetOccupied && Plan.SelectedEquipmentSlot == TargetSlot)
				{
					Plan.SelectedEquipmentSlot = SourceSlot;
				}
			}
			return Result;
		}

	case EPDInventoryCommandType::DropEquipment:
		{
			// 손에 든 칸은 호출자가 손 드롭으로 처리한다. 여기는 보이지 않는 칸이다.
			const FPDItemInstance* Stored = Plan.Equipment.FindBySlot(SourceSlot);
			FPDItemInstance Removed;
			const EPDItemContainerResult Result = Stored
				? Plan.Equipment.TryRemove(SourceSlot, Stored->Quantity, Removed)
				: EPDItemContainerResult::InvalidRequest;
			bOutDropFailed = Result == EPDItemContainerResult::Success && !DropHandler.Execute(Removed);
			return Result;
		}

	default:
		return EPDItemContainerResult::InvalidRequest;
	}
}

UPDHeldItemComponent* UPDInventoryComponent::FindBodyHand() const
{
	const APlayerState* PlayerState = Cast<APlayerState>(GetOwner());
	const APDCharacterBase* Body = PlayerState ? Cast<APDCharacterBase>(PlayerState->GetPawn()) : nullptr;
	return Body ? Body->GetHeldItemComponent() : nullptr;
}

bool UPDInventoryComponent::IsHandHoldingOtherItem(const UPDHeldItemComponent& Hand) const
{
	const APDWorldItemActor* Held = Hand.GetHeldItem();
	return Held && !Held->IsEquippedBy(this);
}

void UPDInventoryComponent::RecordHeldWeaponAmmo(
	FPDInventoryReplicatedState& Plan,
	const UPDItemCatalog& Catalog) const
{
	const UPDHeldItemComponent* Hand = FindBodyHand();
	const APDWorldItemActor* Held = Hand ? Hand->GetHeldItem() : nullptr;
	if (!Held || !Held->IsEquippedBy(this))
	{
		return;
	}

	const FPDItemInstance HeldInstance = Held->GetItemInstance();
	if (Plan.Equipment.FindByInstanceId(HeldInstance.InstanceId))
	{
		Plan.Equipment.TrySetLoadedAmmo(HeldInstance.InstanceId, HeldInstance.LoadedAmmo, Catalog);
	}
}

void UPDInventoryComponent::SyncHandWithSelection()
{
	UPDHeldItemComponent* Hand = FindBodyHand();
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Hand || !Catalog || IsHandHoldingOtherItem(*Hand))
	{
		return;
	}

	FPDItemInstance Selected;
	const bool bHasSelection = GetEquippedItem(State.SelectedEquipmentSlot, Selected);
	if (APDWorldItemActor* Held = Hand->GetHeldItem())
	{
		if (bHasSelection && Held->GetItemInstance().InstanceId == Selected.InstanceId)
		{
			return;
		}

		// 선택에서 벗어난 장착 무기를 넣는다. 액터가 없어지면서 장전 탄을 장착칸에 적는다.
		Held->Destroy();
	}

	// 넣는 동안 상태가 다시 반영됐을 수 있으므로 선택을 다시 읽는다.
	if (!GetEquippedItem(State.SelectedEquipmentSlot, Selected))
	{
		return;
	}

	const AActor* Body = Hand->GetOwner();
	APDWorldItemActor* Spawned = APDWorldItemActor::SpawnFromInstance(
		GetWorld(),
		GetWorldItemClass(),
		Catalog->FindDefinition(Selected.ItemId),
		Selected,
		Body ? Body->GetActorTransform() : FTransform::Identity);
	if (Spawned && Hand->TryPickUp(Spawned))
	{
		Spawned->SetEquippedInventory(this);
		return;
	}

	if (Spawned)
	{
		Spawned->Destroy();
	}

	// 손에 들지 못했다. 무기는 장착칸에 그대로 두고 선택만 푼다.
	FPDInventoryReplicatedState Plan = State;
	Plan.SelectedEquipmentSlot = INDEX_NONE;
	CommitState(MoveTemp(Plan));
}
