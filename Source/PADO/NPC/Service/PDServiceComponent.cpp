// Copyright PADO. All Rights Reserved.
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDQuestEvaluation.h"

#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Net/UnrealNetwork.h"
#include "NPC/PDServiceNPC.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"

namespace PDServiceServer
{
	constexpr int32 MaxSourceSlots = 256;

	FPDServiceResult Reject(const FPDServiceRequest& Request, EPDServiceResultCode Code, const TCHAR* Error)
	{
		FPDServiceResult Result;
		Result.RequestId = Request.RequestId;
		Result.Service = Request.Service;
		Result.Code = Code;
		Result.Error = Error;
		return Result;
	}
}

DEFINE_LOG_CATEGORY_STATIC(LogPDService, Log, All);

UPDServiceComponent::UPDServiceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

bool UPDServiceComponent::SendServiceRequest(const FPDServiceRequest& Request)
{
	const APDPlayerController* Controller = Cast<APDPlayerController>(GetOwner());
	if (!Controller || !Controller->IsLocalController())
	{
		return false;
	}
	if (Controller->HasAuthority())
	{
		ClientServiceResult(HandleRequest(Request));
	}
	else if (Controller->GetNetConnection())
	{
		ServerServiceRequest(Request);
	}
	else
	{
		return false;
	}
	return true;
}

void UPDServiceComponent::ServerServiceRequest_Implementation(const FPDServiceRequest& Request)
{
	const FPDServiceResult Result = HandleRequest(Request);
	UE_LOG(LogPDService, Log, TEXT("Server result #%lld %s: %s"), Result.RequestId, *UEnum::GetValueAsString(Result.Code), *Result.Error);
	ClientServiceResult(Result);
}

void UPDServiceComponent::ClientServiceResult_Implementation(const FPDServiceResult& Result)
{
	const bool bDelivered = UPDServiceRequestSubsystem::NotifyResultFor(Cast<APDPlayerController>(GetOwner()), Result);
	UE_LOG(LogPDService, Log, TEXT("Client result #%lld %s delivered=%d"), Result.RequestId, *UEnum::GetValueAsString(Result.Code), bDelivered);
}

void UPDServiceComponent::ClientServiceSaveState_Implementation(const FPDServiceSaveNotification& Notification)
{
	const bool bDelivered = UPDServiceRequestSubsystem::NotifySaveStateFor(Cast<APDPlayerController>(GetOwner()), Notification);
	UE_LOG(LogPDService, Log, TEXT("Client save state #%lld %s attempt %lld delivered=%d"), Notification.Receipt.NpcRequestId,
		*UEnum::GetValueAsString(Notification.State), Notification.SaveRequestId, bDelivered);
}

FPDServiceResult UPDServiceComponent::HandleRequest(const FPDServiceRequest& Request)
{
	using namespace PDServiceServer;
	if (!GetOwner() || !GetOwner()->HasAuthority() || Request.RequestId <= 0)
	{
		return Reject(Request, EPDServiceResultCode::InvalidRequest, TEXT("Invalid authority or request ID"));
	}
	if (bExecuting) return Reject(Request, EPDServiceResultCode::InvalidRequest, TEXT("Reentrant service request"));
	TGuardValue<bool> ExecutionGuard(bExecuting, true);
	if (const FPDServiceResult* Previous = RecentResults.FindByPredicate([&Request](const FPDServiceResult& Result)
		{ return Result.RequestId == Request.RequestId; }))
	{
		return *Previous;
	}
	if (Request.RequestId <= HighestRequestId)
	{
		// Duplicate alone is presented as success by the existing UI. An expired result is unknown, not success.
		return Reject(Request, EPDServiceResultCode::InvalidRequest, TEXT("Result expired; request was not re-executed"));
	}
	PendingCommit.Reset();
	const FPDServiceResult Result = ValidateAndPlan(Request);
	HighestRequestId = Request.RequestId;
	if (RecentResults.Num() == ResultCacheCapacity)
	{
		RecentResults.RemoveAt(0);
	}
	RecentResults.Add(Result);
	if (PendingCommit.IsSet())
	{
		// After caching so a replay sees the result; the execution guard still blocks re-entrant requests from subscribers.
		const FPDServiceCommittedSnapshot Committed = MoveTemp(PendingCommit.GetValue());
		PendingCommit.Reset();
		if (Result.IsSuccess()) OnProgressCommitted.Broadcast(Committed);
	}
	return Result;
}

