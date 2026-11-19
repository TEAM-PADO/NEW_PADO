#include "PADO/Inventory/PDInventoryComponent.h"

#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Core/Station/PDStationGameState.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDItemExchangePolicy.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDInventory, Log, All);

namespace PDInventory
{
	/** Source and destination are disposable transaction copies and may alias. */
	EPDItemContainerResult UnloadAmmo(FPDItemContainer& Source, int32 Slot, FPDItemContainer& Destination, const UPDItemCatalog& Catalog,
		TFunction<EPDItemContainerResult(const FPDItemInstance&)> Insert = nullptr)
	{
		const auto* Stored=Source.FindBySlot(Slot);
		const auto* Definition=Stored ? Catalog.FindDefinition(Stored->ItemId) : nullptr;
		const auto* Magazine=Definition ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr;
		if(!Stored || !Magazine || Stored->LoadedAmmo<=0 || Stored->LoadedAmmo>Magazine->Capacity || !Stored->LoadedAmmoItemId.IsValid())
			return EPDItemContainerResult::InvalidRequest;
		if(!Catalog.FindAmmoFor(*Magazine).ContainsByPredicate([&](const auto* Ammo){return Ammo && Ammo->ItemId==Stored->LoadedAmmoItemId;}))
			return EPDItemContainerResult::InvalidRequest;
		const auto Weapon=*Stored;
		const auto Cleared = Source.TrySetLoadedAmmo(Weapon.InstanceId, 0, FGameplayTag(), Catalog);
		if (Cleared != EPDItemContainerResult::Success) return Cleared;
		const auto Ammo = FPDItemInstance::MakeNew(Weapon.LoadedAmmoItemId, Weapon.LoadedAmmo);
		return Insert ? Insert(Ammo) : Destination.TryAddAll(Ammo, Catalog);
	}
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

	/** 스택 전체를 옮긴다. 빈 칸을 골랐으면 그 자리, 아니면 같은 종류부터 채우고 앞쪽 빈 칸에 둔다. */
	EPDItemContainerResult TransferStack(
		FPDItemContainer& From,
		int32 FromSlot,
		FPDItemContainer& To,
		int32 ToSlot,
		const UPDItemCatalog& Catalog)
	{
		const bool bToEmptySlot = ToSlot != INDEX_NONE && To.IsValidSlotIndex(ToSlot) && !To.FindBySlot(ToSlot);
		return bToEmptySlot
			? FPDItemContainer::TryTransferToSlot(From, FromSlot, To, ToSlot, Catalog)
			: FPDItemContainer::TryTransferAll(From, FromSlot, To, Catalog);
	}

	/** 정렬할 때 앞에 둘 종류 순서다. 아이템 ID 태그의 갈래로 고르고, 목록에 없으면 맨 뒤다. */
	int32 GetSortCategory(const FGameplayTag& ItemId)
	{
		static const TCHAR* const Order[] = {
			TEXT("Item.Id.Weapon"), TEXT("Item.Id.Equipment"), TEXT("Item.Id.Ammo"), TEXT("Item.Id.Consumable"), TEXT("Item.Id.Material") };
		for (int32 Rank = 0; Rank < UE_ARRAY_COUNT(Order); ++Rank)
		{
			const FGameplayTag Category = FGameplayTag::RequestGameplayTag(FName(Order[Rank]), false);
			if (Category.IsValid() && ItemId.MatchesTag(Category))
			{
				return Rank;
			}
		}
		return UE_ARRAY_COUNT(Order);
	}

	/**
	 * 컨테이너를 정렬한다. 같은 아이템의 덜 찬 묶음을 앞 묶음에 최대 묶음 수량까지 합친 뒤, 종류 → 이름 →
	 * 수량 많은 순으로 0번 칸부터 빈틈없이 다시 채운다. 아이템 ID는 바꾸지 않는다.
	 */
	EPDItemContainerResult SortContainer(FPDItemContainer& Container, const UPDItemCatalog& Catalog)
	{
		FPDItemContainer Working = Container;
		const TArray<FPDItemContainerEntry> Snapshot = Working.GetEntries();
		for (int32 TargetIndex = 0; TargetIndex < Snapshot.Num(); ++TargetIndex)
		{
			for (int32 SourceIndex = TargetIndex + 1; SourceIndex < Snapshot.Num(); ++SourceIndex)
			{
				const FPDItemInstance* Target = Working.FindBySlot(Snapshot[TargetIndex].SlotIndex);
				const FPDItemInstance* Source = Working.FindBySlot(Snapshot[SourceIndex].SlotIndex);
				if (Target && Source && Target->ItemId == Source->ItemId)
				{
					// 합칠 수 없는 아이템(묶음 불가·가득 참·장전 상태가 다름)은 그대로 둔다.
					int32 MovedQuantity = 0;
					Working.TryMerge(Snapshot[SourceIndex].SlotIndex, Snapshot[TargetIndex].SlotIndex, Catalog, MovedQuantity);
				}
			}
		}

		TArray<FPDItemContainerEntry> Sorted = Working.GetEntries();
		Sorted.StableSort([&Catalog](const FPDItemContainerEntry& Left, const FPDItemContainerEntry& Right)
		{
			const int32 LeftCategory = GetSortCategory(Left.Item.ItemId);
			const int32 RightCategory = GetSortCategory(Right.Item.ItemId);
			if (LeftCategory != RightCategory)
			{
				return LeftCategory < RightCategory;
			}
			const UPDItemDefinition* LeftDefinition = Catalog.FindDefinition(Left.Item.ItemId);
			const UPDItemDefinition* RightDefinition = Catalog.FindDefinition(Right.Item.ItemId);
			const FString LeftName = LeftDefinition ? LeftDefinition->DisplayName.ToString() : Left.Item.ItemId.ToString();
			const FString RightName = RightDefinition ? RightDefinition->DisplayName.ToString() : Right.Item.ItemId.ToString();
			const int32 NameOrder = LeftName.Compare(RightName, ESearchCase::IgnoreCase);
			if (NameOrder != 0)
			{
				return NameOrder < 0;
			}
			if (Left.Item.ItemId != Right.Item.ItemId)
			{
				return Left.Item.ItemId.ToString() < Right.Item.ItemId.ToString();
			}
			return Left.Item.Quantity > Right.Item.Quantity;
		});
		for (int32 Index = 0; Index < Sorted.Num(); ++Index)
		{
			Sorted[Index].SlotIndex = Index;
		}

		FString Error;
		if (!Working.TryRestore(Sorted, Catalog, Error))
		{
			UE_LOG(LogPDInventory, Warning, TEXT("Stash sort rejected: %s"), *Error);
			return EPDItemContainerResult::InvalidRequest;
		}
		Container = MoveTemp(Working);
		return EPDItemContainerResult::Success;
	}

