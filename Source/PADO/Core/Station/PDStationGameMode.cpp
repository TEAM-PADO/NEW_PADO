#include "Core/Station/PDStationGameMode.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Core/Station/PDStationGameState.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameSession.h"
#include "Engine/World.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"

namespace PDStationExitRules
{
	/** 기획의 종료 투표 제한 시간과 취소 후 재요청 대기 시간입니다. */
	constexpr double VoteDurationSeconds = 30.0;
	constexpr double RetryDelaySeconds = 10.0;
}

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
	RefreshRegionAccess();
}

void APDStationGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (auto& Entry : RegionUnlockHandles)
	{
		if (UPDServiceComponent* Services = Entry.Key.Get())
		{
			Services->OnUnlockedRegionsChanged.Remove(Entry.Value);
		}
	}
	RegionUnlockHandles.Reset();
	Super::EndPlay(EndPlayReason);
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
	AdvanceExitVote();
	AdvanceStationExits();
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
	EndExitVote(EPDStationExitVoteState::Invalidated, false);
	if (APDStationGameState* State = GetGameState<APDStationGameState>())
	{
		State->Snapshot.Phase = EPDStationPhase::TravellingToRaid;
		State->PublishSnapshot();
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			if (APDPlayerController* Player = Cast<APDPlayerController>(It->Get())) Player->ClientNotifyDepartureConfirmed();
		}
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
	if (!ValidatePlayerAdmission(ErrorMessage))
	{
		return;
	}
	UPDSessionSubsystem* SessionSubsystem = GetGameInstance()->GetSubsystem<UPDSessionSubsystem>();
	if (!SessionSubsystem->IsActiveSessionPasswordProtected())
	{
		return;
	}
	if (!UniqueId.IsValid())
	{
		ErrorMessage = PDSessionAccess::IdentityRequiredError;
		return;
	}
	const FString Password = UGameplayStatics::ParseOption(Options, PDSessionAccess::PasswordOptionName);
	SessionSubsystem->ValidateActiveSessionPassword(UniqueId.ToString(), Password, ErrorMessage);
}

APlayerController* APDStationGameMode::Login(UPlayer* NewPlayer, const ENetRole InRemoteRole, const FString& Portal,
	const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	/** 엔진은 게임 스레드에서 Login으로 Controller를 생성합니다. 먼저 생성된 접속은 다음 검사에 포함됩니다. */
	if (!ValidatePlayerAdmission(ErrorMessage))
	{
		return nullptr;
	}
	return Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
}

bool APDStationGameMode::ValidatePlayerAdmission(FString& OutError) const
{
	OutError.Reset();

	const APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (!bNewPlayerAdmissionOpen || !StationState || StationState->GetStationSnapshot().Phase != EPDStationPhase::StationOpen)
	{
		OutError = PDSessionAccess::JoinClosedError;
		return false;
	}

	UPDSessionSubsystem* SessionSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionSubsystem>() : nullptr;
	if (!SessionSubsystem || !SessionSubsystem->HasActiveSession())
	{
		OutError = PDSessionAccess::SessionUnavailableError;
		return false;
	}
	return ValidatePlayerCapacity(SessionSubsystem->GetCurrentSessionMaxPlayers(), OutError);
}

