#include "Core/Station/PDStationGameState.h"

#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"

void APDStationGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDStationGameState, Snapshot);
}

bool APDStationGameState::AreAllPlayersReady() const
{
	if (Snapshot.Participants.IsEmpty())
	{
		return false;
	}
	for (const FPDStationParticipant& Participant : Snapshot.Participants)
	{
		if (!IsValid(Participant.PlayerState) || !Participant.bReady)
		{
			return false;
		}
	}
	return true;
}

bool APDStationGameState::CanHostStartRaid() const
{
	const bool bHasHost = Snapshot.Participants.ContainsByPredicate([](const FPDStationParticipant& Participant)
	{
		return Participant.bHost && IsValid(Participant.PlayerState);
	});
	return Snapshot.Phase == EPDStationPhase::StationOpen && Snapshot.bAdmissionOpen
		&& bHasHost && AreAllPlayersReady();
}

bool APDStationGameState::CanExchangeItems(APlayerState* Player) const
{
	const FPDStationParticipant* Participant = Snapshot.Participants.FindByPredicate([Player](const FPDStationParticipant& Entry)
	{
		return Entry.PlayerState == Player;
	});
	return IsValid(Player) && Participant && !Participant->bReady
		&& (Snapshot.Phase == EPDStationPhase::StationOpen || Snapshot.Phase == EPDStationPhase::Settlement);
}

void APDStationGameState::PublishSnapshot()
{
	if (HasAuthority())
	{
		ForceNetUpdate();
		OnStationStateChanged.Broadcast();
	}
}

void APDStationGameState::OnRep_Snapshot()
{
	OnStationStateChanged.Broadcast();
}