	/** 항목들의 ID를 모은다. 이미 본 ID가 나오면 false다. */
	bool CollectUniqueIds(const TArray<FPDItemContainerEntry>& Entries, TSet<FGuid>& SeenIds, FString& OutError)
	{
		for (const FPDItemContainerEntry& Entry : Entries)
		{
			bool bAlreadySeen = false;
			SeenIds.Add(Entry.Item.InstanceId, &bAlreadySeen);
			if (bAlreadySeen)
			{
				OutError = FString::Printf(TEXT("InstanceId %s가 두 곳에 있습니다."), *Entry.Item.InstanceId.ToString());
				return false;
			}
		}
		return true;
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
		State.BaseSlotCapacity = SlotCapacity;
		State.BaseMaxWeight = MaxWeight;
		State.Equipment = FPDItemContainer(EquipmentSlotCount, FPDItemContainer::UnlimitedWeight);
		State.Quickslots.Init(FGameplayTag(), QuickslotCount);
		State.Stash = FPDItemContainer(StashSlotCapacity, FPDItemContainer::UnlimitedWeight);
		State.SafePocket = FPDItemContainer(1, FPDItemContainer::UnlimitedWeight);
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
	return PlayerState ? PlayerState->GetInventoryComponent() : (Pawn ? Pawn->FindComponentByClass<UPDInventoryComponent>() : nullptr);
}

APDCharacterBase* UPDInventoryComponent::GetCharacter() const
{
	const APlayerState* Player = Cast<APlayerState>(GetOwner());
	return Cast<APDCharacterBase>(Player ? Player->GetPawn() : GetOwner());
}

UPDAbilitySystemComponent* UPDInventoryComponent::GetAbilitySystem() const
{
	const APDCharacterBase* Body = GetCharacter();
	return Body ? Body->GetPDAbilitySystemComponent() : nullptr;
}

FPDInventoryCommandResult UPDInventoryComponent::ServerRequestItemAction(
	EPDInventoryCommandType Type, int32 SourceSlot, int32 TargetSlot, int32 Quantity)
{
	FPDInventoryCommandResult Result;
	Result.Status = EPDInventoryCommandStatus::NotAllowed;
	const UPDHeldItemComponent* Hand = FindBodyHand();
	if (!HasServerAuthority() || !Hand || Hand->AreHandsBlocked() || IsContainerCommand(Type) || IsStashCommand(Type)
		|| Type == EPDInventoryCommandType::TransferSafePocket) return Result;
	FPDInventoryCommand Command;
	Command.Type = Type;
	Command.SourceSlot = SourceSlot;
	Command.TargetSlot = TargetSlot;
	Command.Quantity = Quantity;
	const bool bEquipmentSource = Type == EPDInventoryCommandType::Unequip || Type == EPDInventoryCommandType::MoveEquipment
		|| Type == EPDInventoryCommandType::DropEquipment;
	const bool bEquipmentTarget = Type == EPDInventoryCommandType::Equip || Type == EPDInventoryCommandType::MoveEquipment;
	if (Type == EPDInventoryCommandType::Equip && TargetSlot == INDEX_NONE)
	{
		const FPDItemInstance* Item = State.Container.FindBySlot(SourceSlot);
		Command.TargetSlot = Item ? FindEquipmentSlotFor(*Item) : INDEX_NONE;
	}
	if (const FPDItemInstance* Source = (bEquipmentSource ? State.Equipment : State.Container).FindBySlot(SourceSlot))
	{
		Command.ExpectedSourceId = Source->InstanceId;
		Command.ExpectedSourceQuantity = Source->Quantity;
		if (Command.Quantity == 0) Command.Quantity = Source->Quantity;
	}
	if (const FPDItemInstance* Target = (bEquipmentTarget ? State.Equipment : State.Container).FindBySlot(Command.TargetSlot))
	{
		Command.ExpectedTargetId = Target->InstanceId;
	}
	return ServerExecuteCommand(Command, FPDInventoryDropHandler::CreateWeakLambda(this, [this](const FPDItemInstance& Item)
	{
		const UPDHeldItemComponent* BodyHand = FindBodyHand();
		const UPDItemCatalog* Catalog = GetCatalog();
		return BodyHand && Catalog && APDWorldItemActor::SpawnFromInstance(GetWorld(), GetWorldItemClass(),
			Catalog->FindDefinition(Item.ItemId), Item, BodyHand->MakeDropTransform()) != nullptr;
	}));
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

TArray<FPDAmmoChoice> UPDInventoryComponent::GetAmmoChoices(const UPDItemDefinition* WeaponDefinition) const
{
	TArray<FPDAmmoChoice> Choices;
	const UPDItemCatalog* Catalog = GetCatalog();
	const UPDItemMagazineTrait* Magazine =
		WeaponDefinition ? WeaponDefinition->FindTrait<UPDItemMagazineTrait>() : nullptr;
	if (!Catalog || !Magazine)
	{
		return Choices;
	}

	for (const UPDItemDefinition* Ammo : Catalog->FindAmmoFor(*Magazine))
	{
		const int32 Count = CountByItemId(Ammo->ItemId);
		if (Count > 0)
		{
			FPDAmmoChoice& Choice = Choices.AddDefaulted_GetRef();
			Choice.ItemId = Ammo->ItemId;
			Choice.Count = Count;
		}
	}
	return Choices;
}

FGameplayTag UPDInventoryComponent::GetQuickslotItemId(int32 Quickslot) const
{
	return State.Quickslots.IsValidIndex(Quickslot) ? State.Quickslots[Quickslot] : FGameplayTag();
}

int32 UPDInventoryComponent::FindQuickslotFor(FGameplayTag ItemId) const
{
	return ItemId.IsValid() ? State.Quickslots.IndexOfByKey(ItemId) : INDEX_NONE;
}

FGameplayTag UPDInventoryComponent::ResolveReloadAmmo(
	const UPDItemMagazineTrait& Magazine,
	int32 LoadedAmmo,
	FGameplayTag LoadedAmmoItemId,
	FGameplayTag RequestedAmmoItemId) const
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!Catalog || !Magazine.UsesInventoryAmmo())
	{
		return FGameplayTag();
	}

	if (RequestedAmmoItemId.IsValid())
	{
		// 탄종 교체는 수동이다. 맞는 규격에 1발 이상 있어야 하고, 같은 탄종이면 덜 찼어야 한다.
		const bool bSameKind = RequestedAmmoItemId == LoadedAmmoItemId;
		const bool bAllowed = Catalog->IsAmmoFor(RequestedAmmoItemId, Magazine) &&
			CountByItemId(RequestedAmmoItemId) > 0 &&
			(!bSameKind || LoadedAmmo < Magazine.Capacity);
		return bAllowed ? RequestedAmmoItemId : FGameplayTag();
	}

	if (LoadedAmmoItemId.IsValid())
	{
		// R은 지금 탄종만 채운다. 다 떨어졌으면 다른 탄종으로 저절로 바꾸지 않는다.
		const bool bAllowed = LoadedAmmo < Magazine.Capacity && CountByItemId(LoadedAmmoItemId) > 0;
		return bAllowed ? LoadedAmmoItemId : FGameplayTag();
	}

	// 한 번도 장전하지 않은 무기는 가진 탄종 중 고르는 순서가 앞선 것(기본탄)부터 넣는다.
	for (const UPDItemDefinition* Ammo : Catalog->FindAmmoFor(Magazine))
	{
		if (CountByItemId(Ammo->ItemId) > 0)
		{
			return Ammo->ItemId;
		}
	}
	return FGameplayTag();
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

	if (Command.Type == EPDInventoryCommandType::RegisterQuickslot ||
		Command.Type == EPDInventoryCommandType::UnregisterQuickslot)
	{
		return ExecuteQuickslotCommand(Command, *Catalog);
	}

	const EPDInventoryCommandType Type = Command.Type;
	const bool bSourceIsEquipment = Type == EPDInventoryCommandType::Unequip ||
		Type == EPDInventoryCommandType::MoveEquipment ||
		Type == EPDInventoryCommandType::DropEquipment ||
		Type == EPDInventoryCommandType::UnloadAmmoFromEquipment;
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

	if (Type == EPDInventoryCommandType::UseItem)
	{
		return ExecuteUseCommand(*Source, *Catalog);
	}

	const bool bDrops = Type == EPDInventoryCommandType::Drop || Type == EPDInventoryCommandType::DropEquipment;
	if (bDrops && GetWorld() && GetWorld()->GetGameState<APDStationGameState>())
	{
		return ExecuteStationDiscard(Command);
	}
	if (bDrops && (!DropHandler.IsBound() || !PDItemExchangePolicy::CanExchangeItems(GetOwner())))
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
	if (Type == EPDInventoryCommandType::UnloadAmmoFromEquipment) RecordHeldWeaponAmmo(Plan, *Catalog);
	TArray<FPDItemInstance> StorageOverflow;
	EPDItemContainerResult ContainerResult = EPDItemContainerResult::InvalidRequest;
	bool bDropFailed = false;
	TArray<APDWorldItemActor*> SpawnedOverflow;
	UPDLootContainerComponent* OverflowTrash = nullptr;
	FPDItemContainer OverflowTrashPlan;
	switch (Type)
	{
	case EPDInventoryCommandType::UnloadAmmo:
		ContainerResult = PDInventory::UnloadAmmo(Plan.Container, Command.SourceSlot, Plan.Container, *Catalog);
		break;
	case EPDInventoryCommandType::UnloadAmmoFromEquipment:
		ContainerResult = PDInventory::UnloadAmmo(Plan.Equipment, Command.SourceSlot, Plan.Container, *Catalog);
		break;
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
		ContainerResult = PlanEquipmentCommand(Command, *Catalog, Plan);
		break;
	}

	if (ContainerResult == EPDItemContainerResult::Success && PDInventory::IsEquipmentCommand(Type))
	{
		// 착용한 배낭·조끼를 버리면 그 장비 칸의 물품을 모두 하나씩 따로 바닥에 내려놓고 장비는 빈 채로 떨어진다.
		// 다른 칸의 물품은 그대로 둔다.
		if (Type == EPDInventoryCommandType::DropEquipment)
		{
			TakeStoredItems(Plan, Command.SourceSlot, StorageOverflow);
		}
		ContainerResult = PlanEquipmentStorage(Plan, *Catalog, true, &StorageOverflow);
		if (ContainerResult == EPDItemContainerResult::Success && Command.bAllowEquipmentSwap && !StorageOverflow.IsEmpty())
			ContainerResult = EPDItemContainerResult::NotEnoughSlots;
		if (ContainerResult == EPDItemContainerResult::Success)
		{
			ContainerResult = PlanStationTrashItems(StorageOverflow, OverflowTrash, OverflowTrashPlan);
			if (ContainerResult == EPDItemContainerResult::Success && !OverflowTrash)
				bDropFailed = !SpawnStorageOverflow(StorageOverflow, SpawnedOverflow);
		}
		if (!bDropFailed && ContainerResult == EPDItemContainerResult::Success && Type == EPDInventoryCommandType::DropEquipment)
		{
			bDropFailed = !DropHandler.Execute(*Source);
		}
	}

	if (bDropFailed)
	{
		for (APDWorldItemActor* Spawned : SpawnedOverflow) if (IsValid(Spawned)) Spawned->Destroy();
		Result.Status = EPDInventoryCommandStatus::DropFailed;
		return Result;
	}

	Result.ContainerResult = ContainerResult;
	if (ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = OverflowTrash && ContainerResult == EPDItemContainerResult::NotEnoughSlots
			? EPDInventoryCommandStatus::StationTrashFull : EPDInventoryCommandStatus::Rejected;
		return Result;
	}

