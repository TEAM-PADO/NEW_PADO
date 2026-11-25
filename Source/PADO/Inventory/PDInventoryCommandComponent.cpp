#include "PADO/Inventory/PDInventoryCommandComponent.h"

#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "PADO/Core/Station/Struct/PDStationParticipant.h"
#include "PADO/Core/Station/Struct/PDStationSnapshot.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Inventory/Stash/PDStashAccessComponent.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "NPC/PDServiceNPC.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"

namespace PDInventoryCommand
{
	/** 열기보다 닫기를 먼저 보냈을 때 늦게 온 "창고 열림"을 무시하는 시간이다. 왕복 지연보다 넉넉하게 둔다. */
	constexpr double LateStashOpenIgnoreSeconds = 1.5;
}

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

void UPDInventoryCommandComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 무엇을 열었는지는 그 플레이어만 알면 된다.
	DOREPLIFETIME_CONDITION(UPDInventoryCommandComponent, OpenedContainer, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UPDInventoryCommandComponent, OpenedStashAccess, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UPDInventoryCommandComponent, OpenedService, COND_OwnerOnly);
}

void UPDInventoryCommandComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseContainerAuthority();
	Super::EndPlay(EndPlayReason);
}

bool UPDInventoryCommandComponent::ServerOpenContainer(UPDLootContainerComponent* Container)
{
	const AActor* Owner = GetOwner();
	APDCharacterBase* Body = GetBody();
	APlayerState* Viewer = GetViewer();
	if (!Owner || !Owner->HasAuthority() || !Container || !Body || !Viewer || !CanAccessContainer(*Container))
	{
		return false;
	}

	if (OpenedContainer != Container)
	{
		CloseContainerAuthority(false);
	}

	// 컨테이너를 여는 것은 화면을 여는 것이다. 진행 중인 시간 행동은 끝난다.
	Body->CancelTimedActions();
	SetOpenedContainer(Container);
	Container->ServerBeginViewing(Viewer);
	StartAccessCheck();
	return true;
}

bool UPDInventoryCommandComponent::ServerOpenStash(UPDStashAccessComponent* Access)
{
	const AActor* Owner = GetOwner();
	APDCharacterBase* Body = GetBody();
	if (!Owner || !Owner->HasAuthority() || !Access || !Body || !GetTargetInventory() || !CanAccessStash(*Access))
	{
		return false;
	}

	if (OpenedStashAccess != Access)
	{
		CloseContainerAuthority(false);
	}

	// 창고를 여는 것도 화면을 여는 것이다. 진행 중인 시간 행동은 끝난다.
	Body->CancelTimedActions();
	SetOpenedStashAccess(Access);
	StartAccessCheck();
	return true;
}

void UPDInventoryCommandComponent::StartAccessCheck()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			ContainerCheckTimerHandle,
			this,
			&UPDInventoryCommandComponent::CheckOpenedContainer,
			0.25f,
			true);
	}
}

void UPDInventoryCommandComponent::CloseContainer()
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		CloseContainerAuthority();
	}
	else if (OpenedContainer || OpenedStashAccess || OpenedService || bInventoryStashRequested)
	{
		if (bInventoryStashRequested && !OpenedStashAccess)
		{
			IgnoreLateStashOpenUntil = FPlatformTime::Seconds() + PDInventoryCommand::LateStashOpenIgnoreSeconds;
		}
		bInventoryStashRequested = false;
		ServerCloseContainer();
	}
}

void UPDInventoryCommandComponent::ServerCloseContainer_Implementation()
{
	CloseContainerAuthority();
}

void UPDInventoryCommandComponent::CloseInventoryStorage()
{
	if (bInventoryStashRequested && !OpenedStashAccess)
		IgnoreLateStashOpenUntil = FPlatformTime::Seconds() + PDInventoryCommand::LateStashOpenIgnoreSeconds;
	bInventoryStashRequested = false;
	if (!GetOwner()) return;
	if (GetOwner()->HasAuthority()) ServerCloseInventoryStorage_Implementation();
	else ServerCloseInventoryStorage(); // Also orders a close after a pending open RPC.
}