bool APDStationGameMode::ValidatePlayerCapacity(const int32 Maximum, FString& OutError) const
{
	OutError.Reset();
	const int32 Current = UPDSessionSubsystem::CountGamePlayers(GetWorld());
	const bool bAccepted = Maximum > 0 && Current < Maximum;
	UE_LOG(LogPDSession, Display, TEXT("Station admission capacity: GamePlayers=%d MaxPlayers=%d Accepted=%d"),
		Current, Maximum, bAccepted);
	if (!bAccepted)
	{
		OutError = Maximum > 0 ? PDSessionAccess::SessionFullError : PDSessionAccess::SessionUnavailableError;
	}
	return bAccepted;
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
	if (NewPlayer->IsLocalController() && !HostController.IsValid())
	{
		HostController = NewPlayer;
	}
	if (!StationState->Snapshot.Participants.ContainsByPredicate([NewPlayer](const FPDStationParticipant& Entry)
	{
		return Entry.PlayerState == NewPlayer->PlayerState;
	}))
	{
		EndExitVote(EPDStationExitVoteState::ParticipantJoined, true);
		FPDStationParticipant& Participant = StationState->Snapshot.Participants.AddDefaulted_GetRef();
		Participant.PlayerState = NewPlayer->PlayerState;
		Participant.bHost = HostController.Get() == NewPlayer;
		ResetStationReady();
		StationState->PublishSnapshot();
	}
	if (UPDServiceComponent* Services = NewPlayer->FindComponentByClass<UPDServiceComponent>(); Services && !RegionUnlockHandles.Contains(Services))
	{
		RegionUnlockHandles.Add(Services, Services->OnUnlockedRegionsChanged.AddUObject(this, &ThisClass::HandleRegionUnlocksChanged));
	}
	RefreshRegionAccess();
	/** 명단·호스트를 먼저 확정해 초기 복원 실패도 기존 나가기 상태로 차단할 수 있게 합니다. */
	if (APDPlayerController* PlayerController = Cast<APDPlayerController>(NewPlayer); PlayerController && GetGameInstance())
	{
		PlayerController->InitializeSessionProfile();
	}
}

void APDStationGameMode::Logout(AController* Exiting)
{
	if (UPDServiceComponent* Services = Exiting ? Exiting->FindComponentByClass<UPDServiceComponent>() : nullptr)
	{
		if (FDelegateHandle* Handle = RegionUnlockHandles.Find(Services))
		{
			Services->OnUnlockedRegionsChanged.Remove(*Handle);
			RegionUnlockHandles.Remove(Services);
		}
	}
	/** 승인된 복귀와 초기화 미완료 이탈은 본인 서버 캐시만 정리합니다. 저장 파일은 변경하지 않습니다. */
	const APDPlayerController* ExitingPlayer = Cast<APDPlayerController>(Exiting);
	const FExitProgress* Progress = Exits.Find(Cast<APlayerController>(Exiting));
	if ((Progress && Progress->bReturnIssued) || (ExitingPlayer && !ExitingPlayer->IsSessionProfileReady()))
	{
		if (const APDPlayerController* Controller = Cast<APDPlayerController>(Exiting); Controller && GetGameInstance())
		{
			if (UPDSessionProfileSubsystem* Profiles = GetGameInstance()->GetSubsystem<UPDSessionProfileSubsystem>())
			{
				Profiles->RemoveParticipant(Controller->GetSessionProfileParticipantId());
			}
		}
	}
	Exits.Remove(Cast<APlayerController>(Exiting));
	APDStationGameState* StationState = GetGameState<APDStationGameState>();
	if (StationState && Exiting)
	{
		StationState->Snapshot.Participants.RemoveAll([Exiting](const FPDStationParticipant& Entry)
		{
			return Entry.PlayerState == Exiting->PlayerState;
		});
		ResetStationReady();
		RefreshRegionAccess();
		if (Exiting == HostController.Get())
		{
			EndExitVote(EPDStationExitVoteState::Invalidated, false);
			HostController.Reset();
			StationState->Snapshot.Phase = EPDStationPhase::Closing;
			SetNewPlayerAdmissionOpen(false);
		}
		StationState->PublishSnapshot();
	}
	Super::Logout(Exiting);
	/** 개인 이탈·연결 종료 뒤에는 남은 명단으로 투표를 다시 판정합니다. */
	AdvanceExitVote();
}