	if (PDInventory::IsEquipmentCommand(Type)) InterruptEquipmentChange();
	CommitState(MoveTemp(Plan), [&]
	{
		if (OverflowTrash) OverflowTrash->ServerCommitContainer(MoveTemp(OverflowTrashPlan));
		if (Type == EPDInventoryCommandType::UnloadAmmoFromEquipment)
		{
			auto* Hand = FindBodyHand();
			auto* Held = Hand ? Hand->GetHeldItem() : nullptr;
			if (Held && Held->IsEquippedBy(this) && Held->GetItemInstance().InstanceId == Command.ExpectedSourceId)
			{
				// The stored magazine is already empty, so its callback cannot reintroduce old rounds or commit twice.
				if (auto* Magazine = Held->GetMagazineComponent()) Magazine->InitializeMagazineWithAmmo(0, FGameplayTag());
			}
		}
	});
	if (PDInventory::IsEquipmentCommand(Type))
	{
		SyncHandWithSelection();
	}
	Result.Status = EPDInventoryCommandStatus::Applied;
	Result.Revision = State.Revision;
	return Result;
}

bool UPDInventoryComponent::IsContainerCommand(EPDInventoryCommandType Type)
{
	return Type == EPDInventoryCommandType::TakeFromContainer ||
		Type == EPDInventoryCommandType::TakeFromContainerToEquipment ||
		Type == EPDInventoryCommandType::PutIntoContainer ||
		Type == EPDInventoryCommandType::PutEquipmentIntoContainer ||
		Type == EPDInventoryCommandType::UnloadAmmoInContainer ||
		Type == EPDInventoryCommandType::SplitInContainer;
}

FPDInventoryCommandResult UPDInventoryComponent::ServerExecuteContainerCommand(
	const FPDInventoryCommand& Command,
	UPDLootContainerComponent& LootContainer)
{
	FPDInventoryCommandResult Result;
	Result.Revision = State.Revision;
	APlayerState* Viewer = Cast<APlayerState>(GetOwner());
	if (!HasServerAuthority() || !Viewer || !IsContainerCommand(Command.Type))
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}
	if (Command.ExpectedContainer && Command.ExpectedContainer != &LootContainer)
	{
		Result.Status = EPDInventoryCommandStatus::Stale;
		return Result;
	}

	const UPDItemCatalog* Catalog = GetCatalog();
	if (!Catalog)
	{
		Result.Status = EPDInventoryCommandStatus::NotReady;
		return Result;
	}
	if (const auto* Station = GetWorld() ? GetWorld()->GetGameState<APDStationGameState>() : nullptr;
		Station && Station->GetStationTrash() == &LootContainer &&
		(Command.Type == EPDInventoryCommandType::PutIntoContainer || Command.Type == EPDInventoryCommandType::PutEquipmentIntoContainer))
	{
		FPDInventoryCommand Discard = Command;
		Discard.Type = Command.Type == EPDInventoryCommandType::PutEquipmentIntoContainer
			? EPDInventoryCommandType::DropEquipment : EPDInventoryCommandType::Drop;
		const auto& SourceStore = Discard.Type == EPDInventoryCommandType::DropEquipment ? State.Equipment : State.Container;
		if (const auto* Source = SourceStore.FindBySlot(Command.SourceSlot)) Discard.Quantity = Source->Quantity;
		return ExecuteStationDiscard(Discard);
	}

	const EPDInventoryCommandType Type = Command.Type;
	const bool bTake = Type == EPDInventoryCommandType::TakeFromContainer ||
		Type == EPDInventoryCommandType::TakeFromContainerToEquipment;
	const bool bFromEquipment = Type == EPDInventoryCommandType::PutEquipmentIntoContainer;
	const bool bToEquipment = Type == EPDInventoryCommandType::TakeFromContainerToEquipment;
	const bool bWithinContainer = Type == EPDInventoryCommandType::UnloadAmmoInContainer || Type == EPDInventoryCommandType::SplitInContainer;
	const FPDItemContainer& SourceContainer = (bTake || bWithinContainer)
		? LootContainer.GetContainer()
		: bFromEquipment ? State.Equipment : State.Container;

	// 요청을 만들 때 본 원본이 그대로일 때만 처리한다. 다른 사람이 먼저 가져갔으면 여기서 걸린다.
	const FPDItemInstance* Source = SourceContainer.FindBySlot(Command.SourceSlot);
	if (!Source || Source->InstanceId != Command.ExpectedSourceId || Source->Quantity != Command.ExpectedSourceQuantity)
	{
		Result.Status = EPDInventoryCommandStatus::Stale;
		return Result;
	}

	// 정체를 확인하지 않은 아이템은 가져올 수 없다.
	if ((bTake || bWithinContainer) && !LootContainer.IsRevealedFor(Viewer, Source->InstanceId))
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}
	if (bToEquipment && Command.bAllowEquipmentSwap)
	{
		const auto* Target = State.Equipment.FindBySlot(Command.TargetSlot);
		if (!State.Equipment.IsValidSlotIndex(Command.TargetSlot) ||
			(Command.ExpectedTargetId.IsValid() ? !Target || Target->InstanceId != Command.ExpectedTargetId : Target != nullptr))
		{
			Result.Status = EPDInventoryCommandStatus::Stale;
			return Result;
		}
	}

	const FPDItemInstance OriginalSource = *Source;
	TArray<FGuid> KnownLootIds;
	FPDInventoryReplicatedState Plan = State;
	FPDItemContainer LootPlan = LootContainer.GetContainer();

	// 손에 든 무기가 옮겨질 수 있으므로 지금 장전 탄부터 적어 둔다.
	RecordHeldWeaponAmmo(Plan, *Catalog);

	TArray<FPDItemInstance> StorageOverflow;
	EPDItemContainerResult ContainerResult = EPDItemContainerResult::InvalidRequest;
	if (Type == EPDInventoryCommandType::UnloadAmmoInContainer)
	{
		ContainerResult = PDInventory::UnloadAmmo(LootPlan, Command.SourceSlot, LootPlan, *Catalog, [&](const FPDItemInstance& Ammo)
		{
			return LootContainer.PlanKnownInsertion(LootPlan, Ammo, INDEX_NONE, *Catalog, Viewer, KnownLootIds);
		});
	}
	else if (Type == EPDInventoryCommandType::SplitInContainer)
	{
		int32 NewSlot = INDEX_NONE;
		ContainerResult = LootPlan.TrySplit(Command.SourceSlot, Command.Quantity, *Catalog, NewSlot);
		if (ContainerResult == EPDItemContainerResult::Success) KnownLootIds.Add(LootPlan.FindBySlot(NewSlot)->InstanceId);
	}
	else if (Type == EPDInventoryCommandType::TakeFromContainer)
	{
		ContainerResult = PDInventory::TransferStack(LootPlan, Command.SourceSlot, Plan.Container, Command.TargetSlot, *Catalog);
	}
	else if (bToEquipment)
	{
		ContainerResult = PlanTakeEquipmentToSlot(LootPlan, Command.SourceSlot, Command.TargetSlot, Plan, *Catalog, Command.bAllowEquipmentSwap);
	}
	else
	{
		FPDItemContainer& From = bFromEquipment ? Plan.Equipment : Plan.Container;
		ContainerResult = LootContainer.PlanKnownInsertion(LootPlan, *From.FindBySlot(Command.SourceSlot), Command.TargetSlot, *Catalog, Viewer, KnownLootIds);
		if (ContainerResult == EPDItemContainerResult::Success)
		{
			FPDItemInstance Removed;
			ContainerResult = From.TryRemove(Command.SourceSlot, OriginalSource.Quantity, Removed);
		}
		if (ContainerResult == EPDItemContainerResult::Success && bFromEquipment &&
			Plan.SelectedEquipmentSlot == Command.SourceSlot)
		{
			Plan.SelectedEquipmentSlot = INDEX_NONE;
		}
	}

	if (ContainerResult == EPDItemContainerResult::Success && (bToEquipment || bFromEquipment))
	{
		const APDStationGameState* Station = Cast<APDStationGameState>(LootContainer.GetOwner());
		const bool bStationTrash = Station && Station->GetStationTrash() == &LootContainer;
		// 휴지통으로 장비를 옮길 때 착용 수납칸의 내용물을 흘리지 않는다.
		ContainerResult = PlanEquipmentStorage(Plan, *Catalog, true, bStationTrash ? nullptr : &StorageOverflow);
		if (ContainerResult == EPDItemContainerResult::Success && Command.bAllowEquipmentSwap && !StorageOverflow.IsEmpty())
			ContainerResult = EPDItemContainerResult::NotEnoughSlots;
	}

	Result.ContainerResult = ContainerResult;
	if (ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = EPDInventoryCommandStatus::Rejected;
		return Result;
	}

	UPDLootContainerComponent* OverflowTrash = nullptr;
	FPDItemContainer OverflowTrashPlan;
	Result.ContainerResult = PlanStationTrashItems(StorageOverflow, OverflowTrash, OverflowTrashPlan);
	if (Result.ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = Result.ContainerResult == EPDItemContainerResult::NotEnoughSlots
			? EPDInventoryCommandStatus::StationTrashFull : EPDInventoryCommandStatus::Rejected;
		return Result;
	}
	TArray<APDWorldItemActor*> SpawnedOverflow;
	if (!OverflowTrash && !SpawnStorageOverflow(StorageOverflow, SpawnedOverflow))
	{
		Result.Status = EPDInventoryCommandStatus::DropFailed;
		return Result;
	}
	if (bToEquipment || bFromEquipment) InterruptEquipmentChange();
	CommitState(MoveTemp(Plan), [&]
	{
		if (OverflowTrash) OverflowTrash->ServerCommitContainer(MoveTemp(OverflowTrashPlan));
		LootContainer.ServerCommitContainer(MoveTemp(LootPlan));
	});
	LootContainer.ServerRevealItemsFor(Viewer, KnownLootIds);
	if (bToEquipment || bFromEquipment)
	{
		SyncHandWithSelection();
	}

	Result.Status = EPDInventoryCommandStatus::Applied;
	Result.Revision = State.Revision;
	return Result;
}

