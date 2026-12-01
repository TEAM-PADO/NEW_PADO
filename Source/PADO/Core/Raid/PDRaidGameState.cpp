#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "NPC/Service/PDServiceComponent.h"

#include "AI/PDAIKillCountSubsystem.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Core/GameplayMessage/PDGameplayMessageTags.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Raid/Struct/PDRaidExtractionMessage.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

void APDRaidGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDRaidGameState, RaidParticipants);
	DOREPLIFETIME(APDRaidGameState, RaidDebriefGate);
	DOREPLIFETIME(APDRaidGameState, RaidMapPositions);
	DOREPLIFETIME(APDRaidGameState, bRaidClosing);
	DOREPLIFETIME(APDRaidGameState, bRaidStartPending);
	DOREPLIFETIME(APDRaidGameState, RaidId);
}

void APDRaidGameState::SetRaidDebriefFinisher(APlayerState* Finisher)
{
	RaidDebriefGate.Finisher = Finisher;
	OnRep_RaidDebriefGate();
	ForceNetUpdate();
}

void APDRaidGameState::ReleaseRaidDebrief()
{
	if (!RaidDebriefGate.bReleased)
	{
		RaidDebriefGate.bReleased = true;
		OnRep_RaidDebriefGate();
		ForceNetUpdate();
	}
}

void APDRaidGameState::OnRep_RaidDebriefGate()
{
	OnRaidParticipantsChanged.Broadcast();
}

void APDRaidGameState::SetRaidStartPending(const FGuid& InRaidId, const bool bPending)
{
	/** 시작 이후의 이동 실패 복구가 이미 확정한 ID나 시작 상태를 덮어쓰지 않게 합니다. */
	if (RaidStartingPlayerCount > 0 && (RaidId != InRaidId || bPending))
	{
		return;
	}
	if (HasAuthority() && (RaidId != InRaidId || bRaidStartPending != bPending))
	{
		RaidId = InRaidId;
		bRaidStartPending = bPending;
		PublishRaidState();
		PublishRaidParticipants();
	}
}

bool APDRaidGameState::TryGetRaidStartInfo(FGuid& OutRaidId, int32& OutStartingPlayerCount) const
{
	OutRaidId.Invalidate();
	OutStartingPlayerCount = 0;
	const UWorld* World = GetWorld();
	if (!HasAuthority() || !World || World->bIsTearingDown || !RaidId.IsValid() || RaidStartingPlayerCount <= 0)
	{
		return false;
	}
	OutRaidId = RaidId;
	OutStartingPlayerCount = RaidStartingPlayerCount;
	return true;
}

bool APDRaidGameState::ConfirmRaidStart(const FGuid& InRaidId, const int32 StartingPlayerCount)
{
	const UWorld* World = GetWorld();
	if (!HasAuthority() || !World || World->bIsTearingDown || !InRaidId.IsValid() || RaidId != InRaidId
		|| StartingPlayerCount <= 0 || RaidStartingPlayerCount > 0 || bRaidStartPending || bRaidClosing)
	{
		return false;
	}
	/** 콜백 안에서 조회하거나 재진입해도 확정값과 중복 방지가 먼저 적용됩니다. */
	RaidStartingPlayerCount = StartingPlayerCount;
	if (UPDAIKillCountSubsystem* KillCounts = World->GetSubsystem<UPDAIKillCountSubsystem>())
	{
		KillCounts->ResetKillCounts();
	}
	RaidStarted.Broadcast(RaidId, RaidStartingPlayerCount);
	return true;
}

bool APDRaidGameState::IsPlayerExiting(const APlayerState* PlayerState) const
{
	const FPDRaidParticipant* Participant = FindRaidParticipant(PlayerState);
	return bRaidClosing || (Participant && Participant->bLeaving);
}

void APDRaidGameState::MarkParticipantLeaving(APlayerState* PlayerState)
{
	if (HasAuthority())
	{
		if (FPDRaidParticipant* Participant = RaidParticipants.FindByPredicate([PlayerState](const FPDRaidParticipant& Entry)
		{
			return Entry.PlayerState == PlayerState;
		}))
		{
			Participant->bLeaving = true;
			PublishRaidParticipants();
		}
	}
}

void APDRaidGameState::RemoveRaidParticipant(APlayerState* PlayerState)
{
	if (HasAuthority())
	{
		RaidParticipants.RemoveAll([PlayerState](const FPDRaidParticipant& Entry) { return Entry.PlayerState == PlayerState; });
		PublishedParticipants.Remove(PlayerState);
		PublishRaidParticipants();
	}
}

void APDRaidGameState::BeginRaidClosing()
{
	if (HasAuthority() && !bRaidClosing)
	{
		bRaidClosing = true;
		PublishRaidParticipants();
	}
}

const FPDRaidParticipant* APDRaidGameState::FindRaidParticipant(const APlayerState* PlayerState) const
{
	return RaidParticipants.FindByPredicate([PlayerState](const FPDRaidParticipant& Participant)
	{
		return Participant.PlayerState == PlayerState;
	});
}