void UPDInventoryCommandComponent::ServerCloseInventoryStorage_Implementation()
{
	CloseContainerAuthority(false);
	if (OpenedService) StartAccessCheck();
}

void UPDInventoryCommandComponent::CloseService(const AActor* ExpectedService)
{
	if (!ExpectedService || !GetOwner()) return;
	if (GetOwner()->HasAuthority())
	{
		if (OpenedService == ExpectedService) CloseContainerAuthority();
	}
	else ServerCloseService(const_cast<AActor*>(ExpectedService));
}

void UPDInventoryCommandComponent::ServerCloseService_Implementation(AActor* ExpectedService)
{
	if (ExpectedService && OpenedService == ExpectedService) CloseContainerAuthority();
}

void UPDInventoryCommandComponent::RequestOpenInventoryStash()
{
	const AActor* Owner = GetOwner();
	if (Owner && Owner->HasAuthority())
	{
		ServerOpenInventoryStash_Implementation();
		return;
	}
	bInventoryStashRequested = true;
	ServerOpenInventoryStash();
}

void UPDInventoryCommandComponent::ServerOpenInventoryStash_Implementation()
{
	// 클라이언트가 고른 대상을 받지 않는다. 서버가 이 월드에서 그 설정의 창고를 직접 찾는다.
	if (UPDStashAccessComponent* Access = UPDStashAccessComponent::FindInventoryStash(GetWorld()))
	{
		ServerOpenStash(Access);
	}
}

void UPDInventoryCommandComponent::RequestOpenStationTrash()
{
	if (GetOwner() && GetOwner()->HasAuthority()) ServerOpenStationTrash_Implementation();
	else ServerOpenStationTrash();
}

void UPDInventoryCommandComponent::ServerOpenStationTrash_Implementation()
{
	const UWorld* World = GetWorld();
	if (const APDStationGameState* Station = World ? World->GetGameState<APDStationGameState>() : nullptr)
	{
		ServerOpenContainer(Station->GetStationTrash());
	}
}

void UPDInventoryCommandComponent::CloseContainerAuthority(const bool bCloseService)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ContainerCheckTimerHandle);
	}

	if (OpenedContainer)
	{
		OpenedContainer->ServerEndViewing(GetViewer());
		SetOpenedContainer(nullptr);
	}
	SetOpenedStashAccess(nullptr);
	if (bCloseService) SetOpenedService(nullptr);
}

bool UPDInventoryCommandComponent::ServerOpenService(AActor* ServiceActor)
{
	const AActor* Owner = GetOwner();
	APDCharacterBase* Body = GetBody();
	if (!Owner || !Owner->HasAuthority() || !IsValid(ServiceActor) || !Body || !CanAccessService(*ServiceActor))
	{
		return false;
	}
	if (OpenedService != ServiceActor)
	{
		// Publish only the replacement endpoint, keeping the station UI on screen.
		CloseContainerAuthority(false);
	}
	// NPC 창을 여는 것도 화면을 여는 것이다. 진행 중인 시간 행동은 끝난다.
	Body->CancelTimedActions();
	SetOpenedService(ServiceActor);
	StartAccessCheck();
	return true;
}

void UPDInventoryCommandComponent::RequestOpenStationService(const FName NpcId)
{
	if (NpcId.IsNone()) return;
	if (GetOwner() && GetOwner()->HasAuthority()) ServerOpenStationService_Implementation(NpcId);
	else ServerOpenStationService(NpcId);
}

void UPDInventoryCommandComponent::ServerOpenStationService_Implementation(const FName NpcId)
{
	if (auto* Target = FindStationMenuService(NpcId)) ServerOpenService(Target);
}