int32 UPDInventoryComponent::ServerMoveAllIntoContainer(UPDLootContainerComponent& LootContainer)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog)
	{
		return 0;
	}

	FPDInventoryReplicatedState Plan = State;
	FPDItemContainer LootPlan = LootContainer.GetContainer();

	// 손에 든 무기의 지금 장전 탄을 먼저 적어야 시체의 무기가 그 탄을 갖는다.
	RecordHeldWeaponAmmo(Plan, *Catalog);

	int32 Moved = 0;
	int32 Left = 0;
	auto MoveAll = [&](FPDItemContainer& From)
	{
		TArray<FPDItemContainerEntry> Entries = From.GetEntries();
		Entries.Sort([](const FPDItemContainerEntry& A, const FPDItemContainerEntry& B) { return A.SlotIndex < B.SlotIndex; });
		for (const FPDItemContainerEntry& Entry : Entries)
		{
			if (FPDItemContainer::TryTransferAll(From, Entry.SlotIndex, LootPlan, *Catalog) == EPDItemContainerResult::Success)
			{
				++Moved;
			}
			else
			{
				++Left;
			}
		}
	};
	MoveAll(Plan.Equipment);
	MoveAll(Plan.Container);

	// 다 담지 못한 물품이 가방·조끼 칸에 남았으면 그 칸의 장비도 몸에 남긴다.
	for (const int32 EquipmentSlot : StorageEquipmentSlots)
	{
		const bool bHoldsLeftovers = Plan.Container.GetEntries().ContainsByPredicate([this, EquipmentSlot](const FPDItemContainerEntry& Entry)
		{
			return FindStorageEquipmentSlot(Entry.SlotIndex) == EquipmentSlot;
		});
		const FPDItemInstance* Worn = State.Equipment.FindBySlot(EquipmentSlot);
		int32 LootSlot = INDEX_NONE;
		if (bHoldsLeftovers && Worn && LootPlan.FindByInstanceId(Worn->InstanceId, &LootSlot) &&
			FPDItemContainer::TryTransferToSlot(LootPlan, LootSlot, Plan.Equipment, EquipmentSlot, *Catalog) == EPDItemContainerResult::Success)
		{
			--Moved;
			++Left;
		}
	}
	if (PlanEquipmentStorage(Plan, *Catalog, false) != EPDItemContainerResult::Success)
	{
		UE_LOG(LogPDInventory, Error, TEXT("Corpse transfer rejected: remaining contents require their worn containers."));
		return 0;
	}

	for (FGameplayTag& Quickslot : Plan.Quickslots)
	{
		Quickslot = FGameplayTag();
	}
	Plan.SelectedEquipmentSlot = INDEX_NONE;
	Plan.SelectedQuickslot = INDEX_NONE;

	if (Left > 0)
	{
		UE_LOG(
			LogPDInventory,
			Warning,
			TEXT("'%s': 컨테이너 '%s'에 다 담지 못해 %d묶음을 인벤토리에 남겼습니다."),
			*GetNameSafe(GetOwner()),
			*GetNameSafe(LootContainer.GetOwner()),
			Left);
	}

	CommitState(MoveTemp(Plan));
	LootContainer.ServerCommitContainer(MoveTemp(LootPlan));

	// 손의 무기와 퀵슬롯 아이템은 이제 컨테이너에 있다. 손의 액터는 떨어뜨리지 않고 없앤다.
	if (UPDHeldItemComponent* Hand = FindBodyHand())
	{
		const APDWorldItemActor* Held = Hand->GetHeldItem();
		if (Held && (Held->IsEquippedBy(this) || Held->IsQuickslotItemOf(this)))
		{
			Hand->DestroyHeldItem();
		}
	}
	return Moved;
}

bool UPDInventoryComponent::IsStashCommand(EPDInventoryCommandType Type)
{
	return Type == EPDInventoryCommandType::StoreAllInStash || Type == EPDInventoryCommandType::TakeFromStash ||
		Type == EPDInventoryCommandType::TakeFromStashToEquipment ||
		Type == EPDInventoryCommandType::PutIntoStash ||
		Type == EPDInventoryCommandType::PutEquipmentIntoStash ||
		Type == EPDInventoryCommandType::MoveInStash ||
		Type == EPDInventoryCommandType::SwapInStash ||
		Type == EPDInventoryCommandType::MergeInStash ||
		Type == EPDInventoryCommandType::SplitInStash ||
		Type == EPDInventoryCommandType::SortStash || Type == EPDInventoryCommandType::DropFromStash || Type == EPDInventoryCommandType::UnloadAmmoInStash;
}

int32 UPDInventoryComponent::GetSortCategory(const FGameplayTag& ItemId)
{
	return PDInventory::GetSortCategory(ItemId);
}

