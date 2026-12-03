#include "Inventory/Loot/PDStartingSupplyBoxActor.h"

#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Loot/PDStartingSupplyDefinition.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDStartingSupply, Log, All);

APDStartingSupplyBoxActor::APDStartingSupplyBoxActor()
{
	LootContainer->SetRollLootAtBeginPlay(false);
	LootContainer->SetRevealSecondsPerItem(0.0f);
	LootContainer->SetDisplayName(NSLOCTEXT("PADO", "StartingSupply.ContainerName", "출격 보급 상자"));
}

void APDStartingSupplyBoxActor::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority()) return;
	APDRaidGameState* State = GetWorld()->GetGameState<APDRaidGameState>();
	if (State)
	{
		BoundRaidState = State;
		State->OnRaidStarted().AddUObject(this, &ThisClass::HandleRaidStarted);
		FGuid RaidId;
		int32 Count = 0;
		if (State->TryGetRaidStartInfo(RaidId, Count)) HandleRaidStarted(RaidId, Count);
	}
#if WITH_EDITOR
	else if (GetWorld()->WorldType == EWorldType::PIE && PreviewPlayerCount >= 1 && PreviewPlayerCount <= 4)
	{
		InitializeForRaid(FGuid::NewGuid(), PreviewPlayerCount);
	}
#endif
}

void APDStartingSupplyBoxActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APDRaidGameState* State = BoundRaidState.Get()) State->OnRaidStarted().RemoveAll(this);
	BoundRaidState.Reset();
	Super::EndPlay(EndPlayReason);
}

void APDStartingSupplyBoxActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDStartingSupplyBoxActor, InitializedPlayerCount);
	DOREPLIFETIME(APDStartingSupplyBoxActor, InitializedRaidId);
}

bool APDStartingSupplyBoxActor::InitializeForRaid(const FGuid& RaidId, const int32 StartingPlayerCount)
{
	if (!HasAuthority() || !RaidId.IsValid() || StartingPlayerCount < 1 || StartingPlayerCount > 4
		|| InitializedPlayerCount != 0 || !SupplyDefinition || !LootContainer || !LootContainer->GetContainer().IsEmpty()) return false;
	if (const APDRaidGameState* State = GetWorld()->GetGameState<APDRaidGameState>())
	{
		FGuid ConfirmedId;
		int32 ConfirmedCount = 0;
		if (!State->TryGetRaidStartInfo(ConfirmedId, ConfirmedCount) || ConfirmedId != RaidId || ConfirmedCount != StartingPlayerCount) return false;
	}
	// 의뢰 보급은 출격 참가자 각자의 완료 보고 기록으로 센다. 진행도가 달라도 각자 몫만 바뀐다.
	TMap<FName, int32> QuestCompletions;
	if (const APDRaidGameState* State = GetWorld()->GetGameState<APDRaidGameState>())
	{
		for (const FName QuestId : SupplyDefinition->GetReferencedQuests())
		{
			int32& Count = QuestCompletions.Add(QuestId, 0);
			for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
			{
				const UPDServiceComponent* Service = UPDServiceComponent::Find(Participant.PlayerState);
				if (Service && Service->GetRuntimeState().CompletedQuests.Contains(QuestId)) ++Count;
			}
		}
	}
	// Misplaced duplicate crates must not each issue a full party's supplies.
	for (TActorIterator<APDStartingSupplyBoxActor> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->InitializedRaidId == RaidId && It->InitializedPlayerCount > 0) return false;
	}
	const UPDItemCatalog* Catalog = LootContainer->GetCatalog();
	if (!Catalog) return false;
	FPDItemContainer Plan = LootContainer->GetContainer();
	FString Error;
	if (!SupplyDefinition->TryPopulate(StartingPlayerCount, *Catalog, Plan, Error, QuestCompletions))
	{
		UE_LOG(LogPDStartingSupply, Error, TEXT("Starting supply '%s' rejected: %s"), *GetName(), *Error);
		return false;
	}
	InitializedRaidId = RaidId;
	InitializedPlayerCount = StartingPlayerCount;
	LootContainer->ServerCommitContainer(MoveTemp(Plan));
	ForceNetUpdate();
	UE_LOG(LogPDStartingSupply, Display, TEXT("Starting supply initialized: Raid=%s Players=%d Crate=%s"),
		*RaidId.ToString(), StartingPlayerCount, *GetName());
	return true;
}

void APDStartingSupplyBoxActor::HandleRaidStarted(const FGuid& RaidId, const int32 StartingPlayerCount)
{
	InitializeForRaid(RaidId, StartingPlayerCount);
}

bool APDStartingSupplyBoxActor::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return InitializedPlayerCount > 0 && Super::CanInteract_Implementation(Context);
}

bool APDStartingSupplyBoxActor::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	return InitializedPlayerCount > 0 && Super::Interact_Implementation(Context);
}