void APDRaidGameState::HandleMatchIsWaitingToStart()
{
	Super::HandleMatchIsWaitingToStart();
	PublishRaidState();
}

void APDRaidGameState::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();
	if (HasAuthority())
	{
		RefreshRaidMapPositions();
		GetWorldTimerManager().SetTimer(RaidMapPositionTimer, this, &ThisClass::RefreshRaidMapPositions, .1f, true);
	}
	PublishRaidState();
}

void APDRaidGameState::HandleMatchHasEnded()
{
	StopRaidMapPositions();
	Super::HandleMatchHasEnded();
}

void APDRaidGameState::HandleLeavingMap()
{
	StopRaidMapPositions();
	Super::HandleLeavingMap();
	PublishRaidState();
}

void APDRaidGameState::RefreshRaidMapPositions()
{
	RaidMapPositions.Reset(RaidParticipants.Num());
	if (!IsMatchInProgress() || bRaidClosing) return;

	const auto* Mode = GetWorld()->GetAuthGameMode<APDRaidGameMode>();
	for (const FPDRaidParticipant& Participant : RaidParticipants)
	{
		if (!IsValid(Participant.PlayerState) || Participant.bLeaving || Participant.State == EPDRaidParticipantState::Extracted) continue;

		const bool bFailed = Participant.State == EPDRaidParticipantState::Failed;
		APawn* Pawn = bFailed ? (Mode ? Mode->GetSpectatingBody(Participant.PlayerState) : nullptr) : Participant.PlayerState->GetPawn();
		if (!IsValid(Pawn) || Pawn->IsHidden()) continue;

		auto* Character = Cast<APDCharacterBase>(Pawn);
		const auto* Health = Character ? Character->GetHealthComponent() : nullptr;
		const EPDLifeState LifeState = Health ? Health->GetLifeState() : EPDLifeState::Alive;
		if (bFailed && LifeState != EPDLifeState::Dead) continue;

		FPDRaidMapPosition& Position = RaidMapPositions.AddDefaulted_GetRef();
		Position.PlayerState = Participant.PlayerState;
		Position.LifeState = LifeState;
		Position.Corpse = LifeState == EPDLifeState::Dead ? Character : nullptr;
		const auto* CorpseLoot = Position.Corpse ? Position.Corpse->GetCorpseLootComponent() : nullptr;
		Position.Location = CorpseLoot ? CorpseLoot->GetAccessLocation() : Pawn->GetActorLocation();
	}
}

void APDRaidGameState::StopRaidMapPositions()
{
	if (!HasAuthority()) return;
	GetWorldTimerManager().ClearTimer(RaidMapPositionTimer);
	RaidMapPositions.Reset();
}

void APDRaidGameState::PublishRaidState()
{
	/** Blueprint 미리보기의 GameInstance 없는 초기화 경로를 허용합니다. */
	const UGameInstance* Instance = GetGameInstance();
	if (UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr)
	{
		Flow->RefreshGameplayWorldState(GetWorld());
	}
	OnRaidStateChanged.Broadcast();
}

void APDRaidGameState::InitializeRaidParticipants(const TArray<APlayerState*>& PlayerStates)
{
	if (!HasAuthority())
	{
		return;
	}

	RaidParticipants.Reset();
	RaidDebriefGate = {};
	for (APlayerState* PlayerState : PlayerStates)
	{
		if (!IsValid(PlayerState) || RaidParticipants.ContainsByPredicate([PlayerState](const FPDRaidParticipant& Participant)
		{
			return Participant.PlayerState == PlayerState;
		}))
		{
			continue;
		}

		FPDRaidParticipant& Participant = RaidParticipants.AddDefaulted_GetRef();
		Participant.PlayerState = PlayerState;
	}
	PublishRaidParticipants();
}

bool APDRaidGameState::BeginExtraction(APlayerState* PlayerState, const FName ExtractionId,
	const float DurationSeconds, const double EndServerTime)
{
	FPDRaidParticipant* Participant = RaidParticipants.FindByPredicate([PlayerState](const FPDRaidParticipant& Entry)
	{
		return Entry.PlayerState == PlayerState;
	});
	if (!HasAuthority() || bRaidClosing || !Participant || Participant->bLeaving || Participant->State != EPDRaidParticipantState::Active
		|| ExtractionId.IsNone() || !FMath::IsFinite(DurationSeconds) || DurationSeconds <= 0.0f
		|| !FMath::IsFinite(EndServerTime) || EndServerTime <= 0.0)
	{
		return false;
	}

	Participant->State = EPDRaidParticipantState::Extracting;
	Participant->ExtractionId = ExtractionId;
	Participant->ExtractionDurationSeconds = DurationSeconds;
	Participant->ExtractionEndServerTime = EndServerTime;
	PublishRaidParticipants();
	return true;
}

