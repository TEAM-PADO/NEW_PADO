#include "Core/Station/PDStationGameState.h"

#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/GameInstance.h"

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
		if (!IsValid(Participant.PlayerState) || !Participant.bReady || Participant.bLeaving)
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
	return IsValid(Player) && Participant && !Participant->bReady && !Participant->bLeaving
		&& (Snapshot.Phase == EPDStationPhase::StationOpen || Snapshot.Phase == EPDStationPhase::Settlement);
}

bool APDStationGameState::IsPlayerExiting(APlayerState* Player) const
{
	const FPDStationParticipant* Participant = Snapshot.Participants.FindByPredicate([Player](const FPDStationParticipant& Entry)
	{
		return Entry.PlayerState == Player;
	});
	return Snapshot.Phase == EPDStationPhase::Closing || (Participant && Participant->bLeaving);
}

bool APDStationGameState::AreAllExchangesComplete() const
{
	return !Snapshot.Participants.IsEmpty() && !Snapshot.Participants.ContainsByPredicate([](const FPDStationParticipant& Entry)
	{
		return !IsValid(Entry.PlayerState) || !Entry.bExchangeComplete || Entry.bLeaving;
	});
}

void APDStationGameState::PublishSnapshot()
{
	if (HasAuthority())
	{
		ForceNetUpdate();
		/** 리슨 서버도 클라이언트와 동일한 통지 경로를 사용합니다. */
		OnRep_Snapshot();
	}
}

void APDStationGameState::OnRep_Snapshot()
{
	/** 에디터 미리보기 등 GameInstance가 없는 월드에서도 통지가 안전해야 합니다. */
	const UGameInstance* Instance = GetGameInstance();
	if (UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr)
	{
		Flow->RefreshGameplayWorldState(GetWorld());
	}
	OnStationStateChanged.Broadcast();
}
