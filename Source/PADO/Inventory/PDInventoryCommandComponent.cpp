#include "PADO/Inventory/PDInventoryCommandComponent.h"

#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"

UPDInventoryCommandComponent::UPDInventoryCommandComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UPDInventoryCommandComponent* UPDInventoryCommandComponent::FindForPawn(const APawn* Pawn)
{
	const AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	return Controller ? Controller->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
}

int32 UPDInventoryCommandComponent::SubmitCommand(const FPDInventoryCommand& Command)
{
	const int32 RequestId = ++LastRequestId;
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		HandleCommand(RequestId, Command);
	}
	else
	{
		ServerSubmitCommand(RequestId, Command);
	}
	return RequestId;
}

UPDInventoryComponent* UPDInventoryCommandComponent::GetTargetInventory() const
{
	const AController* Controller = Cast<AController>(GetOwner());
	const APDPlayerState* PlayerState = Controller ? Controller->GetPlayerState<APDPlayerState>() : nullptr;
	return PlayerState ? PlayerState->GetInventoryComponent() : nullptr;
}

void UPDInventoryCommandComponent::ServerSubmitCommand_Implementation(
	int32 RequestId,
	const FPDInventoryCommand& Command)
{
	HandleCommand(RequestId, Command);
}

void UPDInventoryCommandComponent::ClientCommandCompleted_Implementation(
	const FPDInventoryCommandResult& Result)
{
	OnCommandCompleted.Broadcast(Result);
}

void UPDInventoryCommandComponent::SelectEquipmentSlot(int32 EquipmentSlot)
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		ServerSelectEquipmentSlot_Implementation(EquipmentSlot);
	}
	else
	{
		ServerSelectEquipmentSlot(EquipmentSlot);
	}
}

void UPDInventoryCommandComponent::ServerSelectEquipmentSlot_Implementation(int32 EquipmentSlot)
{
	if (UPDInventoryComponent* Inventory = GetTargetInventory())
	{
		Inventory->ServerSelectEquipmentSlot(EquipmentSlot);
	}
}

void UPDInventoryCommandComponent::SelectQuickslot(int32 Quickslot)
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		ServerSelectQuickslot_Implementation(Quickslot);
	}
	else
	{
		ServerSelectQuickslot(Quickslot);
	}
}

void UPDInventoryCommandComponent::ServerSelectQuickslot_Implementation(int32 Quickslot)
{
	if (UPDInventoryComponent* Inventory = GetTargetInventory())
	{
		Inventory->ServerSelectQuickslot(Quickslot);
	}
}

void UPDInventoryCommandComponent::NotifyInventoryOpened()
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		ServerNotifyInventoryOpened_Implementation();
	}
	else
	{
		ServerNotifyInventoryOpened();
	}
}

void UPDInventoryCommandComponent::ServerNotifyInventoryOpened_Implementation()
{
	const AController* Controller = Cast<AController>(GetOwner());
	if (APDCharacterBase* Body = Controller ? Cast<APDCharacterBase>(Controller->GetPawn()) : nullptr)
	{
		Body->CancelTimedActions();
	}
}

void UPDInventoryCommandComponent::NotifyPickupRejected(FGameplayTag ItemId, EPDItemContainerResult Reason)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	if (IsRequesterLocal())
	{
		OnPickupRejected.Broadcast(ItemId, Reason);
	}
	else
	{
		ClientPickupRejected(ItemId, Reason);
	}
}

void UPDInventoryCommandComponent::ClientPickupRejected_Implementation(
	FGameplayTag ItemId,
	EPDItemContainerResult Reason)
{
	OnPickupRejected.Broadcast(ItemId, Reason);
}

void UPDInventoryCommandComponent::HandleCommand(int32 RequestId, const FPDInventoryCommand& Command)
{
	FPDInventoryCommandResult Result;
	UPDInventoryComponent* Inventory = GetTargetInventory();
	if (!Inventory)
	{
		// PlayerState가 아직 연결되지 않았다. 접속 직후 짧게 생길 수 있다.
		Result.Status = EPDInventoryCommandStatus::NotReady;
	}
	else if (Command.Type != EPDInventoryCommandType::Move &&
		Command.Type != EPDInventoryCommandType::Swap &&
		Command.Type != EPDInventoryCommandType::Merge &&
		Command.Type != EPDInventoryCommandType::Split &&
		Command.Type != EPDInventoryCommandType::RegisterQuickslot &&
		Command.Type != EPDInventoryCommandType::UnregisterQuickslot &&
		!HasUsableBody())
	{
		// 버리기와 장착칸 조작은 손을 쓴다. 인벤토리 안의 정리와 퀵슬롯 등록만 몸 없이 할 수 있다.
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		Result.Revision = Inventory->GetRevision();
	}
	else
	{
		Result = Inventory->ServerExecuteCommand(
			Command,
			FPDInventoryDropHandler::CreateLambda([this, Inventory](const FPDItemInstance& Item)
			{
				return DropInFrontOfBody(Item, Inventory);
			}));
	}
	Result.RequestId = RequestId;

	if (IsRequesterLocal())
	{
		OnCommandCompleted.Broadcast(Result);
	}
	else
	{
		ClientCommandCompleted(Result);
	}
}

bool UPDInventoryCommandComponent::HasUsableBody() const
{
	const AController* Controller = Cast<AController>(GetOwner());
	const APDCharacterBase* Body = Controller ? Cast<APDCharacterBase>(Controller->GetPawn()) : nullptr;
	const UPDHeldItemComponent* HeldItems = Body ? Body->GetHeldItemComponent() : nullptr;
	return HeldItems && !HeldItems->AreHandsBlocked();
}

bool UPDInventoryCommandComponent::DropInFrontOfBody(
	const FPDItemInstance& Item,
	const UPDInventoryComponent* Inventory) const
{
	const AController* Controller = Cast<AController>(GetOwner());
	const APDCharacterBase* Body = Controller ? Cast<APDCharacterBase>(Controller->GetPawn()) : nullptr;
	const UPDHeldItemComponent* HeldItems = Body ? Body->GetHeldItemComponent() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	const UPDItemDefinition* Definition = Catalog ? Catalog->FindDefinition(Item.ItemId) : nullptr;
	if (!HeldItems || !Definition)
	{
		return false;
	}

	return APDWorldItemActor::SpawnFromInstance(
		GetWorld(),
		Inventory->GetWorldItemClass(),
		Definition,
		Item,
		HeldItems->MakeDropTransform()) != nullptr;
}

bool UPDInventoryCommandComponent::IsRequesterLocal() const
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetOwner());
	return PlayerController && PlayerController->IsLocalController();
}