APDServiceNPC* UPDInventoryCommandComponent::FindStationMenuService(const FName NpcId) const
{
	auto* World = GetWorld();
	if (NpcId.IsNone() || !World || !World->GetGameState<APDStationGameState>()) return nullptr;
	APDServiceNPC* Target = nullptr;
	for (TActorIterator<APDServiceNPC> It(World); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("PD.Station.MenuService")) || It->GetDataHandle().RowName != NpcId) continue;
		// Ambiguous authoring fails closed rather than selecting an arbitrary vendor.
		if (Target) return nullptr;
		Target = *It;
	}
	return Target && CanAccessService(*Target) ? Target : nullptr;
}

UPDStashAccessComponent* UPDInventoryCommandComponent::FindServiceStash() const
{
	return IsValid(OpenedService) && CanAccessService(*OpenedService) ? UPDStashAccessComponent::FindInventoryStash(GetWorld()) : nullptr;
}

bool UPDInventoryCommandComponent::CanAccessService(const AActor& ServiceActor) const
{
	if (ServiceActor.ActorHasTag(TEXT("PD.Station.MenuService")))
	{
		const UWorld* World = GetWorld();
		const auto* Station = World ? World->GetGameState<APDStationGameState>() : nullptr;
		const auto* Controller = Cast<AController>(GetOwner());
		const auto* NPC = Cast<APDServiceNPC>(&ServiceActor);
		if (!Station || !Controller || !Controller->PlayerState || !NPC || !NPC->GetData() || ServiceActor.GetWorld() != World || !HasUsableBody()) return false;
		const FPDStationSnapshot& Snapshot = Station->GetStationSnapshot();
		const auto* Member = Snapshot.Participants.FindByPredicate([Controller](const auto& Entry) { return Entry.PlayerState == Controller->PlayerState; });
		return Snapshot.Phase == EPDStationPhase::StationOpen && Member && !Member->bLeaving;
	}
	// 출격 준비 중에도 NPC 대화 창은 연다. 서비스 요청은 서버가 ReadyLocked로 거절하고, 창고는 CanAccessStash가 막는다.
	return CanReach(&ServiceActor, ServiceActor.GetActorLocation(), OpenedService == &ServiceActor);
}

void UPDInventoryCommandComponent::SetOpenedService(AActor* ServiceActor)
{
	if (OpenedService == ServiceActor)
	{
		return;
	}
	OpenedService = ServiceActor;
	OnOpenedServiceChanged.Broadcast();
}

void UPDInventoryCommandComponent::OnRep_OpenedService()
{
	OnOpenedServiceChanged.Broadcast();
}

bool UPDInventoryCommandComponent::IsReadyInStation(const FPDStationSnapshot& Snapshot, const APlayerState* PlayerState)
{
	const FPDStationParticipant* Participant = PlayerState
		? Snapshot.Participants.FindByPredicate([PlayerState](const FPDStationParticipant& Entry) { return Entry.PlayerState == PlayerState; })
		: nullptr;
	return Participant && Participant->bReady;
}

bool UPDInventoryCommandComponent::IsStationServiceLocked() const
{
	// 정거장이 아니면(거점·레이드) 준비 잠금이 없다.
	const UWorld* World = GetWorld();
	const APDStationGameState* Station = World ? World->GetGameState<APDStationGameState>() : nullptr;
	const AController* Controller = Cast<AController>(GetOwner());
	return Station && Controller && IsReadyInStation(Station->GetStationSnapshot(), Controller->PlayerState);
}

void UPDInventoryCommandComponent::SetOpenedContainer(UPDLootContainerComponent* Container)
{
	if (OpenedContainer == Container)
	{
		return;
	}

	OpenedContainer = Container;

	// 서버에는 복제 알림이 오지 않는다. 리슨 호스트의 화면도 같은 알림을 받게 한다.
	OnOpenedContainerChanged.Broadcast();
}