FPDInventoryCommandResult UPDInventoryComponent::ServerExecuteStashCommand(const FPDInventoryCommand& Command,
	const FPDInventoryDropHandler& DropHandler)
{
	FPDInventoryCommandResult Result;
	Result.Revision = State.Revision;
	if (!HasServerAuthority() || !IsStashCommand(Command.Type))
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
	if (Type == EPDInventoryCommandType::StoreAllInStash)
	{
		if (Command.ExpectedRevision != State.Revision) { Result.Status = EPDInventoryCommandStatus::Stale; return Result; }
		FPDInventoryReplicatedState Plan = State;
		auto Entries = Plan.Container.GetEntries();
		Entries.Sort([](const auto& A, const auto& B) { return A.SlotIndex < B.SlotIndex; });
		for (const auto& Entry : Entries)
		{
			if (PDInventory::TransferStack(Plan.Container, Entry.SlotIndex, Plan.Stash, INDEX_NONE, *Catalog) == EPDItemContainerResult::Success)
				++Result.AffectedStacks;
		}
		Result.RemainingStacks = Plan.Container.GetUsedSlotCount();
		if (Result.AffectedStacks > 0) CommitState(MoveTemp(Plan));
		Result.ContainerResult = Result.AffectedStacks > 0 || Entries.IsEmpty() ? EPDItemContainerResult::Success : EPDItemContainerResult::NotEnoughSlots;
		Result.Status = Result.ContainerResult == EPDItemContainerResult::Success ? EPDInventoryCommandStatus::Applied : EPDInventoryCommandStatus::Rejected;
		Result.Revision = State.Revision;
		return Result;
	}
	if (Type == EPDInventoryCommandType::DropFromStash && GetWorld() && GetWorld()->GetGameState<APDStationGameState>())
	{
		return ExecuteStationDiscard(Command);
	}
	if (Type == EPDInventoryCommandType::DropFromStash &&
		(!DropHandler.IsBound() || !PDItemExchangePolicy::CanExchangeItems(GetOwner())))
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}
	if (Type == EPDInventoryCommandType::SortStash)
	{
		// 정렬은 원본 칸이 없다. 창고 사본을 정렬해 성공할 때만 반영한다.
		FPDInventoryReplicatedState Plan = State;
		Result.ContainerResult = PDInventory::SortContainer(Plan.Stash, *Catalog);
		if (Result.ContainerResult != EPDItemContainerResult::Success)
		{
			Result.Status = EPDInventoryCommandStatus::Rejected;
			return Result;
		}
		CommitState(MoveTemp(Plan));
		Result.Status = EPDInventoryCommandStatus::Applied;
		Result.Revision = State.Revision;
		return Result;
	}
	const bool bFromEquipment = Type == EPDInventoryCommandType::PutEquipmentIntoStash;
	const bool bFromInventory = Type == EPDInventoryCommandType::PutIntoStash;
	const bool bWithinStash = Type == EPDInventoryCommandType::MoveInStash ||
		Type == EPDInventoryCommandType::SwapInStash ||
		Type == EPDInventoryCommandType::MergeInStash ||
		Type == EPDInventoryCommandType::SplitInStash;
	const FPDItemContainer& SourceContainer = bFromEquipment ? State.Equipment : bFromInventory ? State.Container : State.Stash;

	// 요청을 만들 때 본 원본(창고 안 정리는 대상도)이 그대로일 때만 처리한다.
	const FPDItemInstance* Source = SourceContainer.FindBySlot(Command.SourceSlot);
	const bool bSourceMatches = Source &&
		Source->InstanceId == Command.ExpectedSourceId &&
		Source->Quantity == Command.ExpectedSourceQuantity;
	const bool bUsesTarget = bWithinStash && Type != EPDInventoryCommandType::SplitInStash;
	const FPDItemInstance* Target = State.Stash.FindBySlot(Command.TargetSlot);
	const bool bTargetMatches = Command.ExpectedTargetId.IsValid()
		? Target && Target->InstanceId == Command.ExpectedTargetId
		: Target == nullptr;
	if (!bSourceMatches || (bUsesTarget && !bTargetMatches))
	{
		Result.Status = EPDInventoryCommandStatus::Stale;
		return Result;
	}
	if (Type == EPDInventoryCommandType::TakeFromStashToEquipment && Command.bAllowEquipmentSwap)
	{
		const auto* EquipmentTarget = State.Equipment.FindBySlot(Command.TargetSlot);
		if (!State.Equipment.IsValidSlotIndex(Command.TargetSlot) ||
			(Command.ExpectedTargetId.IsValid() ? !EquipmentTarget || EquipmentTarget->InstanceId != Command.ExpectedTargetId : EquipmentTarget != nullptr))
		{
			Result.Status = EPDInventoryCommandStatus::Stale;
			return Result;
		}
	}

	FPDInventoryReplicatedState Plan = State;

	// 손에 든 무기가 옮겨질 수 있으므로 지금 장전 탄부터 적어 둔다.
	RecordHeldWeaponAmmo(Plan, *Catalog);

	TArray<FPDItemInstance> StorageOverflow;
	EPDItemContainerResult ContainerResult = EPDItemContainerResult::InvalidRequest;
	switch (Type)
	{
	case EPDInventoryCommandType::TakeFromStash:
		ContainerResult = PDInventory::TransferStack(Plan.Stash, Command.SourceSlot, Plan.Container, Command.TargetSlot, *Catalog);
		break;

	case EPDInventoryCommandType::TakeFromStashToEquipment:
		ContainerResult = PlanTakeEquipmentToSlot(Plan.Stash, Command.SourceSlot, Command.TargetSlot, Plan, *Catalog, Command.bAllowEquipmentSwap);
		break;

	case EPDInventoryCommandType::PutIntoStash:
		ContainerResult = PDInventory::TransferStack(Plan.Container, Command.SourceSlot, Plan.Stash, Command.TargetSlot, *Catalog);
		break;

	case EPDInventoryCommandType::PutEquipmentIntoStash:
		ContainerResult = PDInventory::TransferStack(Plan.Equipment, Command.SourceSlot, Plan.Stash, Command.TargetSlot, *Catalog);
		if (ContainerResult == EPDItemContainerResult::Success && Plan.SelectedEquipmentSlot == Command.SourceSlot)
		{
			Plan.SelectedEquipmentSlot = INDEX_NONE;
		}
		break;

	case EPDInventoryCommandType::UnloadAmmoInStash:
		ContainerResult = PDInventory::UnloadAmmo(Plan.Stash, Command.SourceSlot, Plan.Stash, *Catalog);
		break;
	case EPDInventoryCommandType::MoveInStash:
		ContainerResult = Plan.Stash.TryMove(Command.SourceSlot, Command.TargetSlot);
		break;

	case EPDInventoryCommandType::SwapInStash:
		ContainerResult = Plan.Stash.TrySwap(Command.SourceSlot, Command.TargetSlot);
		break;

	case EPDInventoryCommandType::MergeInStash:
		{
			int32 MovedQuantity = 0;
			ContainerResult = Plan.Stash.TryMerge(Command.SourceSlot, Command.TargetSlot, *Catalog, MovedQuantity);
			break;
		}

	case EPDInventoryCommandType::DropFromStash:
		{
			FPDItemInstance Removed;
			ContainerResult = Plan.Stash.TryRemove(Command.SourceSlot, Command.Quantity, Removed);
			if (ContainerResult == EPDItemContainerResult::Success && !DropHandler.Execute(Removed))
			{
				Result.Status = EPDInventoryCommandStatus::DropFailed;
				return Result;
			}
			break;
		}
	case EPDInventoryCommandType::SplitInStash:
		{
			int32 NewSlot = INDEX_NONE;
			ContainerResult = Plan.Stash.TrySplit(Command.SourceSlot, Command.Quantity, *Catalog, NewSlot);
			break;
		}

	default:
		break;
	}

	if (ContainerResult == EPDItemContainerResult::Success &&
		(bFromEquipment || Type == EPDInventoryCommandType::TakeFromStashToEquipment))
	{
		ContainerResult = PlanEquipmentStorage(Plan, *Catalog, true, &StorageOverflow);
		if (ContainerResult == EPDItemContainerResult::Success && Command.bAllowEquipmentSwap && !StorageOverflow.IsEmpty())
			ContainerResult = EPDItemContainerResult::NotEnoughSlots;
	}

	Result.ContainerResult = ContainerResult;
	if (ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = EPDInventoryCommandStatus::Rejected;
		return Result;
	}

	UPDLootContainerComponent* OverflowTrash = nullptr;
	FPDItemContainer OverflowTrashPlan;
	Result.ContainerResult = PlanStationTrashItems(StorageOverflow, OverflowTrash, OverflowTrashPlan);
	if (Result.ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = Result.ContainerResult == EPDItemContainerResult::NotEnoughSlots
			? EPDInventoryCommandStatus::StationTrashFull : EPDInventoryCommandStatus::Rejected;
		return Result;
	}
	TArray<APDWorldItemActor*> SpawnedOverflow;
	if (!OverflowTrash && !SpawnStorageOverflow(StorageOverflow, SpawnedOverflow))
	{
		Result.Status = EPDInventoryCommandStatus::DropFailed;
		return Result;
	}
	if (bFromEquipment || Type == EPDInventoryCommandType::TakeFromStashToEquipment) InterruptEquipmentChange();
	CommitState(MoveTemp(Plan), [&] { if (OverflowTrash) OverflowTrash->ServerCommitContainer(MoveTemp(OverflowTrashPlan)); });
	if (bFromEquipment || Type == EPDInventoryCommandType::TakeFromStashToEquipment)
	{
		SyncHandWithSelection();
	}

	Result.Status = EPDInventoryCommandStatus::Applied;
	Result.Revision = State.Revision;
	return Result;
}

int32 UPDInventoryComponent::CountIncludingStash(FGameplayTag ItemId) const
{
	return int32(FMath::Min<int64>(MAX_int32, int64(State.Container.CountByItemId(ItemId)) + State.Stash.CountByItemId(ItemId)));
}

int32 UPDInventoryComponent::CountForQuestSubmission(FGameplayTag ItemId) const
{
	return int32(FMath::Min<int64>(MAX_int32, int64(CountIncludingStash(ItemId)) + State.SafePocket.CountByItemId(ItemId)));
}

EPDItemContainerResult UPDInventoryComponent::ServerAddToStash(const FPDItemInstance& Item)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDInventoryReplicatedState Plan = State;
	const EPDItemContainerResult Result = Plan.Stash.TryAddAll(Item, *Catalog);
	if (Result == EPDItemContainerResult::Success)
	{
		CommitState(MoveTemp(Plan));
	}
	return Result;
}

EPDItemContainerResult UPDInventoryComponent::ServerCreateInStash(FGameplayTag ItemId, int32 Quantity)
{
	return ServerAddToStash(FPDItemInstance::MakeNew(ItemId, Quantity));
}

EPDItemContainerResult UPDInventoryComponent::ServerConsumeFromInventoryThenStash(FGameplayTag ItemId, int32 Quantity)
{
	if (!HasServerAuthority() || !ItemId.IsValid() || Quantity <= 0)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const int32 InInventory = State.Container.CountByItemId(ItemId);
	if (InInventory + State.Stash.CountByItemId(ItemId) < Quantity)
	{
		return EPDItemContainerResult::NotEnoughQuantity;
	}

	// 인벤토리부터 쓰고 모자란 만큼 창고에서 쓴다.
	FPDInventoryReplicatedState Plan = State;
	const int32 FromInventory = FMath::Min(InInventory, Quantity);
	EPDItemContainerResult Result = FromInventory > 0
		? Plan.Container.TryConsumeByItemId(ItemId, FromInventory)
		: EPDItemContainerResult::Success;
	if (Result == EPDItemContainerResult::Success && Quantity > FromInventory)
	{
		Result = Plan.Stash.TryConsumeByItemId(ItemId, Quantity - FromInventory);
	}
	if (Result == EPDItemContainerResult::Success)
	{
		CommitState(MoveTemp(Plan));
	}
	return Result;
}

FPDPersonalItemSnapshot UPDInventoryComponent::MakeSnapshot() const
{
	FPDInventoryReplicatedState Current = State;
	if (const UPDItemCatalog* Catalog = GetCatalog())
	{
		// 손에 든 무기는 장전 탄을 액터가 들고 있다. 지금 값을 담는다.
		RecordHeldWeaponAmmo(Current, *Catalog);
	}

	FPDPersonalItemSnapshot Snapshot;
	Snapshot.Version = FPDPersonalItemSnapshot::CurrentVersion;
	Snapshot.Inventory = Current.Container.GetEntries();
	Snapshot.Equipment = Current.Equipment.GetEntries();
	Snapshot.Quickslots = Current.Quickslots;
	Snapshot.Stash = Current.Stash.GetEntries();
	Snapshot.SafePocket = Current.SafePocket.GetEntries();
	return Snapshot;
}

