#include "Inventory/Loot/PDStartingSupplyBoxActor.h"

#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Inventory/Loot/PDStartingSupplyDefinition.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDStartingSupply, Log, All);

UPDStartingSupplyContainerComponent::UPDStartingSupplyContainerComponent()
{
	bRollLootAtBeginPlay = false;
	RevealSecondsPerItem = 0.0f;
	SlotCapacity = 12;
	DisplayName = NSLOCTEXT("PADO", "StartingSupply.ContainerName", "출격 보급 상자");
}

APDStartingSupplyBoxActor::APDStartingSupplyBoxActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UPDStartingSupplyContainerComponent>(TEXT("LootContainer")))
{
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
	// Misplaced duplicate crates must not each issue a full party's supplies.
	for (TActorIterator<APDStartingSupplyBoxActor> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->InitializedRaidId == RaidId && It->InitializedPlayerCount > 0) return false;
	}
	const UPDItemCatalog* Catalog = LootContainer->GetCatalog();
	if (!Catalog) return false;
	FPDItemContainer Plan = LootContainer->GetContainer();
	FString Error;
	if (!SupplyDefinition->TryPopulate(StartingPlayerCount, *Catalog, Plan, Error))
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