bool UPDServiceComponent::SupportsRequest(const FPDServiceRequest& Request, const FPDNPCData& Data)
{
	switch (Request.Service)
	{
	case EPDServiceType::Buy: return Data.Services.Contains(EPDNPCService::Buy);
	case EPDServiceType::Sell: return Data.Services.Contains(EPDNPCService::Sell);
	case EPDServiceType::Craft: return Data.Services.Contains(EPDNPCService::Craft);
	case EPDServiceType::CoreCraft: return Data.Services.Contains(EPDNPCService::CoreCraft);
	case EPDServiceType::ResearchUpgrade: return Data.Services.Contains(EPDNPCService::Research);
	case EPDServiceType::QuestAccept:
	case EPDServiceType::QuestSubmit: return !Data.Quests.IsEmpty();
	default: return false;
	}
}

const APDServiceNPC* UPDServiceComponent::FindInventorySaleVendor() const
{
	static const FName SupplierId(TEXT("NPC_Supplier"));
	const auto* Controller = Cast<APDPlayerController>(GetOwner());
	const auto* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	const auto* NPC = Commands ? Commands->FindStationMenuService(SupplierId) : nullptr;
	const auto* Data = NPC ? NPC->GetData() : nullptr;
	return Data && Data->Services.Contains(EPDNPCService::Sell) ? NPC : nullptr;
}

FPDServiceResult UPDServiceComponent::ValidateAndPlan(const FPDServiceRequest& Request)
{
	using namespace PDServiceServer;
	const bool bProgress = Request.Service == EPDServiceType::QuestAccept || Request.Service == EPDServiceType::QuestSubmit || Request.Service == EPDServiceType::ResearchUpgrade;
	if (Request.Quantity <= 0 || Request.ViewRevision < 0 || Request.NpcId.IsNone()
		|| (bProgress ? Request.DefinitionId.IsNone() : !Request.TargetId.IsValid()) || Request.SourceSlots.Num() > MaxSourceSlots
		|| Request.Service <= EPDServiceType::None || Request.Service >= EPDServiceType::SaveRetry
		|| (Request.Service != EPDServiceType::Sell && !Request.SourceSlots.IsEmpty())
		|| (Request.Service == EPDServiceType::Sell && Request.SourceSlots.IsEmpty())
		|| (Request.bInventorySale && (Request.Service != EPDServiceType::Sell || Request.SourceSlots.Num() != 1
			|| Request.SourceSlots[0].Quantity != Request.Quantity))
		|| ((Request.Service == EPDServiceType::QuestAccept || Request.Service == EPDServiceType::QuestSubmit
			|| Request.Service == EPDServiceType::ResearchUpgrade) && Request.Quantity != 1))
	{
		return Reject(Request, EPDServiceResultCode::InvalidRequest, TEXT("Invalid or unsupported request shape"));
	}
	for (const FPDServiceSlot& Slot : Request.SourceSlots)
	{
		if (Slot.SlotIndex < 0)
		{
			return Reject(Request, EPDServiceResultCode::InvalidRequest, TEXT("Invalid source slot"));
		}
	}
	const APDPlayerController* Controller = Cast<APDPlayerController>(GetOwner());
	const auto* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	const auto* NPC = Request.bInventorySale ? FindInventorySaleVendor()
		: Commands ? Cast<APDServiceNPC>(Commands->GetOpenedService()) : nullptr;
	const auto Availability = GetServiceAvailability(Request.NpcId, NPC);
	if (Availability != EPDQuestBlockReason::None)
	{
		auto Result=Reject(Request, PDQuestEvaluation::ResultCode(Availability), PDQuestEvaluation::Diagnostic(Availability));
		if(Request.Service==EPDServiceType::QuestSubmit)Result.QuestBlockReason=Availability;
		return Result;
	}
	const FPDNPCData* Data = NPC->GetData();
	if (!Data || !SupportsRequest(Request, *Data))
	{
		return Reject(Request, EPDServiceResultCode::InvalidRequest, TEXT("NPC does not offer this service"));
	}
	return bProgress ? ExecuteProgress(Request, *NPC) : ExecuteEconomy(Request, *NPC);
}

void UPDServiceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UPDServiceComponent, RuntimeState, COND_OwnerOnly);
}

void UPDServiceComponent::OnRep_RuntimeState()
{
	OnRuntimeChanged.Broadcast();
}

const UDataTable* UPDServiceComponent::GetServiceItems() const
{
	return ServiceItems.LoadSynchronous();
}

#if !UE_BUILD_SHIPPING
bool UPDServiceComponent::SetDebugRuntimeState(int64 Money, FGameplayTag UnlockItem)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bExecuting || Money < 0 || RuntimeState.Revision == MAX_int64) return false;
	RuntimeState.Money = Money;
	if (UnlockItem.IsValid()) RuntimeState.UnlockedItems.AddTag(UnlockItem);
	++RuntimeState.Revision;
	OnRuntimeChanged.Broadcast();
	return true;
}
#endif
