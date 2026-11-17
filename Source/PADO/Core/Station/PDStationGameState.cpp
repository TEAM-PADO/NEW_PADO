#include "Core/Station/PDStationGameState.h"

#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"

APDStationGameState::APDStationGameState()
{
	InventoryStashAccess = CreateDefaultSubobject<UPDStashAccessComponent>(TEXT("InventoryStashAccess"));
	InventoryStashAccess->SetOpenWithInventory(true);
	InventoryStashAccess->SetIsReplicated(true);

	StationTrash = CreateDefaultSubobject<UPDLootContainerComponent>(TEXT("StationTrash"));
	StationTrash->SetSlotCapacity(100);
	StationTrash->SetRevealSecondsPerItem(0.0f);
	StationTrash->SetDisplayName(NSLOCTEXT("PDStation", "Trash", "휴지통"));
}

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
	const FPDStationRegionState* Region = Snapshot.Regions.FindByPredicate([this](const FPDStationRegionState& Entry)
	{
		return Entry.Access.RegionId == Snapshot.SelectedRegionId;
	});
	const bool bHasHost = Snapshot.Participants.ContainsByPredicate([](const FPDStationParticipant& Participant)
	{
		return Participant.bHost && IsValid(Participant.PlayerState);
	});
	return Snapshot.Phase == EPDStationPhase::StationOpen && Snapshot.bAdmissionOpen
		&& bHasHost && AreAllPlayersReady() && Region && Region->Access.Code == EPDRegionAccessCode::Allowed;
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

bool APDStationGameState::IsPlayerInCamp(const APlayerState* Player) const
{
	const UWorld* World = GetWorld();
	if (!IsValid(Player) || !World || World->bIsTearingDown || World->GetGameState() != this
		|| Player->GetWorld() != World)
	{
		return false;
	}
	/** 맵이 아직 캠프여도 출격·종료 승인 후에는 시험 상태를 저장 전에 정리해야 합니다. */
	if (Snapshot.Phase != EPDStationPhase::StationOpen && Snapshot.Phase != EPDStationPhase::ReturningToStation
		&& Snapshot.Phase != EPDStationPhase::Settlement)
	{
		return false;
	}
	return Snapshot.Participants.ContainsByPredicate([Player](const FPDStationParticipant& Participant)
	{
		return Participant.PlayerState == Player && !Participant.bLeaving;
	});
}

bool APDStationGameState::IsPlayerExiting(APlayerState* Player) const
{
	const FPDStationParticipant* Participant = Snapshot.Participants.FindByPredicate([Player](const FPDStationParticipant& Entry)
	{
		return Entry.PlayerState == Player;
	});
	return Snapshot.Phase == EPDStationPhase::Closing || (Participant && Participant->bLeaving);
}

bool APDStationGameState::AreAllExitVotesAgreed() const
{
	if (Snapshot.ExitVoteState != EPDStationExitVoteState::Voting || !Snapshot.ExitVoteId.IsValid())
	{
		return false;
	}
	bool bHasVoter = false;
	for (const FPDStationParticipant& Entry : Snapshot.Participants)
	{
		if (Entry.bLeaving)
		{
			continue;
		}
		if (!IsValid(Entry.PlayerState) || Entry.ExitVoteResponse != EPDStationExitVoteResponse::Agree)
		{
			return false;
		}
		bHasVoter = true;
	}
	return bHasVoter;
}

float APDStationGameState::GetExitVoteRemainingSeconds() const
{
	return Snapshot.ExitVoteState == EPDStationExitVoteState::Voting
		? static_cast<float>(FMath::Max(0.0, Snapshot.ExitVoteEndServerTime - GetServerWorldTimeSeconds())) : 0.0f;
}

float APDStationGameState::GetExitVoteRetryRemainingSeconds() const
{
	return static_cast<float>(FMath::Max(0.0, Snapshot.NextExitVoteAllowedServerTime - GetServerWorldTimeSeconds()));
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