void APDStationGameMode::RejectProfileInitialization(APlayerController* Requester)
{
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !State || !Requester || Requester->GetWorld() != GetWorld()) { return; }
	for (FPDStationParticipant& Entry : State->Snapshot.Participants)
	{
		if (Entry.PlayerState == Requester->PlayerState)
		{
			Entry.bReady = false;
			Entry.bLeaving = true;
		}
	}
	EndExitVote(EPDStationExitVoteState::Invalidated, false);
	if (HostController.Get() == Requester)
	{
		State->Snapshot.Phase = EPDStationPhase::Closing;
		SetNewPlayerAdmissionOpen(false);
	}
	State->PublishSnapshot();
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
	if (Participant->bLeaving || (bReady && (!PlayerController || !PlayerController->IsSessionProfileReady())))
	{
		OutError = TEXT("개인 프로필을 제출하고 서버 초기화를 완료한 뒤 준비할 수 있습니다.");
		return false;
	}
	if (bReady)
	{
		RefreshRegionAccess();
		const FPDRegionAccessResult Access = CheckRegionAccess(StationState->Snapshot.SelectedRegionId);
		if (Access.Code != EPDRegionAccessCode::Allowed)
		{
			OutError = Access.Reason;
			return false;
		}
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
	RefreshRegionAccess();
	const FPDRegionAccessResult Access = CheckRegionAccess(StationState ? StationState->Snapshot.SelectedRegionId : NAME_None);
	if (Access.Code != EPDRegionAccessCode::Allowed)
	{
		OutError = Access.Reason;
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
	EndExitVote(EPDStationExitVoteState::Invalidated, false);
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

bool APDStationGameMode::ValidateExitRequester(APlayerController* Requester, FString& OutError) const
{
	OutError.Reset();
	const APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !State || !IsValid(Requester) || !Cast<APDPlayerController>(Requester)
		|| Requester->GetWorld() != GetWorld() || State->Snapshot.Phase != EPDStationPhase::StationOpen)
	{
		OutError = TEXT("열린 정거장의 참가자만 종료를 요청할 수 있습니다.");
		return false;
	}
	const FPDStationParticipant* Participant = State->Snapshot.Participants.FindByPredicate([Requester](const FPDStationParticipant& Entry)
	{
		return IsValid(Entry.PlayerState) && Entry.PlayerState == Requester->PlayerState;
	});
	if (!Participant || Participant->bLeaving)
	{
		OutError = TEXT("참가 상태가 없거나 나가기가 진행 중입니다.");
		return false;
	}
	return true;
}

bool APDStationGameMode::TryLeaveStation(APlayerController* Requester, FString& OutError)
{
	OutError.Reset();
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !State || !IsValid(Requester) || Requester->GetWorld() != GetWorld())
	{
		OutError = TEXT("정거장 참가자만 종료를 요청할 수 있습니다.");
		return false;
	}
	if (Exits.Contains(Requester))
	{
		/** 같은 최종 스냅샷으로 복귀만 재시도하고 새 저장 결과를 중복 생성하지 않습니다. */
		for (auto& Entry : Exits)
		{
			if (HostController.Get() == Requester || Entry.Key.Get() == Requester)
			{
				if (APDPlayerController* Target = Cast<APDPlayerController>(Entry.Key.Get()); Target && Entry.Value.bReturnIssued)
				{
					Target->ClientReturnToMainMenu(Entry.Value.FinalCheckpoint);
				}
			}
		}
		return true;
	}
	if (!ValidateExitRequester(Requester, OutError))
	{
		return false;
	}
	UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!Flow || !Flow->ValidateMainMenuReturn(OutError))
	{
		return false;
	}
	if (HostController.Get() == Requester)
	{
		return BeginExitVote(OutError);
	}
	BeginStationExit(Requester, false);
	/** 나가기 승인 직후부터 해당 플레이어를 투표 대상에서 제외합니다. */
	AdvanceExitVote();
	return true;
}