void UPDInventoryCommandComponent::SetOpenedStashAccess(UPDStashAccessComponent* Access)
{
	if (OpenedStashAccess == Access)
	{
		return;
	}

	OpenedStashAccess = Access;
	OnOpenedContainerChanged.Broadcast();
}

void UPDInventoryCommandComponent::OnRep_OpenedContainer()
{
	// 이미 닫은 인벤토리의 창고 열기 결과가 늦게 와도 화면을 다시 열지 않는다. 곧 닫힘 결과가 뒤따른다.
	if (OpenedStashAccess && !OpenedContainer && FPlatformTime::Seconds() < IgnoreLateStashOpenUntil)
	{
		return;
	}
	OnOpenedContainerChanged.Broadcast();
}

void UPDInventoryCommandComponent::CheckOpenedContainer()
{
	const bool bContainerUsable = OpenedContainer && IsValid(OpenedContainer->GetOwner()) && CanAccessContainer(*OpenedContainer);
	const bool bStashUsable = OpenedStashAccess && IsValid(OpenedStashAccess->GetOwner()) && CanAccessStash(*OpenedStashAccess);
	const bool bServiceUsable = IsValid(OpenedService) && CanAccessService(*OpenedService);
	if (!HasUsableBody()) { CloseContainerAuthority(); return; }
	if ((OpenedContainer && !bContainerUsable) || (OpenedStashAccess && !bStashUsable)) CloseContainerAuthority(false);
	if (OpenedService && !bServiceUsable) SetOpenedService(nullptr);
	if (OpenedContainer || OpenedStashAccess || OpenedService) StartAccessCheck();
	else if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(ContainerCheckTimerHandle);
}

bool UPDInventoryCommandComponent::CanAccessContainer(const UPDLootContainerComponent& Container) const
{
	const UWorld* World = GetWorld();
	if (const APDStationGameState* Station = World ? World->GetGameState<APDStationGameState>() : nullptr;
		Station && Station->GetStationTrash() == &Container)
	{
		const APDCharacterBase* Body = GetBody();
		return Body && Body->IsAlive() && HasUsableBody() && Station->CanExchangeItems(GetViewer());
	}

	// 시체는 래그돌이 굴러간 자리를 겨눈다.
	return CanReach(Container.GetOwner(), Container.GetAccessLocation(), OpenedContainer == &Container);
}

bool UPDInventoryCommandComponent::CanAccessStash(const UPDStashAccessComponent& Access) const
{
	const UWorld* World = GetWorld();
	if (!World || Access.GetWorld() != World || World->GetGameState<APDRaidGameState>()) return false;
	if (const APDStationGameState* Station = World->GetGameState<APDStationGameState>())
	{
		const AController* Controller = Cast<AController>(GetOwner());
		if (!Controller || !Station->CanExchangeItems(Controller->PlayerState)) return false;
	}
	// 정거장에서 출격 준비를 마쳤으면 창고를 쓸 수 없다. 열려 있었으면 다음 검사에서 닫힌다.
	if (IsStationServiceLocked())
	{
		return false;
	}
	if (Access.IsOpenWithInventory())
	{
		// 거점·정거장의 창고는 인벤토리와 함께 맵 어디서나 연다. 살아 있고 손을 쓸 수 있으면 된다.
		const APDCharacterBase* Body = GetBody();
		return Body && Body->IsAlive() && IsValid(Access.GetOwner()) && HasUsableBody();
	}
	return CanReach(Access.GetOwner(), Access.GetAccessLocation(), OpenedStashAccess == &Access);
}

