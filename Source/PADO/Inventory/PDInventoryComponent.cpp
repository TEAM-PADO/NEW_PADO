#include "PADO/Inventory/PDInventoryComponent.h"

#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"

UPDInventoryComponent::UPDInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = true;
	SetIsReplicatedByDefault(true);
}

void UPDInventoryComponent::InitializeComponent()
{
	Super::InitializeComponent();

	// 한도는 서버가 정하고 컨테이너와 함께 복제한다. 클라이언트는 받은 값을 쓴다.
	if (HasServerAuthority())
	{
		State.Container = FPDItemContainer(SlotCapacity, MaxWeight);
	}
}

void UPDInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 개인 물품은 본인만 본다. 동료의 가방 내용은 보내지 않는다.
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

	// 요청을 만들 때 본 원본이 그대로일 때만 처리한다. 그사이 내용이 바뀌었으면 다른 아이템을
	// 옮기지 않도록 거부하고, 클라이언트가 최신 상태로 다시 요청하게 한다.
	const FPDItemInstance* Source = State.Container.FindBySlot(Command.SourceSlot);
	const bool bSourceMatches = Source &&
		Source->InstanceId == Command.ExpectedSourceId &&
		Source->Quantity == Command.ExpectedSourceQuantity;

	const FPDItemInstance* Target = State.Container.FindBySlot(Command.TargetSlot);
	const bool bTargetMatches = Command.ExpectedTargetId.IsValid()
		? Target && Target->InstanceId == Command.ExpectedTargetId
		: Target == nullptr;

	const bool bUsesTarget = Command.Type == EPDInventoryCommandType::Move ||
		Command.Type == EPDInventoryCommandType::Swap ||
		Command.Type == EPDInventoryCommandType::Merge;
	if (!bSourceMatches || (bUsesTarget && !bTargetMatches))
	{
		Result.Status = EPDInventoryCommandStatus::Stale;
		return Result;
	}

	FPDItemContainer Plan = State.Container;
	EPDItemContainerResult ContainerResult = EPDItemContainerResult::InvalidRequest;
	switch (Command.Type)
	{
	case EPDInventoryCommandType::Move:
		ContainerResult = Plan.TryMove(Command.SourceSlot, Command.TargetSlot);
		break;

	case EPDInventoryCommandType::Swap:
		ContainerResult = Plan.TrySwap(Command.SourceSlot, Command.TargetSlot);
		break;

	case EPDInventoryCommandType::Merge:
		{
			int32 MovedQuantity = 0;
			ContainerResult = Plan.TryMerge(Command.SourceSlot, Command.TargetSlot, *Catalog, MovedQuantity);
			break;
		}

	case EPDInventoryCommandType::Split:
		{
			int32 NewSlot = INDEX_NONE;
			ContainerResult = Plan.TrySplit(Command.SourceSlot, Command.Quantity, *Catalog, NewSlot);
			break;
		}

	case EPDInventoryCommandType::Drop:
		{
			if (!DropHandler.IsBound())
			{
				Result.Status = EPDInventoryCommandStatus::NotAllowed;
				return Result;
			}

			// 꺼내기를 사본에서 먼저 확인하고, 바닥 아이템이 생긴 뒤에만 반영한다.
			// 생성에 실패하면 꺼낸 아이템이 사라지지 않도록 인벤토리를 그대로 둔다.
			FPDItemInstance Removed;
			ContainerResult = Plan.TryRemove(Command.SourceSlot, Command.Quantity, Removed);
			if (ContainerResult == EPDItemContainerResult::Success && !DropHandler.Execute(Removed))
			{
				Result.Status = EPDInventoryCommandStatus::DropFailed;
				return Result;
			}
			break;
		}
	}

	Result.ContainerResult = ContainerResult;
	if (ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = EPDInventoryCommandStatus::Rejected;
		return Result;
	}

	CommitContainer(MoveTemp(Plan));
	Result.Status = EPDInventoryCommandStatus::Applied;
	Result.Revision = State.Revision;
	return Result;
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

void UPDInventoryComponent::CommitContainer(FPDItemContainer&& NewContainer)
{
	State.Container = MoveTemp(NewContainer);
	++State.Revision;
	OnInventoryChanged.Broadcast();
}