bool UPDInventoryComponent::ValidateSnapshot(const FPDPersonalItemSnapshot& Snapshot, FString& OutError) const
{
	FPDInventoryReplicatedState Plan = State;
	if (!RestoreSnapshotPlan(Snapshot, Plan, OutError)) return false;
	const UPDItemCatalog* Catalog = GetCatalog();
	const FPDItemContainer& Inventory = Plan.Container;
	const FPDItemContainer& Equipment = Plan.Equipment;
	const FPDItemContainer& Stash = Plan.Stash;

	// 같은 아이템이 두 곳에 있으면 복제된 것이다.
	TSet<FGuid> SeenIds;
	if (!PDInventory::CollectUniqueIds(Inventory.GetEntries(), SeenIds, OutError) ||
		!PDInventory::CollectUniqueIds(Equipment.GetEntries(), SeenIds, OutError) ||
		!PDInventory::CollectUniqueIds(Stash.GetEntries(), SeenIds, OutError) ||
		!PDInventory::CollectUniqueIds(Plan.SafePocket.GetEntries(), SeenIds, OutError))
	{
		return false;
	}

	if (Snapshot.Quickslots.Num() > QuickslotCount)
	{
		OutError = FString::Printf(TEXT("퀵슬롯이 %d칸입니다(최대 %d)."), Snapshot.Quickslots.Num(), QuickslotCount);
		return false;
	}
	TSet<FGameplayTag> SeenKinds;
	for (const FGameplayTag& ItemId : Snapshot.Quickslots)
	{
		if (!ItemId.IsValid())
		{
			continue;
		}

		const UPDItemDefinition* Definition = Catalog->FindDefinition(ItemId);
		if (!Definition || !Definition->CanRegisterQuickslot())
		{
			OutError = FString::Printf(TEXT("퀵슬롯에 등록할 수 없는 %s가 있습니다."), *ItemId.ToString());
			return false;
		}

		bool bAlreadySeen = false;
		SeenKinds.Add(ItemId, &bAlreadySeen);
		if (bAlreadySeen)
		{
			OutError = FString::Printf(TEXT("퀵슬롯에 %s가 두 번 있습니다."), *ItemId.ToString());
			return false;
		}
	}
	return true;
}

bool UPDInventoryComponent::ServerApplySnapshot(const FPDPersonalItemSnapshot& Snapshot, FString& OutError, bool bProfileRestore)
{
	if (!HasServerAuthority())
	{
		OutError = TEXT("서버에서만 되살릴 수 있습니다.");
		return false;
	}
	if (!ValidateSnapshot(Snapshot, OutError))
	{
		return false;
	}

	// 손의 액터를 먼저 없앤다. 나중에 없애면 액터가 들고 있던 장전 탄이 되살린 무기에 덮어써진다.
	InterruptEquipmentChange();
	if (UPDHeldItemComponent* Hand = FindBodyHand())
	{
		const APDWorldItemActor* Held = Hand->GetHeldItem();
		if (Held && (Held->IsEquippedBy(this) || Held->IsQuickslotItemOf(this)))
		{
			Hand->DestroyHeldItem();
		}
	}

	FPDInventoryReplicatedState Plan = State;
	if (!RestoreSnapshotPlan(Snapshot, Plan, OutError)) return false;
	Plan.Quickslots = Snapshot.Quickslots;
	Plan.Quickslots.SetNum(QuickslotCount);
	Plan.SelectedEquipmentSlot = INDEX_NONE;
	Plan.SelectedQuickslot = INDEX_NONE;

	// 인벤토리에 없는 종류의 등록은 CommitState가 푼다.
	if (bProfileRestore) Plan.ProfileRestoreRevision = State.Revision + 1;
	CommitState(MoveTemp(Plan));
	return true;
}

bool UPDInventoryComponent::ServerSelectEquipmentSlot(int32 EquipmentSlot)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	UPDHeldItemComponent* Hand = FindBodyHand();
	if (!HasServerAuthority() || !IsWeaponSlot(EquipmentSlot) || !Catalog || !Hand || Hand->AreHandsBlocked() ||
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
	Plan.SelectedQuickslot = INDEX_NONE;
	CommitState(MoveTemp(Plan));
	SyncHandWithSelection();
	return State.SelectedEquipmentSlot == EquipmentSlot;
}

bool UPDInventoryComponent::ServerSelectQuickslot(int32 Quickslot)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	UPDHeldItemComponent* Hand = FindBodyHand();
	if (!HasServerAuthority() || !Catalog || !Hand || Hand->AreHandsBlocked() ||
		IsHandHoldingOtherItem(*Hand))
	{
		return false;
	}

	// 빈 칸, 보유량이 없는 칸, 이미 든 칸은 아무것도 바꾸지 않는다.
	const FGameplayTag ItemId = GetQuickslotItemId(Quickslot);
	if (!ItemId.IsValid() || Quickslot == State.SelectedQuickslot || State.Container.CountByItemId(ItemId) <= 0)
	{
		return false;
	}

	FPDInventoryReplicatedState Plan = State;
	RecordHeldWeaponAmmo(Plan, *Catalog);
	Plan.SelectedEquipmentSlot = INDEX_NONE;
	Plan.SelectedQuickslot = Quickslot;
	CommitState(MoveTemp(Plan));
	SyncHandWithSelection();
	return State.SelectedQuickslot == Quickslot;
}

void UPDInventoryComponent::HandleQuickslotItemLeftHand(FGameplayTag ItemId)
{
	// 다른 칸으로 바꾸는 중이면 이미 새 칸을 골라 두었다. 지금 고른 칸의 종류일 때만 푼다.
	if (!HasServerAuthority() || !ItemId.IsValid() || GetQuickslotItemId(State.SelectedQuickslot) != ItemId)
	{
		return;
	}

	FPDInventoryReplicatedState Plan = State;
	Plan.SelectedQuickslot = INDEX_NONE;
	CommitState(MoveTemp(Plan));
}

FPDInventoryCommandResult UPDInventoryComponent::ExecuteUseCommand(
	const FPDItemInstance& Source,
	const UPDItemCatalog& Catalog)
{
	FPDInventoryCommandResult Result;
	Result.Revision = State.Revision;
	Result.Status = EPDInventoryCommandStatus::NotAllowed;

	// 퀵슬롯에 올릴 수 있고 시간을 들여 쓰는 소모품만 가방에서 바로 쓴다. 무기·투척물은 손에 든 뒤 쓴다.
	const UPDItemDefinition* Definition = Catalog.FindDefinition(Source.ItemId);
	if (!Definition || !Definition->CanRegisterQuickslot() ||
		!Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()))
	{
		Result.Status = EPDInventoryCommandStatus::Rejected;
		Result.ContainerResult = EPDItemContainerResult::InvalidRequest;
		return Result;
	}

	const UPDHeldItemComponent* Hand = FindBodyHand();
	UPDAbilitySystemComponent* AbilitySystem = GetAbilitySystem();
	if (!Hand || Hand->AreHandsBlocked() || !AbilitySystem || AbilitySystem->IsTimedActionActive())
	{
		return Result;
	}

	if (!BagUseSource)
	{
		BagUseSource = NewObject<UPDAbilitySourceComponent>(GetOwner(), TEXT("BagUseSource"));
		BagUseSource->SetIsReplicated(true);
		BagUseSource->RegisterComponent();
	}

	// 지난 사용은 끝났다(시간 행동 중이면 위에서 거절했다). 다른 종류를 쓰려면 먼저 부여를 회수한다.
	if (BagUseSource->GetGrantedAbilityHandle().IsValid())
	{
		BagUseSource->Revoke(false);
	}
	// 활성화 중 조건 불충족으로 즉시 끝나도 TryActivate는 true일 수 있다. 실제 진행 상태까지 확인한다.
	if (!BagUseSource->ConfigureAbilityDefinition(Definition->UseAction.Get()) ||
		!BagUseSource->GrantToAbilitySystem(AbilitySystem) ||
		!BagUseSource->TryActivate() || !AbilitySystem->IsTimedActionActive())
	{
		BagUseSource->Revoke(false);
		return Result;
	}

	Result.Status = EPDInventoryCommandStatus::Applied;
	return Result;
}

