#include "Core/Station/PDStationGameMode.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Station/PDStationGameState.h"
#include "Character/PDPlayerController.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameSession.h"
#include "Engine/World.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"

APDStationGameMode::APDStationGameMode()
{
	bDelayedStart = true;
	GameStateClass = APDStationGameState::StaticClass();
	bUseSeamlessTravel = true;
}

void APDStationGameMode::InitGameState()
{
	Super::InitGameState();
	/** Blueprint 미리보기 월드에는 GameInstance가 없으므로 게임 흐름을 연결하지 않습니다. */
	UWorld* World = GetWorld();
	UGameInstance* Instance = GetGameInstance();
	if (!World || !World->IsGameWorld() || !Instance)
	{
		return;
	}
	UPDGameFlowSubsystem* Flow = Instance->GetSubsystem<UPDGameFlowSubsystem>();
	if (Flow)
	{
		OnRaidStartApproved.AddUniqueDynamic(Flow, &UPDGameFlowSubsystem::HandleRaidStartApproved);
		if (Flow->IsReturningParty())
		{
			if (APDStationGameState* State = GetGameState<APDStationGameState>())
			{
				State->Snapshot.Phase = EPDStationPhase::ReturningToStation;
				SetNewPlayerAdmissionOpen(false);
			}
		}
	}
}

void APDStationGameMode::PostSeamlessTravel()
{
	/** 엔진이 전체 이동 인원을 집계하기 전에는 귀환 완료를 판정하지 않습니다. */
	Super::PostSeamlessTravel();
	bSeamlessPlayersInitialized = true;
}

void APDStationGameMode::HandleSeamlessTravelPlayer(AController*& Controller)
{
	Super::HandleSeamlessTravelPlayer(Controller);
	/** 엔진이 새 PlayerState를 만들고 복사한 이후의 참조로 명단을 구성합니다. */
	RegisterStationParticipant(Cast<APlayerController>(Controller));
}

void APDStationGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	Super::HandleStartingNewPlayer_Implementation(NewPlayer);
	/** 정거장은 매치 시작을 기다리지 않고 이동과 NPC 이용이 가능한 Pawn을 생성합니다. */
	if (NewPlayer && !NewPlayer->GetPawn() && !MustSpectate(NewPlayer))
	{
		RestartPlayer(NewPlayer);
	}
}

void APDStationGameMode::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (State && State->Snapshot.Phase == EPDStationPhase::ReturningToStation
		&& bSeamlessPlayersInitialized && NumTravellingPlayers == 0 && HostController.IsValid()
		&& NumPlayers > 0 && State->Snapshot.Participants.Num() == NumPlayers)
	{
		State->Snapshot.Phase = EPDStationPhase::StationOpen;
		SetNewPlayerAdmissionOpen(true);
		UE_LOG(LogPDSession, Display, TEXT("Station: party returned. Ready states reset. Players=%d"), State->Snapshot.Participants.Num());
	}
}

void APDStationGameMode::MarkTravelToRaid()
{
	if (APDStationGameState* State = GetGameState<APDStationGameState>())
	{
		State->Snapshot.Phase = EPDStationPhase::TravellingToRaid;
		State->PublishSnapshot();
	}
}

void APDStationGameMode::RestoreAfterTravelFailure()
{
	SetMatchState(MatchState::WaitingToStart);
	if (APDStationGameState* State = GetGameState<APDStationGameState>())
	{
		State->Snapshot.Phase = EPDStationPhase::StationOpen;
		for (FPDStationParticipant& Participant : State->Snapshot.Participants)
		{
			Participant.bReady = false;
		}
		SetNewPlayerAdmissionOpen(true);
	}
}

void APDStationGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (!ErrorMessage.IsEmpty())
	{
		return;
	}

	const APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (!bNewPlayerAdmissionOpen || !StationState || StationState->GetStationSnapshot().Phase != EPDStationPhase::StationOpen)
	{
		ErrorMessage = TEXT("The station is no longer accepting new players.");
		return;
	}

	UPDSessionSubsystem* SessionSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionSubsystem>() : nullptr;
	if (!SessionSubsystem)
	{
		ErrorMessage = TEXT("The station session is unavailable.");
		return;
	}

	if (SessionSubsystem->IsCurrentSessionFull())
	{
		ErrorMessage = TEXT("The session is full.");
		return;
	}

	if (!SessionSubsystem->IsActiveSessionPasswordProtected())
	{
		return;
	}

	if (!UniqueId.IsValid())
	{
		ErrorMessage = TEXT("A valid Steam identity is required to join this room.");
		return;
	}

	const FString Password = UGameplayStatics::ParseOption(Options, PDSessionAccess::PasswordOptionName);
	SessionSubsystem->ValidateActiveSessionPassword(UniqueId.ToString(), Password, ErrorMessage);
}

void APDStationGameMode::SetNewPlayerAdmissionOpen(const bool bInNewPlayerAdmissionOpen)
{
	APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (bInNewPlayerAdmissionOpen && StationState && StationState->Snapshot.Phase != EPDStationPhase::StationOpen)
	{
		return;
	}
	bNewPlayerAdmissionOpen = bInNewPlayerAdmissionOpen;
	if (StationState)
	{
		StationState->Snapshot.bAdmissionOpen = bNewPlayerAdmissionOpen;
		StationState->PublishSnapshot();
	}
}

void APDStationGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (!StationState || !NewPlayer || !IsValid(NewPlayer->PlayerState))
	{
		UE_LOG(LogPDSession, Error, TEXT("Station: participant registration requires StationGameState and PlayerState."));
		return;
	}

	/** PreLogin 승인 후 시작 요청이 먼저 처리된 접속도 명단에서 제외해 조건을 우회하지 않습니다. */
	if (!bNewPlayerAdmissionOpen || StationState->Snapshot.Phase != EPDStationPhase::StationOpen)
	{
		if (GameSession)
		{
			GameSession->KickPlayer(NewPlayer, FText::FromString(TEXT("Station admission has closed.")));
		}
		return;
	}
	RegisterStationParticipant(NewPlayer);
}

void APDStationGameMode::RegisterStationParticipant(APlayerController* NewPlayer)
{
	APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (!StationState || !NewPlayer || !IsValid(NewPlayer->PlayerState))
	{
		return;
	}
	/** 기존 Controller의 RPC와 비복제 코어 객체로 개인 프로필을 연결합니다. */
	if (APDPlayerController* PlayerController = Cast<APDPlayerController>(NewPlayer); PlayerController && GetGameInstance())
	{
		PlayerController->InitializeSessionProfile();
	}
	if (NewPlayer->IsLocalController() && !HostController.IsValid())
	{
		HostController = NewPlayer;
	}
	if (!StationState->Snapshot.Participants.ContainsByPredicate([NewPlayer](const FPDStationParticipant& Entry)
	{
		return Entry.PlayerState == NewPlayer->PlayerState;
	}))
	{
		FPDStationParticipant& Participant = StationState->Snapshot.Participants.AddDefaulted_GetRef();
		Participant.PlayerState = NewPlayer->PlayerState;
		Participant.bHost = HostController.Get() == NewPlayer;
		StationState->PublishSnapshot();
	}
}

void APDStationGameMode::Logout(AController* Exiting)
{
	APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (StationState && Exiting)
	{
		StationState->Snapshot.Participants.RemoveAll([Exiting](const FPDStationParticipant& Entry)
		{
			return Entry.PlayerState == Exiting->PlayerState;
		});
		if (Exiting == HostController.Get())
		{
			HostController.Reset();
			StationState->Snapshot.Phase = EPDStationPhase::Closing;
			SetNewPlayerAdmissionOpen(false);
		}
		StationState->PublishSnapshot();
	}
	Super::Logout(Exiting);
}

bool APDStationGameMode::TrySetPlayerReady(APlayerController* Requester, const bool bReady, FString& OutError)
{
	OutError.Reset();
	APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !StationState || !IsValid(Requester) || Requester->GetWorld() != GetWorld()
		|| StationState->Snapshot.Phase != EPDStationPhase::StationOpen)
	{
		OutError = TEXT("Ready requests are only allowed in an open station.");
		return false;
	}
	FPDStationParticipant* Participant = StationState->Snapshot.Participants.FindByPredicate([Requester](const FPDStationParticipant& Entry)
	{
		return IsValid(Entry.PlayerState) && Entry.PlayerState == Requester->PlayerState;
	});
	if (!Participant)
	{
		OutError = TEXT("The requester is not a station participant.");
		return false;
	}
	const APDPlayerController* PlayerController = Cast<APDPlayerController>(Requester);
	if (bReady && (!PlayerController || !PlayerController->IsSessionProfileReady()))
	{
		OutError = TEXT("개인 프로필을 제출하고 서버 초기화를 완료한 뒤 준비할 수 있습니다.");
		return false;
	}
	if (Participant->bReady != bReady)
	{
		Participant->bReady = bReady;
		StationState->PublishSnapshot();
	}
	return true;
}

bool APDStationGameMode::TryApproveRaidStart(APlayerController* Requester, FString& OutError)
{
	OutError.Reset();
	APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !IsValid(Requester) || HostController.Get() != Requester)
	{
		OutError = TEXT("Only the station host can start the raid.");
		return false;
	}
	if (!StationState || !StationState->CanHostStartRaid())
	{
		OutError = TEXT("Every station participant must be ready before starting.");
		return false;
	}
	/** 접속 처리 중인 참가자도 시작 조건에서 빠지지 않도록 서버 컨트롤러 수를 대조합니다. */
	int32 ControllerCount = 0;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (It->IsValid())
		{
			const APDPlayerController* PlayerController = Cast<APDPlayerController>(It->Get());
			if (!PlayerController || !PlayerController->IsSessionProfileReady())
			{
				OutError = TEXT("모든 참가자의 개인 프로필 초기화가 필요합니다.");
				return false;
			}
			++ControllerCount;
		}
	}
	if (ControllerCount != StationState->Snapshot.Participants.Num())
	{
		OutError = TEXT("A participant is still entering the station.");
		return false;
	}
	UPDGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>();
	if (!Flow || !Flow->ValidatePartyTravel(true, OutError))
	{
		if (!Flow)
		{
			OutError = TEXT("GameFlow is unavailable.");
		}
		return false;
	}
	StationState->Snapshot.Phase = EPDStationPhase::Starting;
	SetNewPlayerAdmissionOpen(false);
	UE_LOG(LogPDSession, Display, TEXT("Station: raid start approved. Admission closed. Participants=%d"), ControllerCount);
	OnRaidStartApproved.Broadcast();
	if (StationState->Snapshot.Phase != EPDStationPhase::TravellingToRaid)
	{
		OutError = TEXT("The approved raid transition could not be started. Check the host travel log.");
		return false;
	}
	return true;
}