bool UPDInventoryCommandComponent::CanReach(const AActor* Target, const FVector& AccessLocation, const bool bAlreadyOpen) const
{
	const APDCharacterBase* Body = GetBody();
	const UPDInteractionComponent* Interaction = Body ? Body->GetInteractionComponent() : nullptr;
	const UWorld* World = GetWorld();
	if (!Body || !Body->IsAlive() || !IsValid(Target) || !Interaction || !World)
	{
		return false;
	}

	// 열 때는 상호작용 거리 안이다. 연 뒤에는 조금 물러나도 되게 여유를 둔다.
	const float Reach = Interaction->GetInteractionReach() + (bAlreadyOpen ? ContainerAccessSlack : 0.0f);
	if (Interaction->GetDistanceToTarget(Target) > Reach)
	{
		return false;
	}

	// 벽 너머의 대상은 쓸 수 없다.
	FCollisionQueryParams SightParams(TEXT("PDContainerSight"), false, Body);
	SightParams.AddIgnoredActor(Target);
	return !World->LineTraceTestByChannel(
		Body->GetPawnViewLocation(),
		AccessLocation,
		ECC_Visibility,
		SightParams);
}

APDCharacterBase* UPDInventoryCommandComponent::GetBody() const
{
	const AController* Controller = Cast<AController>(GetOwner());
	return Controller ? Cast<APDCharacterBase>(Controller->GetPawn()) : nullptr;
}

APlayerState* UPDInventoryCommandComponent::GetViewer() const
{
	const AController* Controller = Cast<AController>(GetOwner());
	return Controller ? Controller->PlayerState.Get() : nullptr;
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
	else if (Command.Type == EPDInventoryCommandType::TransferSafePocket)
	{
		const bool bStash = Command.SourceLocation == EPDInventoryLocation::Stash || Command.TargetLocation == EPDInventoryLocation::Stash;
		const bool bLoot = Command.SourceLocation == EPDInventoryLocation::LootContainer || Command.TargetLocation == EPDInventoryLocation::LootContainer;
		const UPDStashAccessComponent* Access = OpenedStashAccess ? OpenedStashAccess.Get() : FindServiceStash();
		if (HasUsableBody() && (!bStash || (Access && CanAccessStash(*Access))) &&
			(!bLoot || (OpenedContainer && CanAccessContainer(*OpenedContainer))))
		{
			Result = Inventory->ServerExecuteSafePocketCommand(Command, bLoot ? OpenedContainer.Get() : nullptr);
		}
		else
		{
			Result.Status = EPDInventoryCommandStatus::NotAllowed;
			Result.Revision = Inventory->GetRevision();
		}
	}
	else if (UPDInventoryComponent::IsStashCommand(Command.Type))
	{
		// 창고는 창고지기로 열어 둔 동안만 주고받는다. 손을 쓴다.
		// NPC 창을 쓰는 동안에는 그 맵의 인벤토리 창고(정거장·거점)도 쓴다. 창고 세션은 열지 않는다(인벤토리 창이 뜨지 않게).
		const UPDStashAccessComponent* StashAccess = OpenedStashAccess ? OpenedStashAccess.Get() : FindServiceStash();
		if (StashAccess && HasUsableBody() && CanAccessStash(*StashAccess)
			&& (Command.Type != EPDInventoryCommandType::StoreAllInStash || OpenedStashAccess))
		{
			Result = Inventory->ServerExecuteStashCommand(Command, FPDInventoryDropHandler::CreateLambda(
				[this, Inventory](const FPDItemInstance& Item)
				{
					return DropInFrontOfBody(Item, Inventory);
				}));
		}
		else
		{
			Result.Status = EPDInventoryCommandStatus::NotAllowed;
			Result.Revision = Inventory->GetRevision();
		}
	}
	else if (UPDInventoryComponent::IsContainerCommand(Command.Type))
	{
		// 컨테이너와 주고받는 것은 이 플레이어가 지금 열어 둔 컨테이너만 된다. 손을 쓴다.
		if (OpenedContainer && HasUsableBody() && CanAccessContainer(*OpenedContainer))
		{
			Result = Inventory->ServerExecuteContainerCommand(Command, *OpenedContainer);
		}
		else
		{
			Result.Status = EPDInventoryCommandStatus::NotAllowed;
			Result.Revision = Inventory->GetRevision();
		}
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
		// Inventory owns the station transaction; the callback is only used outside the station.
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
