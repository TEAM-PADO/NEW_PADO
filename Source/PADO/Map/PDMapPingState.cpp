// Copyright PADO. All Rights Reserved.
#include "Map/PDMapPingState.h"

#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/Struct/PDRaidParticipant.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "Map/PDMapData.h"
#include "Net/UnrealNetwork.h"

APDMapPingState::APDMapPingState()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(10.f);
	PrimaryActorTick.bCanEverTick = true;
	// Leaving/extraction is only checked a few times per second.
	PrimaryActorTick.TickInterval = 0.5f;
}

void APDMapPingState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDMapPingState, Pings);
}

APDMapPingState* APDMapPingState::Find(const UWorld* World)
{
	if (!World) return nullptr;
	for (TActorIterator<APDMapPingState> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (IsValid(*It)) return *It;
	}
	return nullptr;
}

APDMapPingState* APDMapPingState::FindOrSpawn(UWorld* World)
{
	if (!World || World->GetNetMode() == NM_Client) return nullptr;
	if (APDMapPingState* Existing = Find(World)) return Existing;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<APDMapPingState>(Params);
}

bool APDMapPingState::IsActiveParticipant(const APDRaidGameState& Raid, const APlayerState* PingOwner)
{
	const FPDRaidParticipant* Entry = PingOwner ? Raid.GetRaidParticipants().FindByPredicate(
		[PingOwner](const FPDRaidParticipant& Participant) { return Participant.PlayerState == PingOwner; }) : nullptr;
	return Entry && !Entry->bLeaving && Entry->State != EPDRaidParticipantState::Extracted;
}

EPDMapPingResult APDMapPingState::CanPing(const UWorld* World, const APlayerState* PingOwner, const FVector& Location, const UPDMapData* Map)
{
	const APDRaidGameState* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	if (!Raid || !Raid->HasMatchStarted() || Raid->HasMatchEnded()) return EPDMapPingResult::NotInRaid;
	if (!IsActiveParticipant(*Raid, PingOwner)) return EPDMapPingResult::NotParticipant;
	if (!Map || !Map->IsValidMap()) return EPDMapPingResult::NoMap;
	if (Location.ContainsNaN() || !Map->ContainsWorld(FVector2D(Location))) return EPDMapPingResult::OutsideMap;
	return EPDMapPingResult::Success;
}

const UPDMapData* APDMapPingState::GetMap() const
{
	return MapOverride ? MapOverride.Get() : UPDMapData::FindForWorld(GetWorld());
}

EPDMapPingResult APDMapPingState::SetPing(APlayerState* PingOwner, const FVector& Location)
{
	if (!HasAuthority()) return EPDMapPingResult::NotInRaid;
	const EPDMapPingResult Result = CanPing(GetWorld(), PingOwner, Location, GetMap());
	if (Result != EPDMapPingResult::Success) return Result;
	FPDMapPing* Ping = Pings.FindByPredicate([PingOwner](const FPDMapPing& Entry) { return Entry.Owner == PingOwner; });
	if (!Ping)
	{
		Ping = &Pings.AddDefaulted_GetRef();
		Ping->Owner = PingOwner;
	}
	// A new ping replaces the owner's previous one.
	Ping->Location = Location;
	Ping->Revision = ++PingRevision;
	Ping->RaidId = GetWorld()->GetGameState<APDRaidGameState>()->GetRaidId();
	OnPingsChanged.Broadcast();
	return Result;
}

bool APDMapPingState::ClearPing(const APlayerState* PingOwner)
{
	if (!HasAuthority() || !PingOwner) return false;
	const int32 Removed = Pings.RemoveAll([PingOwner](const FPDMapPing& Entry) { return Entry.Owner == PingOwner; });
	if (Removed > 0) OnPingsChanged.Broadcast();
	return Removed > 0;
}

void APDMapPingState::GetCurrentPings(TArray<FPDMapPing>& OutPings) const
{
	OutPings.Reset();
	const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	if (!Raid || !Raid->HasMatchStarted() || Raid->HasMatchEnded()) return;
	for (const FPDMapPing& Ping : Pings)
	{
		if (Ping.RaidId == Raid->GetRaidId() && IsActiveParticipant(*Raid, Ping.Owner)) OutPings.Add(Ping);
	}
}

const FPDMapPing* APDMapPingState::FindPing(const APlayerState* PingOwner) const
{
	const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	return PingOwner && Raid && Raid->HasMatchStarted() && !Raid->HasMatchEnded() && IsActiveParticipant(*Raid, PingOwner) ? Pings.FindByPredicate([PingOwner, Raid](const FPDMapPing& Entry)
	{
		return Entry.Owner == PingOwner && Entry.RaidId == Raid->GetRaidId();
	}) : nullptr;
}

void APDMapPingState::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority()) PruneServer();
}

void APDMapPingState::PruneServer()
{
	const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const int32 Removed = Pings.RemoveAll([Raid](const FPDMapPing& Entry)
	{
		return !Raid || !Raid->HasMatchStarted() || Raid->HasMatchEnded() || !IsValid(Entry.Owner) || Entry.RaidId != Raid->GetRaidId() || !IsActiveParticipant(*Raid, Entry.Owner);
	});
	if (Removed > 0) OnPingsChanged.Broadcast();
}

void APDMapPingState::OnRep_Pings()
{
	OnPingsChanged.Broadcast();
}