bool APDStationGameMode::BeginExitVote(FString& OutError)
{
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!State || State->Snapshot.ExitVoteState == EPDStationExitVoteState::Voting)
	{
		OutError = TEXT("종료 투표가 이미 진행 중입니다.");
		return false;
	}
	const double Now = State->GetServerWorldTimeSeconds();
	if (Now < State->Snapshot.NextExitVoteAllowedServerTime)
	{
		OutError = TEXT("투표 취소 후 10초가 지나야 다시 요청할 수 있습니다.");
		return false;
	}
	State->Snapshot.ExitVoteId = FGuid::NewGuid();
	State->Snapshot.ExitVoteState = EPDStationExitVoteState::Voting;
	State->Snapshot.ExitVoteEndServerTime = Now + PDStationExitRules::VoteDurationSeconds;
	for (FPDStationParticipant& Participant : State->Snapshot.Participants)
	{
		Participant.ExitVoteResponse = Participant.bHost
			? EPDStationExitVoteResponse::Agree : EPDStationExitVoteResponse::Pending;
	}
	State->PublishSnapshot();
	UE_LOG(LogPDSession, Display, TEXT("Station exit vote started: Id=%s End=%.3f"),
		*State->Snapshot.ExitVoteId.ToString(), State->Snapshot.ExitVoteEndServerTime);
	AdvanceExitVote();
	return true;
}

bool APDStationGameMode::TryRespondExitVote(APlayerController* Requester, const FGuid VoteId,
	const bool bAgree, FString& OutError)
{
	if (!ValidateExitRequester(Requester, OutError))
	{
		return false;
	}
	AdvanceExitVote();
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (State->Snapshot.ExitVoteState != EPDStationExitVoteState::Voting
		|| !VoteId.IsValid() || State->Snapshot.ExitVoteId != VoteId)
	{
		OutError = TEXT("현재 진행 중인 투표에 대한 응답만 허용됩니다.");
		return false;
	}
	FPDStationParticipant* Participant = State->Snapshot.Participants.FindByPredicate([Requester](const FPDStationParticipant& Entry)
	{
		return Entry.PlayerState == Requester->PlayerState;
	});
	const EPDStationExitVoteResponse Response = bAgree ? EPDStationExitVoteResponse::Agree : EPDStationExitVoteResponse::Disagree;
	if (Participant->ExitVoteResponse == Response)
	{
		return true;
	}
	Participant->ExitVoteResponse = Response;
	if (!bAgree)
	{
		EndExitVote(EPDStationExitVoteState::Rejected, true);
	}
	else
	{
		State->PublishSnapshot();
		AdvanceExitVote();
	}
	return true;
}

bool APDStationGameMode::TryCancelExitVote(APlayerController* Requester, const FGuid VoteId, FString& OutError)
{
	if (!ValidateExitRequester(Requester, OutError))
	{
		return false;
	}
	AdvanceExitVote();
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (HostController.Get() != Requester || !VoteId.IsValid() || State->Snapshot.ExitVoteId != VoteId
		|| State->Snapshot.ExitVoteState != EPDStationExitVoteState::Voting)
	{
		OutError = TEXT("호스트만 현재 진행 중인 종료 투표를 취소할 수 있습니다.");
		return false;
	}
	EndExitVote(EPDStationExitVoteState::Cancelled, true);
	return true;
}

void APDStationGameMode::EndExitVote(const EPDStationExitVoteState Reason, const bool bApplyCooldown)
{
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!State || State->Snapshot.ExitVoteState != EPDStationExitVoteState::Voting)
	{
		return;
	}
	State->Snapshot.ExitVoteState = Reason;
	State->Snapshot.ExitVoteEndServerTime = 0.0;
	State->Snapshot.NextExitVoteAllowedServerTime = bApplyCooldown
		? State->GetServerWorldTimeSeconds() + PDStationExitRules::RetryDelaySeconds : 0.0;
	State->PublishSnapshot();
	UE_LOG(LogPDSession, Display, TEXT("Station exit vote ended: Id=%s State=%s"),
		*State->Snapshot.ExitVoteId.ToString(), *StaticEnum<EPDStationExitVoteState>()->GetNameStringByValue(static_cast<int64>(Reason)));
}