FPDInventoryCommandResult UPDInventoryComponent::ExecuteQuickslotCommand(
	const FPDInventoryCommand& Command,
	const UPDItemCatalog& Catalog)
{
	FPDInventoryCommandResult Result;
	Result.Revision = State.Revision;
	if (!State.Quickslots.IsValidIndex(Command.TargetSlot))
	{
		Result.Status = EPDInventoryCommandStatus::Rejected;
		Result.ContainerResult = EPDItemContainerResult::InvalidRequest;
		return Result;
	}

	FPDInventoryReplicatedState Plan = State;
	if (Command.Type == EPDInventoryCommandType::UnregisterQuickslot)
	{
		Plan.Quickslots[Command.TargetSlot] = FGameplayTag();
		if (Plan.SelectedQuickslot == Command.TargetSlot)
		{
			Plan.SelectedQuickslot = INDEX_NONE;
		}
	}
	else
	{
		// 요청을 만들 때 본 아이템이 그대로일 때만 등록한다.
		const FPDItemInstance* Source = State.Container.FindBySlot(Command.SourceSlot);
		if (!Source || Source->InstanceId != Command.ExpectedSourceId ||
			Source->Quantity != Command.ExpectedSourceQuantity)
		{
			Result.Status = EPDInventoryCommandStatus::Stale;
			return Result;
		}

		// 한 종류는 한 번호에만 둔다. 새 번호에 등록하면 이전 등록을 함께 옮긴다.
		const UPDItemDefinition* Definition = Catalog.FindDefinition(Source->ItemId);
		const int32 Registered = FindQuickslotFor(Source->ItemId);
		if (!Definition || !Definition->CanRegisterQuickslot())
		{
			Result.Status = EPDInventoryCommandStatus::Rejected;
			Result.ContainerResult = EPDItemContainerResult::InvalidRequest;
			return Result;
		}

		if (Registered != INDEX_NONE && Registered != Command.TargetSlot)
		{
			Plan.Quickslots[Registered] = FGameplayTag();
			if (Plan.SelectedQuickslot == Registered)
			{
				// 손에 든 종류는 그대로 두고 선택한 번호만 따라간다.
				Plan.SelectedQuickslot = Command.TargetSlot;
			}
		}

		Plan.Quickslots[Command.TargetSlot] = Source->ItemId;
	}

	Result.Status = EPDInventoryCommandStatus::Applied;
	if (Plan.Quickslots == State.Quickslots && Plan.SelectedQuickslot == State.SelectedQuickslot)
	{
		// 같은 번호에 같은 종류를 다시 등록했거나 빈 칸을 풀었다. 바뀐 것이 없다.
		return Result;
	}

	const FGameplayTag HeldItemId = GetQuickslotItemId(State.SelectedQuickslot);
	CommitState(MoveTemp(Plan));
	if (HeldItemId.IsValid() && GetQuickslotItemId(State.SelectedQuickslot) != HeldItemId)
	{
		// 손에 든 칸의 종류가 바뀌었으면 새 종류를 들고, 풀렸으면 빈손이 된다.
		SyncHandWithSelection();
	}
	Result.Revision = State.Revision;
	return Result;
}

EPDItemContainerResult UPDInventoryComponent::ServerPickUpWorldItem(
	APDWorldItemActor& Item,
	UPDHeldItemComponent& Hand,
	bool& bOutHeld)
{
	bOutHeld = false;
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog || !Item.CanBePickedUp() || !PDItemExchangePolicy::CanExchangeItems(GetOwner()))
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const FPDItemInstance Instance = Item.GetItemInstance();
	const int32 EquipmentSlot = FindEquipmentSlotFor(Instance);
	if (EquipmentSlot == INDEX_NONE)
	{
		return ServerAddItem(Instance);
	}

	FPDInventoryReplicatedState Plan = State;
	FPDItemContainer PickedUp(1, FPDItemContainer::UnlimitedWeight);
	EPDItemContainerResult Result = PickedUp.TryAddAll(Instance, *Catalog);
	if (Result == EPDItemContainerResult::Success)
	{
		Result = FPDItemContainer::TryTransferToSlot(PickedUp, 0, Plan.Equipment, EquipmentSlot, *Catalog);
	}
	if (Result == EPDItemContainerResult::Success)
	{
		Result = PlanEquipmentStorage(Plan, *Catalog, false);
	}
	if (Result != EPDItemContainerResult::Success)
	{
		return Result;
	}

	// 손이 비어 있으면 무기 액터를 그대로 든다. 착용 장비는 손의 물건에 영향을 주지 않는다.
	if (IsWeaponSlot(EquipmentSlot))
	{
		Item.SetEquippedInventory(this);
		if (Hand.TryPickUp(&Item))
		{
			Plan.SelectedEquipmentSlot = EquipmentSlot;
			Plan.SelectedQuickslot = INDEX_NONE;
			bOutHeld = true;
		}
		else Item.SetEquippedInventory(nullptr);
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
		Plan.Equipment.TrySetLoadedAmmo(Weapon.InstanceId, Weapon.LoadedAmmo, Weapon.LoadedAmmoItemId, *Catalog);
	}

	if (Plan.SelectedEquipmentSlot == EquipmentSlot)
	{
		Plan.SelectedEquipmentSlot = INDEX_NONE;
	}
	CommitState(MoveTemp(Plan));
}

void UPDInventoryComponent::RecordEquippedAmmo(
	const FGuid& InstanceId,
	int32 LoadedAmmo,
	FGameplayTag LoadedAmmoItemId)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	const FPDItemInstance* Stored = State.Equipment.FindByInstanceId(InstanceId);
	if (!HasServerAuthority() || !Catalog || !Stored ||
		(Stored->LoadedAmmo == LoadedAmmo && Stored->LoadedAmmoItemId == LoadedAmmoItemId))
	{
		return;
	}

	FPDInventoryReplicatedState Plan = State;
	if (Plan.Equipment.TrySetLoadedAmmo(InstanceId, LoadedAmmo, LoadedAmmoItemId, *Catalog) ==
		EPDItemContainerResult::Success)
	{
		CommitState(MoveTemp(Plan));
	}
}

bool UPDInventoryComponent::ServerSettleReload(
	const UPDItemMagazineTrait& Magazine,
	int32 LoadedAmmo,
	FGameplayTag LoadedAmmoItemId,
	FGameplayTag TargetAmmoItemId,
	int32& OutLoadedAmmo,
	FGameplayTag& OutLoadedAmmoItemId)
{
	OutLoadedAmmo = LoadedAmmo;
	OutLoadedAmmoItemId = LoadedAmmoItemId;
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog || !Catalog->IsAmmoFor(TargetAmmoItemId, Magazine))
	{
		return false;
	}

	FPDInventoryReplicatedState Plan = State;
	const bool bSwitching = LoadedAmmoItemId.IsValid() && LoadedAmmoItemId != TargetAmmoItemId;
	const int32 Kept = bSwitching ? 0 : LoadedAmmo;

	// 고른 탄종을 먼저 꺼낸다. 비는 자리에 돌려받을 탄이 더 들어간다. 모자라면 있는 만큼이다.
	const int32 Taken = FMath::Clamp(
		FMath::Min(Magazine.Capacity - Kept, Plan.Container.CountByItemId(TargetAmmoItemId)),
		0,
		Magazine.Capacity);
	if (Taken > 0 &&
		Plan.Container.TryConsumeByItemId(TargetAmmoItemId, Taken) != EPDItemContainerResult::Success)
	{
		return false;
	}

	// 탄종을 바꾸면 들어 있던 탄을 돌려받는다. 들어가는 만큼 넣고 나머지는 바닥에 내려놓는다.
	const int32 Returned = bSwitching ? LoadedAmmo : 0;
	const int32 Overflow = Returned > 0
		? Returned - Plan.Container.AddUpTo(LoadedAmmoItemId, Returned, *Catalog)
		: 0;

	if (Taken > 0 || Returned > 0)
	{
		CommitState(MoveTemp(Plan));
	}
	if (Overflow > 0)
	{
		const int32 Lost = DropOnGround(LoadedAmmoItemId, Overflow, *Catalog);
		if (Lost > 0)
		{
			UE_LOG(
				LogPDInventory,
				Warning,
				TEXT("돌려받은 탄 '%s' %d발을 바닥에 놓지 못해 잃었습니다."),
				*LoadedAmmoItemId.ToString(),
				Lost);
		}
	}

	OutLoadedAmmo = Kept + Taken;
	OutLoadedAmmoItemId = TargetAmmoItemId;
	return true;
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

void UPDInventoryComponent::CommitState(FPDInventoryReplicatedState&& NewState, TFunction<void()> BeforeNotify)
{
	// 보유량이 0이 된 종류는 등록을 푼다. 그 칸을 들고 있었으면 빈손이 된다.
	ClearEmptyQuickslots(NewState);

	const FGameplayTag PreviousHeldQuickslotItem = GetQuickslotItemId(State.SelectedQuickslot);
	NewState.Revision = State.Revision + 1;
	State = MoveTemp(NewState);
	if (BeforeNotify) BeforeNotify();
	if (GetQuickslotItemId(State.SelectedQuickslot) != PreviousHeldQuickslotItem)
	{
		PutAwayStaleQuickslotItem();
	}
	RefreshEquipmentEffects();
	RefreshEquipmentVisuals();
	OnInventoryChanged.Broadcast();
}

void UPDInventoryComponent::ClearEmptyQuickslots(FPDInventoryReplicatedState& Plan)
{
	for (int32 Quickslot = 0; Quickslot < Plan.Quickslots.Num(); ++Quickslot)
	{
		FGameplayTag& ItemId = Plan.Quickslots[Quickslot];
		if (ItemId.IsValid() && Plan.Container.CountByItemId(ItemId) <= 0)
		{
			ItemId = FGameplayTag();
			if (Plan.SelectedQuickslot == Quickslot)
			{
				Plan.SelectedQuickslot = INDEX_NONE;
			}
		}
	}
}

void UPDInventoryComponent::PutAwayStaleQuickslotItem()
{
	UPDHeldItemComponent* Hand = FindBodyHand();
	APDWorldItemActor* Held = Hand ? Hand->GetHeldItem() : nullptr;
	if (!HasServerAuthority() || !Held || !Held->IsQuickslotItemOf(this) || Held->IsActorBeingDestroyed())
	{
		return;
	}

	if (Held->GetItemInstance().ItemId != GetQuickslotItemId(State.SelectedQuickslot))
	{
		Hand->DestroyHeldItem();
	}
}