bool APDRaidGameState::CancelExtraction(APlayerState* PlayerState, const FName ExtractionId)
{
	FPDRaidParticipant* Participant = RaidParticipants.FindByPredicate([PlayerState](const FPDRaidParticipant& Entry)
	{
		return Entry.PlayerState == PlayerState;
	});
	if (!HasAuthority() || !Participant || Participant->State != EPDRaidParticipantState::Extracting
		|| Participant->ExtractionId != ExtractionId)
	{
		return false;
	}

	Participant->State = EPDRaidParticipantState::Active;
	Participant->ExtractionId = NAME_None;
	Participant->ExtractionDurationSeconds = 0.0f;
	Participant->ExtractionEndServerTime = 0.0;
	PublishRaidParticipants();
	return true;
}

bool APDRaidGameState::CompleteExtraction(APlayerState* PlayerState, const bool bAllowActive)
{
	FPDRaidParticipant* Participant = RaidParticipants.FindByPredicate([PlayerState](const FPDRaidParticipant& Entry)
	{
		return Entry.PlayerState == PlayerState;
	});
	const bool bCompletableState = Participant && (Participant->State == EPDRaidParticipantState::Extracting
		|| (bAllowActive && Participant->State == EPDRaidParticipantState::Active));
	if (!HasAuthority() || bRaidClosing || !Participant || Participant->bLeaving || !bCompletableState)
	{
		return false;
	}

	Participant->State = EPDRaidParticipantState::Extracted;
	Participant->ResolvedAtServerTime = GetServerWorldTimeSeconds();
	if(auto* Service=UPDServiceComponent::Find(PlayerState))
		if(const auto* Mode=GetWorld()->GetAuthGameMode<APDRaidGameMode>()) Service->ResolveQuestRaid(Mode->GetRaidId(),true,Mode->GetQuestRegionId());
	PublishRaidParticipants();
	return true;
}

bool APDRaidGameState::FailParticipant(APlayerState* PlayerState)
{
	FPDRaidParticipant* Participant = RaidParticipants.FindByPredicate([PlayerState](const FPDRaidParticipant& Entry)
	{
		return Entry.PlayerState == PlayerState;
	});
	if (!HasAuthority() || !Participant
		|| (Participant->State != EPDRaidParticipantState::Active
			&& Participant->State != EPDRaidParticipantState::Extracting))
	{
		return false;
	}

	Participant->State = EPDRaidParticipantState::Failed;
	Participant->ResolvedAtServerTime = GetServerWorldTimeSeconds();
	if(auto* Service=UPDServiceComponent::Find(PlayerState))
		if(const auto* Mode=GetWorld()->GetAuthGameMode<APDRaidGameMode>()) Service->ResolveQuestRaid(Mode->GetRaidId(),false,Mode->GetQuestRegionId());
	Participant->ExtractionId = NAME_None;
	Participant->ExtractionDurationSeconds = 0.0f;
	Participant->ExtractionEndServerTime = 0.0;
	PublishRaidParticipants();
	return true;
}

void APDRaidGameState::OnRep_RaidParticipants()
{
	PublishRaidParticipants();
}

void APDRaidGameState::PublishRaidParticipants()
{
	if (bRaidClosing)
	{
		/** 호스트 종료는 MatchState 여행과 별개이므로 서버·클라이언트의 GameFlow에도 종료 단계를 알립니다. */
		PublishRaidState();
	}
	for (const FPDRaidParticipant& Participant : RaidParticipants)
	{
		if (!IsValid(Participant.PlayerState))
		{
			continue;
		}

		const TWeakObjectPtr<APlayerState> Key(Participant.PlayerState);
		const FPDRaidParticipant* Previous = PublishedParticipants.Find(Key);
		if (UGameplayMessageSubsystem::HasInstance(this))
		{
			FPDRaidExtractionMessage Message;
			Message.PlayerState = Participant.PlayerState;
			Message.ExtractionId = Participant.ExtractionId;
			Message.ExtractionDurationSeconds = Participant.ExtractionDurationSeconds;
			Message.ExtractionEndServerTime = Participant.ExtractionEndServerTime;

			if (Participant.State == EPDRaidParticipantState::Extracting
				&& (!Previous || Previous->State != EPDRaidParticipantState::Extracting))
			{
				UGameplayMessageSubsystem::Get(this).BroadcastMessage(
					PADOGameplayMessageTags::RaidExtractionStartedMessage, Message);
			}
			else if (Participant.State == EPDRaidParticipantState::Extracted
				&& (!Previous || Previous->State != EPDRaidParticipantState::Extracted))
			{
				UGameplayMessageSubsystem::Get(this).BroadcastMessage(
					PADOGameplayMessageTags::RaidExtractionCompletedMessage, Message);
			}
			else if (Previous && Previous->State == EPDRaidParticipantState::Extracting
				&& Participant.State != EPDRaidParticipantState::Extracting)
			{
				Message.ExtractionId = Previous->ExtractionId;
				Message.ExtractionDurationSeconds = Previous->ExtractionDurationSeconds;
				Message.ExtractionEndServerTime = Previous->ExtractionEndServerTime;
				UGameplayMessageSubsystem::Get(this).BroadcastMessage(
					PADOGameplayMessageTags::RaidExtractionCancelledMessage, Message);
			}
		}
		PublishedParticipants.Add(Key, Participant);
	}

	if (HasAuthority())
	{
		ForceNetUpdate();
	}
	OnRaidParticipantsChanged.Broadcast();
}