void APDStationGameMode::AdvanceExitVote()
{
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!State || State->Snapshot.ExitVoteState != EPDStationExitVoteState::Voting)
	{
		return;
	}
	if (State->Snapshot.Phase != EPDStationPhase::StationOpen || !HostController.IsValid())
	{
		EndExitVote(EPDStationExitVoteState::Invalidated, false);
		return;
	}
	/** 만료 시각 이후의 늦은 응답·이탈로 이미 만료된 투표를 승인하지 않습니다. */
	if (State->GetServerWorldTimeSeconds() >= State->Snapshot.ExitVoteEndServerTime)
	{
		EndExitVote(EPDStationExitVoteState::TimedOut, true);
		return;
	}
	if (State->AreAllExitVotesAgreed())
	{
		EndExitVote(EPDStationExitVoteState::Approved, false);
		BeginStationExit(HostController.Get(), true);
	}
}

void APDStationGameMode::BeginStationExit(APlayerController* Requester, const bool bWholeParty)
{
	APDStationGameState* State = GetGameState<APDStationGameState>();
	UPDSessionProfileSubsystem* Profiles = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionProfileSubsystem>() : nullptr;
	if (!State)
	{
		return;
	}
	/** 저장 스냅샷 생성 전에 변경 차단 상태를 공개합니다. 투표 중에는 평소 정거장 행동을 유지합니다. */
	if (bWholeParty)
	{
		State->Snapshot.Phase = EPDStationPhase::Closing;
		SetNewPlayerAdmissionOpen(false);
	}
	for (FPDStationParticipant& Participant : State->Snapshot.Participants)
	{
		if (bWholeParty || Participant.PlayerState == Requester->PlayerState)
		{
			Participant.bLeaving = true;
			Participant.bReady = false;
		}
	}
	State->PublishSnapshot();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (!bWholeParty && It->Get() != Requester)
		{
			continue;
		}
		APDPlayerController* Target = Cast<APDPlayerController>(It->Get());
		if (!Target || Exits.Contains(Target))
		{
			continue;
		}
		if (bWholeParty) Target->ClientNotifyStationExitApproved();
		FExitProgress& Progress = Exits.Add(Target);
		const APDPlayerState* Player = Target->GetPlayerState<APDPlayerState>();
		FString Error;
		if (!Profiles || !Player || !Profiles->CreateExitCheckpoint(Target->GetSessionProfileParticipantId(),
			Player->GetInventoryComponent(), Progress.FinalCheckpoint, Error))
		{
			UE_LOG(LogPDSession, Warning, TEXT("Station final checkpoint unavailable; exit continues: Player=%s Error=%s"), *Target->GetName(), *Error);
		}
	}
	UE_LOG(LogPDSession, Display, TEXT("Station exit approved: WholeParty=%d. Save completion does not block return."), bWholeParty);
}

void APDStationGameMode::AdvanceStationExits()
{
	if (Exits.IsEmpty())
	{
		return;
	}
	const APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!State)
	{
		return;
	}
	const bool bClosing = State->GetStationSnapshot().Phase == EPDStationPhase::Closing;
	for (auto& Entry : Exits)
	{
		APDPlayerController* Controller = Cast<APDPlayerController>(Entry.Key.Get());
		if (!Controller || Entry.Value.bReturnIssued)
		{
			continue;
		}
		/** 원격 복귀 RPC가 유실되지 않게 호스트는 원격 참가자의 실제 이탈까지 서버를 유지합니다. */
		if (bClosing && Controller == HostController.Get() && State->GetStationSnapshot().Participants.Num() > 1)
		{
			continue;
		}
		Entry.Value.bReturnIssued = true;
		Controller->ClientReturnToMainMenu(Entry.Value.FinalCheckpoint);
	}
}