void UPDInventoryComponent::CommitContainer(FPDItemContainer&& NewContainer)
{
	FPDInventoryReplicatedState Plan = State;
	Plan.Container = MoveTemp(NewContainer);
	CommitState(MoveTemp(Plan));
}

EPDItemContainerResult UPDInventoryComponent::PlanTakeEquipmentToSlot(
	FPDItemContainer& From,
	int32 FromSlot,
	int32 EquipmentSlot,
	FPDInventoryReplicatedState& Plan,
	const UPDItemCatalog& Catalog,
	const bool bAllowSwap) const
{
	const FPDItemInstance* Incoming = From.FindBySlot(FromSlot);
	const int32 TargetSlot = EquipmentSlot != INDEX_NONE ? EquipmentSlot : (Incoming ? FindEquipmentSlotFor(*Incoming) : INDEX_NONE);
	if (!Incoming || !CanEquipToSlot(*Incoming, TargetSlot) || !Plan.Equipment.IsValidSlotIndex(TargetSlot) ||
		(!bAllowSwap && Plan.Equipment.FindBySlot(TargetSlot)))
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	// Only the final worn-storage layout is authoritative, including after backpack/vest replacement.
	FPDItemContainer UnboundedInventory;
	FString RestoreError;
	if (!UnboundedInventory.TryRestore(Plan.Container.GetEntries(), Catalog, RestoreError))
		return EPDItemContainerResult::InvalidRequest;
	Plan.Container = MoveTemp(UnboundedInventory);

	const bool bFromInventory = &From == &Plan.Container;
	FPDItemContainer Carried(1, FPDItemContainer::UnlimitedWeight);
	auto Result = FPDItemContainer::TryTransferToSlot(From, FromSlot, Carried, 0, Catalog);
	if (Result == EPDItemContainerResult::Success && Plan.Equipment.FindBySlot(TargetSlot))
	{
		Result = bFromInventory
			? FPDItemContainer::TryTransferToSlot(Plan.Equipment, TargetSlot, Plan.Container, FromSlot, Catalog)
			: FPDItemContainer::TryTransferAll(Plan.Equipment, TargetSlot, Plan.Container, Catalog);
	}
	if (Result == EPDItemContainerResult::Success)
		Result = FPDItemContainer::TryTransferToSlot(Carried, 0, Plan.Equipment, TargetSlot, Catalog);

	// 손이 비어 있으면 넣은 무기를 바로 든다. 장착과 같은 규칙이다.
	const UPDHeldItemComponent* Hand = FindBodyHand();
	if (Result == EPDItemContainerResult::Success && IsWeaponSlot(TargetSlot) && Plan.SelectedEquipmentSlot == INDEX_NONE &&
		Hand && !Hand->HasHeldItem() && !Hand->AreHandsBlocked())
	{
		Plan.SelectedEquipmentSlot = TargetSlot;
		Plan.SelectedQuickslot = INDEX_NONE;
	}
	return Result;
}

EPDItemContainerResult UPDInventoryComponent::PlanEquipmentCommand(
	const FPDInventoryCommand& Command,
	const UPDItemCatalog& Catalog,
	FPDInventoryReplicatedState& Plan) const
{
	// 손에 든 무기가 옮겨질 수 있으므로 지금 장전 탄부터 적어 둔다.
	RecordHeldWeaponAmmo(Plan, Catalog);
	if (Command.Type == EPDInventoryCommandType::Equip)
		return PlanTakeEquipmentToSlot(Plan.Container, Command.SourceSlot, Command.TargetSlot, Plan, Catalog, true);

	// Validate the final carried state, not an intermediate state during a backpack swap.
	FPDItemContainer UnboundedInventory;
	FString RestoreError;
	if (!UnboundedInventory.TryRestore(Plan.Container.GetEntries(), Catalog, RestoreError))
	{
		return EPDItemContainerResult::InvalidRequest;
	}
	Plan.Container = MoveTemp(UnboundedInventory);

	const int32 SourceSlot = Command.SourceSlot;
	const int32 TargetSlot = Command.TargetSlot;
	switch (Command.Type)
	{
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
			const FPDItemInstance* Moving = Plan.Equipment.FindBySlot(SourceSlot);
			const FPDItemInstance* Other = Plan.Equipment.FindBySlot(TargetSlot);
			if (SourceSlot == TargetSlot || !Moving || !CanEquipToSlot(*Moving, TargetSlot) ||
				(Other && !CanEquipToSlot(*Other, SourceSlot)))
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
			// Caller creates the world item only after final storage validation.
			return Result;
		}

	default:
		return EPDItemContainerResult::InvalidRequest;
	}
}

UPDHeldItemComponent* UPDInventoryComponent::FindBodyHand() const
{
	const APDCharacterBase* Body = GetCharacter();
	return Body ? Body->GetHeldItemComponent() : nullptr;
}

bool UPDInventoryComponent::IsHandHoldingOtherItem(const UPDHeldItemComponent& Hand) const
{
	const APDWorldItemActor* Held = Hand.GetHeldItem();
	return Held && !Held->IsEquippedBy(this) && !Held->IsQuickslotItemOf(this);
}

bool UPDInventoryComponent::IsHeldSelection(const APDWorldItemActor& Held) const
{
	if (Held.IsEquippedBy(this))
	{
		FPDItemInstance Selected;
		return GetEquippedItem(State.SelectedEquipmentSlot, Selected) &&
			Held.GetItemInstance().InstanceId == Selected.InstanceId;
	}

	return Held.IsQuickslotItemOf(this) &&
		State.SelectedEquipmentSlot == INDEX_NONE &&
		Held.GetItemInstance().ItemId == GetQuickslotItemId(State.SelectedQuickslot);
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
		Plan.Equipment.TrySetLoadedAmmo(
			HeldInstance.InstanceId,
			HeldInstance.LoadedAmmo,
			HeldInstance.LoadedAmmoItemId,
			Catalog);
	}
}

int32 UPDInventoryComponent::DropOnGround(FGameplayTag ItemId, int32 Quantity, const UPDItemCatalog& Catalog)
{
	const UPDHeldItemComponent* Hand = FindBodyHand();
	const UPDItemDefinition* Definition = Catalog.FindDefinition(ItemId);
	if (!Hand || !Definition)
	{
		return Quantity;
	}

	int32 Remaining = Quantity;
	while (Remaining > 0)
	{
		const int32 StackQuantity = FMath::Min(Remaining, Definition->MaxStackSize);
		if (!APDWorldItemActor::SpawnFromInstance(
			GetWorld(),
			GetWorldItemClass(),
			Definition,
			FPDItemInstance::MakeNew(ItemId, StackQuantity),
			Hand->MakeDropTransform()))
		{
			break;
		}
		Remaining -= StackQuantity;
	}
	return Remaining;
}

void UPDInventoryComponent::SyncHandWithSelection()
{
	UPDHeldItemComponent* Hand = FindBodyHand();
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Hand || !Catalog || IsHandHoldingOtherItem(*Hand))
	{
		return;
	}

	if (APDWorldItemActor* Held = Hand->GetHeldItem())
	{
		if (IsHeldSelection(*Held))
		{
			return;
		}

		// 선택에서 벗어난 장착 무기나 퀵슬롯 아이템을 넣는다. 장착 무기는 손을 떠나면서
		// 장전 탄을 장착칸에 적는다.
		Hand->DestroyHeldItem();
	}

	// 넣는 동안 상태가 다시 반영됐을 수 있으므로 선택을 다시 읽는다.
	FPDItemInstance Selected;
	const bool bWeapon = GetEquippedItem(State.SelectedEquipmentSlot, Selected);
	if (!bWeapon)
	{
		const FGameplayTag QuickslotItemId = GetQuickslotItemId(State.SelectedQuickslot);
		if (!QuickslotItemId.IsValid())
		{
			return;
		}

		// 퀵슬롯 아이템은 인벤토리에 그대로 두고, 손에는 보여 주기용으로 하나를 만든다.
		Selected = FPDItemInstance::MakeNew(QuickslotItemId, 1);
	}

	const AActor* Body = Hand->GetOwner();
	APDWorldItemActor* Spawned = APDWorldItemActor::SpawnFromInstance(
		GetWorld(),
		GetWorldItemClass(),
		Catalog->FindDefinition(Selected.ItemId),
		Selected,
		Body ? Body->GetActorTransform() : FTransform::Identity);
	if (Spawned)
	{
		if (bWeapon) Spawned->SetEquippedInventory(this);
		else Spawned->SetQuickslotInventory(this);
	}
	if (Spawned && Hand->TryPickUp(Spawned))
	{
		return;
	}

	if (Spawned)
	{
		Spawned->Destroy();
	}

	// 손에 들지 못했다. 아이템은 장착칸·인벤토리에 그대로 두고 선택만 푼다.
	FPDInventoryReplicatedState Plan = State;
	Plan.SelectedEquipmentSlot = INDEX_NONE;
	Plan.SelectedQuickslot = INDEX_NONE;
	CommitState(MoveTemp(Plan));
}
