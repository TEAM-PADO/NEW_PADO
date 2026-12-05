#include "Core/GameFlow/PDGameFlowSubsystem.h"

#if !UE_BUILD_SHIPPING

#include "PADO.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Character/PDPlayerController.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "GameFramework/PlayerState.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace PDGameFlowDebug
{
	void WriteMessage(const FString& Message)
	{
		UE_LOG(LogPDSession, Display, TEXT("PD.Session: %s"), *Message);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(INDEX_NONE, 8.0f, FColor::Cyan, FString::Printf(TEXT("PD.Session: %s"), *Message));
		}
	}

	UPDGameFlowSubsystem* GetGameFlowSubsystem(UWorld* World)
	{
		return World && World->GetGameInstance()
			? World->GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>()
			: nullptr;
	}

	void CreateSession(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 2 || Args.Num() > 3)
		{
			WriteMessage(TEXT("Usage: PD.Session.Create <Public|Password> <RoomName> [Password]"));
			return;
		}

		UPDGameFlowSubsystem* GameFlow = GetGameFlowSubsystem(World);
		if (!GameFlow)
		{
			WriteMessage(TEXT("GameFlow subsystem is unavailable."));
			return;
		}

		FPDSessionSettings Settings;
		Settings.RoomName = Args[1];
		FString Password;
		if (Args[0].Equals(TEXT("Public"), ESearchCase::IgnoreCase))
		{
			if (Args.Num() != 2)
			{
				WriteMessage(TEXT("Public rooms do not accept a password."));
				return;
			}
		}
		else if (Args[0].Equals(TEXT("Password"), ESearchCase::IgnoreCase))
		{
			if (Args.Num() != 3 || !PDSessionAccess::IsValidPasswordFormat(Args[2]))
			{
				WriteMessage(TEXT("Password rooms require a 4-16 character alphanumeric password."));
				return;
			}

			Settings.Visibility = EPDSessionVisibility::PasswordProtected;
			Password = Args[2];
		}
		else
		{
			WriteMessage(TEXT("Room type must be Public or Password."));
			return;
		}

		GameFlow->RequestCreateStationSession(Settings, Password);
		WriteMessage(FString::Printf(TEXT("Requested %s session '%s'."), *Args[0], *Settings.RoomName));
	}

	void FindSessions(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Session.Find"));
			return;
		}

		UPDGameFlowSubsystem* GameFlow = GetGameFlowSubsystem(World);
		if (!GameFlow)
		{
			WriteMessage(TEXT("GameFlow subsystem is unavailable."));
			return;
		}

		GameFlow->RequestFindSessions(FPDSessionSettings().ProductId);
		WriteMessage(TEXT("Requested session search. Results are written to the Output Log."));
	}

	void ListSessions(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Session.List"));
			return;
		}

		const UPDGameFlowSubsystem* GameFlow = GetGameFlowSubsystem(World);
		if (!GameFlow)
		{
			WriteMessage(TEXT("GameFlow subsystem is unavailable."));
			return;
		}

		const TArray<FPDSessionEntry>& Sessions = GameFlow->GetDebugLastFoundSessions();
		if (Sessions.IsEmpty())
		{
			WriteMessage(TEXT("No cached search results. Run PD.Session.Find first."));
			return;
		}

		for (int32 Index = 0; Index < Sessions.Num(); ++Index)
		{
			const FPDSessionEntry& Session = Sessions[Index];
			WriteMessage(FString::Printf(TEXT("[%d] %s | %d/%d | Password: %s"),
				Index,
				*Session.RoomName,
				Session.CurrentPlayers,
				Session.MaxPlayers,
				Session.bRequiresPassword ? TEXT("Yes") : TEXT("No")));
		}
	}

	void JoinSession(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1 || Args.Num() > 2 || !Args[0].IsNumeric())
		{
			WriteMessage(TEXT("Usage: PD.Session.Join <SearchIndex> [Password]"));
			return;
		}

		UPDGameFlowSubsystem* GameFlow = GetGameFlowSubsystem(World);
		if (!GameFlow)
		{
			WriteMessage(TEXT("GameFlow subsystem is unavailable."));
			return;
		}

		const int32 SessionIndex = FCString::Atoi(*Args[0]);
		const TArray<FPDSessionEntry>& Sessions = GameFlow->GetDebugLastFoundSessions();
		if (!Sessions.IsValidIndex(SessionIndex))
		{
			WriteMessage(TEXT("Search index is invalid. Run PD.Session.Find first."));
			return;
		}

		const FPDSessionEntry Session = Sessions[SessionIndex];
		GameFlow->RequestJoinStation(Session);
		if (Session.bRequiresPassword)
		{
			if (Args.Num() == 2)
			{
				GameFlow->SubmitPendingJoinPassword(Args[1]);
			}
			else
			{
				WriteMessage(TEXT("Password is required. Run PD.Session.Password <Password>."));
			}
		}
	}

	void SubmitPassword(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() != 1)
		{
			WriteMessage(TEXT("Usage: PD.Session.Password <Password>"));
			return;
		}

		UPDGameFlowSubsystem* GameFlow = GetGameFlowSubsystem(World);
		if (!GameFlow)
		{
			WriteMessage(TEXT("GameFlow subsystem is unavailable."));
			return;
		}

		GameFlow->SubmitPendingJoinPassword(Args[0]);
	}

	void SetAdmission(const TArray<FString>& Args, UWorld* World, const bool bOpen)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(bOpen ? TEXT("Usage: PD.Session.Unlock") : TEXT("Usage: PD.Session.Lock"));
			return;
		}

		APDStationGameMode* StationGameMode = World ? Cast<APDStationGameMode>(World->GetAuthGameMode()) : nullptr;
		if (!StationGameMode)
		{
			WriteMessage(TEXT("This command must run on a station host using APDStationGameMode."));
			return;
		}

		StationGameMode->SetNewPlayerAdmissionOpen(bOpen);
		WriteMessage(StationGameMode->IsNewPlayerAdmissionOpen() ? TEXT("New player admission opened.") : TEXT("New player admission locked."));
	}

	/** 실패한 참가 세션의 정리를 명시적으로 재시도합니다. */
	void RetryJoinCleanup(const TArray<FString>& Args, UWorld* World)
	{
		if (UPDGameFlowSubsystem* Flow = GetGameFlowSubsystem(World); Flow && Args.IsEmpty())
		{
			Flow->RetryFailedJoinCleanup();
		}
		else
		{
			WriteMessage(TEXT("Usage: PD.Session.RetryJoinCleanup"));
		}
	}

	/** 데이터 선택·비밀번호 후보를 취소합니다. 정리 중이면 정리 성공 이후 취소를 완료합니다. */
	void CancelJoin(const TArray<FString>& Args, UWorld* World)
	{
		if (UPDGameFlowSubsystem* Flow = GetGameFlowSubsystem(World); Flow && Args.IsEmpty())
		{
			Flow->CancelPendingJoin();
		}
		else
		{
			WriteMessage(TEXT("Usage: PD.Session.CancelJoin"));
		}
	}

	/** UI 연결 전에도 데이터 선택을 기다리는 기존 참가 요청을 명시적으로 계속합니다. */
	void ContinueJoin(const TArray<FString>& Args, UWorld* World)
	{
		if (UPDGameFlowSubsystem* Flow = GetGameFlowSubsystem(World); Flow && Args.IsEmpty())
		{
			Flow->ContinuePendingJoin();
		}
		else
		{
			WriteMessage(TEXT("Usage: PD.Session.ContinueJoin"));
		}
	}

	void LockAdmission(const TArray<FString>& Args, UWorld* World)
	{
		SetAdmission(Args, World, false);
	}

	void UnlockAdmission(const TArray<FString>& Args, UWorld* World)
	{
		SetAdmission(Args, World, true);
	}

	void PrintStatus(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Session.Status"));
			return;
		}

		UPDGameFlowSubsystem* GameFlow = GetGameFlowSubsystem(World);
		UPDSessionSubsystem* SessionSubsystem = World && World->GetGameInstance()
			? World->GetGameInstance()->GetSubsystem<UPDSessionSubsystem>()
			: nullptr;
		if (!GameFlow || !SessionSubsystem)
		{
			WriteMessage(TEXT("Required session subsystems are unavailable."));
			return;
		}

		const UEnum* FlowStateEnum = StaticEnum<EPDGameFlowState>();
		const FString FlowStateName = FlowStateEnum
			? FlowStateEnum->GetNameStringByValue(static_cast<int64>(GameFlow->GetFlowState()))
			: TEXT("Unknown");
		const UNetDriver* NetDriver = World ? World->GetNetDriver() : nullptr;
		const FString NetDriverName = NetDriver ? NetDriver->GetClass()->GetName() : TEXT("None");
		WriteMessage(FString::Printf(TEXT("Flow=%s, ActiveSession=%s, PendingJoin=%s, PasswordRoom=%s, NetDriver=%s, Listening=%s"),
			*FlowStateName,
			SessionSubsystem->HasActiveSession() ? TEXT("Yes") : TEXT("No"),
			GameFlow->HasPendingJoin() ? TEXT("Yes") : TEXT("No"),
			SessionSubsystem->IsActiveSessionPasswordProtected() ? TEXT("Yes") : TEXT("No"),
			*NetDriverName,
			NetDriver && NetDriver->IsServer() ? TEXT("Yes") : TEXT("No")));
	}

	void DestroySession(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Session.Destroy"));
			return;
		}

		UPDSessionSubsystem* SessionSubsystem = World && World->GetGameInstance()
			? World->GetGameInstance()->GetSubsystem<UPDSessionSubsystem>()
			: nullptr;
		if (!SessionSubsystem)
		{
			WriteMessage(TEXT("Session subsystem is unavailable."));
			return;
		}

		SessionSubsystem->DestroySession();
		WriteMessage(TEXT("Requested session destruction. This command does not return players to the personal base."));
	}

	/** Seamless 전환 후 컨트롤러 순서와 관계없이 본인의 요청 대상을 찾습니다. */
	APDPlayerController* GetLocalRequestController(UWorld* World)
	{
		const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
		return Instance ? Cast<APDPlayerController>(Instance->GetFirstLocalPlayerController(World)) : nullptr;
	}

	/** 준비 요청은 실제 UI와 같은 소유 컨트롤러 서버 RPC를 사용합니다. */
	void SetStationReady(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() != 1 || (Args[0] != TEXT("0") && Args[0] != TEXT("1")))
		{
			WriteMessage(TEXT("Usage: PD.Station.Ready <0|1>"));
			return;
		}
		APDPlayerController* Controller = GetLocalRequestController(World);
		if (Controller)
		{
			Controller->RequestSetStationReady(Args[0] == TEXT("1"));
		}
		else
		{
			WriteMessage(TEXT("Station requests require APDPlayerController or a derived Blueprint."));
		}
	}

	/** 새 UI 없이도 같은 소유자 RPC로 지역 ID 선택과 서버 거절을 시험합니다. */
	void SelectStationRegion(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() != 1)
		{
			WriteMessage(TEXT("Usage: PD.Station.Region <RegionId>"));
			return;
		}
		if (APDPlayerController* Controller = GetLocalRequestController(World))
		{
			Controller->RequestSelectStationRegion(FName(*Args[0]));
		}
	}

	/** UI와 같은 출격 요청으로 전원 준비 검증 후 레이드 이동을 진행합니다. */
	void StartStationRaid(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Station.Start"));
			return;
		}
		APDPlayerController* Controller = GetLocalRequestController(World);
		if (Controller)
		{
			Controller->RequestStartStationRaid();
		}
		else
		{
			WriteMessage(TEXT("Station requests require APDPlayerController or a derived Blueprint."));
		}
	}

	/** 클라이언트에서 실제 복제된 명단과 준비 판정 결과를 확인합니다. */
	void PrintStationStatus(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Station.Status"));
			return;
		}
		const APDStationGameState* StationState = World ? World->GetGameState<APDStationGameState>() : nullptr;
		if (!StationState)
		{
			WriteMessage(TEXT("The current world requires APDStationGameState."));
			return;
		}
		const FPDStationSnapshot Snapshot = StationState->GetStationSnapshot();
		WriteMessage(FString::Printf(TEXT("SelectedRegion=%s"), *Snapshot.SelectedRegionId.ToString()));
		for (const FPDStationRegionState& Region : Snapshot.Regions)
		{
			WriteMessage(FString::Printf(TEXT("Region=%s Name=%s Available=%d Access=%s Blocked=%d"),
				*Region.Access.RegionId.ToString(), *Region.DisplayName.ToString(), Region.bIsAvailable,
				*StaticEnum<EPDRegionAccessCode>()->GetNameStringByValue(static_cast<int64>(Region.Access.Code)), Region.Access.BlockedPlayers.Num()));
		}
		WriteMessage(FString::Printf(TEXT("Station Phase=%s, Players=%d, AllReady=%s, CanStart=%s, Admission=%s"),
			*StaticEnum<EPDStationPhase>()->GetNameStringByValue(static_cast<int64>(Snapshot.Phase)),
			Snapshot.Participants.Num(), StationState->AreAllPlayersReady() ? TEXT("Yes") : TEXT("No"),
			StationState->CanHostStartRaid() ? TEXT("Yes") : TEXT("No"), Snapshot.bAdmissionOpen ? TEXT("Open") : TEXT("Closed")));
		WriteMessage(FString::Printf(TEXT("ExitVote Id=%s State=%s Remaining=%.1f RetryRemaining=%.1f"),
			*Snapshot.ExitVoteId.ToString(), *StaticEnum<EPDStationExitVoteState>()->GetNameStringByValue(static_cast<int64>(Snapshot.ExitVoteState)),
			StationState->GetExitVoteRemainingSeconds(), StationState->GetExitVoteRetryRemainingSeconds()));
		for (const FPDStationParticipant& Participant : Snapshot.Participants)
		{
			WriteMessage(FString::Printf(TEXT("Player=%s, Host=%s, Ready=%s, ExitVoteResponse=%s, Leaving=%s, InCamp=%s"),
				IsValid(Participant.PlayerState) ? *Participant.PlayerState->GetPlayerName() : TEXT("Awaiting PlayerState replication"),
				Participant.bHost ? TEXT("Yes") : TEXT("No"), Participant.bReady ? TEXT("Yes") : TEXT("No"),
				*StaticEnum<EPDStationExitVoteResponse>()->GetNameStringByValue(static_cast<int64>(Participant.ExitVoteResponse)),
				Participant.bLeaving ? TEXT("Yes") : TEXT("No"),
				StationState->IsPlayerInCamp(Participant.PlayerState) ? TEXT("Yes") : TEXT("No")));
		}
	}

	/** 서버의 임시 결과 흐름으로 파티 전체를 귀환시키며 저장 처리는 포함하지 않습니다. */
	void ReturnRaidParty(const TArray<FString>& Args, UWorld* World)
	{
		APDRaidGameMode* RaidMode = World ? World->GetAuthGameMode<APDRaidGameMode>() : nullptr;
		if (!Args.IsEmpty() || !RaidMode)
		{
			WriteMessage(TEXT("Usage: PD.Raid.Return (active raid host only)"));
			return;
		}
		FString Error;
		WriteMessage(RaidMode->TryEndRaidWithFailure(Error) ? TEXT("Raid unresolved players failed; party return requested.") : Error);
	}

	/** 호스트 콘솔에서 로컬 플레이어 또는 지정 PlayerId를 탈출구 진입 대상으로 찾습니다. */
	APlayerState* FindRaidDebugPlayer(UWorld* World, const TArray<FString>& Args, const int32 PlayerIdArgument)
	{
		if (!World)
		{
			return nullptr;
		}
		if (Args.IsValidIndex(PlayerIdArgument))
		{
			if (!Args[PlayerIdArgument].IsNumeric())
			{
				return nullptr;
			}
			const int32 PlayerId = FCString::Atoi(*Args[PlayerIdArgument]);
			const AGameStateBase* GameState = World->GetGameState();
			const TObjectPtr<APlayerState>* Found = GameState
				? GameState->PlayerArray.FindByPredicate([PlayerId](const APlayerState* PlayerState)
			{
				return IsValid(PlayerState) && PlayerState->GetPlayerId() == PlayerId;
			}) : nullptr;
			return Found ? Found->Get() : nullptr;
		}
		const APDPlayerController* Controller = GetLocalRequestController(World);
		return Controller ? Controller->PlayerState : nullptr;
	}

	/** 레벨 탈출구 연결 전 서버 권한 진입 판정을 시험합니다. */
	void EnterRaidExtraction(const TArray<FString>& Args, UWorld* World)
	{
		APDRaidGameMode* RaidMode = World ? World->GetAuthGameMode<APDRaidGameMode>() : nullptr;
		APlayerState* PlayerState = FindRaidDebugPlayer(World, Args, 1);
		if (!RaidMode || Args.IsEmpty() || Args.Num() > 2 || !PlayerState)
		{
			WriteMessage(TEXT("Usage: PD.Raid.Extraction.Enter <ExitId> [PlayerId] (active raid host only)"));
			return;
		}
		const FName ExitId(*Args[0]);
		constexpr float DebugDurationSeconds = 5.0f;
		const APDRaidGameState* RaidState = World->GetGameState<APDRaidGameState>();
		const double EndServerTime = RaidState
			? RaidState->GetServerWorldTimeSeconds() + DebugDurationSeconds : 0.0;
		WriteMessage(RaidMode->NotifyExtractionEntered(
			PlayerState, ExitId, DebugDurationSeconds, EndServerTime)
			? FString::Printf(TEXT("Extraction wait started: Player=%d Exit=%s"), PlayerState->GetPlayerId(), *ExitId.ToString())
			: TEXT("Extraction enter was rejected. Check raid status and server log."));
	}

	/** 레벨 탈출구 연결 전 서버 권한 이탈·초기화 판정을 시험합니다. */
	void ExitRaidExtraction(const TArray<FString>& Args, UWorld* World)
	{
		APDRaidGameMode* RaidMode = World ? World->GetAuthGameMode<APDRaidGameMode>() : nullptr;
		APlayerState* PlayerState = FindRaidDebugPlayer(World, Args, 1);
		if (!RaidMode || Args.IsEmpty() || Args.Num() > 2 || !PlayerState)
		{
			WriteMessage(TEXT("Usage: PD.Raid.Extraction.Exit <ExitId> [PlayerId] (active raid host only)"));
			return;
		}
		const FName ExitId(*Args[0]);
		WriteMessage(RaidMode->NotifyExtractionExited(PlayerState, ExitId)
			? FString::Printf(TEXT("Extraction wait cancelled: Player=%d Exit=%s"), PlayerState->GetPlayerId(), *ExitId.ToString())
			: TEXT("Extraction exit was rejected. Check the active ExitId."));
	}

	/** 실제 탈출구 Delegate 없이 서버 권한 체류 완료 판정을 시험합니다. */
	void CompleteRaidExtractionStay(const TArray<FString>& Args, UWorld* World)
	{
		APDRaidGameMode* RaidMode = World ? World->GetAuthGameMode<APDRaidGameMode>() : nullptr;
		APlayerState* PlayerState = FindRaidDebugPlayer(World, Args, 1);
		if (!RaidMode || Args.IsEmpty() || Args.Num() > 2 || !PlayerState)
		{
			WriteMessage(TEXT("Usage: PD.Raid.Extraction.Complete <ExitId> [PlayerId] (active raid host only)"));
			return;
		}
		const FName ExitId(*Args[0]);
		WriteMessage(RaidMode->NotifyExtractionStayCompleted(PlayerState, ExitId)
			? FString::Printf(TEXT("Extraction stay completed: Player=%d Exit=%s"), PlayerState->GetPlayerId(), *ExitId.ToString())
			: TEXT("Extraction completion was rejected. Check the active ExitId."));
	}

	/** 복제된 매치 단계와 서버 로딩 집계를 확인합니다. */
	void PrintRaidStatus(const TArray<FString>& Args, UWorld* World)
	{
		const APDRaidGameState* State = World ? World->GetGameState<APDRaidGameState>() : nullptr;
		if (!Args.IsEmpty() || !State)
		{
			WriteMessage(TEXT("Usage: PD.Raid.Status (raid world only)"));
			return;
		}
		WriteMessage(FString::Printf(TEXT("Raid MatchState=%s, ReplicatedPlayers=%d, Active=%s, Closing=%d, StartSavePending=%d, RaidId=%s, Map=%s"),
			*State->GetMatchState().ToString(), State->PlayerArray.Num(),
			State->IsMatchInProgress() ? TEXT("Yes") : TEXT("No"), State->IsRaidClosing(), State->IsRaidStartPending(),
			*State->GetRaidId().ToString(), *World->GetMapName()));
		if (APDRaidGameMode* Mode = World->GetAuthGameMode<APDRaidGameMode>())
		{
			WriteMessage(FString::Printf(TEXT("Server loaded players=%d, Travelling=%d"), Mode->GetNumPlayers() - Mode->NumTravellingPlayers, Mode->NumTravellingPlayers));
		}
		for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
		{
			WriteMessage(FString::Printf(TEXT("Player=%s Id=%d State=%s Leaving=%d Exit=%s Duration=%.2f End=%.3f"),
				*GetNameSafe(Participant.PlayerState),
				IsValid(Participant.PlayerState) ? Participant.PlayerState->GetPlayerId() : INDEX_NONE,
				*StaticEnum<EPDRaidParticipantState>()->GetNameStringByValue(static_cast<int64>(Participant.State)),
				Participant.bLeaving,
				*Participant.ExtractionId.ToString(), Participant.ExtractionDurationSeconds,
				Participant.ExtractionEndServerTime));
		}
		// 지도에 그리는 팀원 위치는 서버가 만들어 복제한다. 클라이언트에서 실행하면 받은 값을 본다.
		for (const FPDRaidMapPosition& Position : State->GetRaidMapPositions())
		{
			WriteMessage(FString::Printf(TEXT("MapPosition Player=%s LifeState=%s Location=%s"),
				*GetNameSafe(Position.PlayerState),
				*StaticEnum<EPDLifeState>()->GetNameStringByValue(static_cast<int64>(Position.LifeState)),
				*FVector(Position.Location).ToCompactString()));
		}
	}

	/** 서버에서 대상 플레이어에게 체력을 넘는 피해를 줘 기절(팀원이 없는 맵이면 사망)시킵니다. 기절 표시 복제를 시험합니다. */
	void DownRaidPlayer(const TArray<FString>& Args, UWorld* World)
	{
		const bool bAuthority = World && World->GetAuthGameMode<APDRaidGameMode>();
		const APlayerState* PlayerState = bAuthority && Args.Num() <= 1 ? FindRaidDebugPlayer(World, Args, 0) : nullptr;
		APDCharacterBase* Character = PlayerState ? PlayerState->GetPawn<APDCharacterBase>() : nullptr;
		UPDAbilitySystemComponent* AbilitySystem = Character ? Character->GetPDAbilitySystemComponent() : nullptr;
		if (!AbilitySystem)
		{
			WriteMessage(TEXT("Usage: PD.Raid.Down [PlayerId] (raid host only, player needs a pawn)"));
			return;
		}
		constexpr float DebugDownDamage = 100000.0f;
		UPDGE_Damage::ApplyDamage(*AbilitySystem, *AbilitySystem, DebugDownDamage, Character);
		const UPDHealthComponent* Health = Character->GetHealthComponent();
		WriteMessage(FString::Printf(TEXT("Down requested: Player=%d LifeState=%s"), PlayerState->GetPlayerId(),
			Health ? *StaticEnum<EPDLifeState>()->GetNameStringByValue(static_cast<int64>(Health->GetLifeState())) : TEXT("None")));
	}

	/** 실제 UI 진입점으로 본인 이탈 또는 호스트 종료를 요청합니다. */
	void LeaveStation(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Session.Leave"));
			return;
		}
		if (UPDGameFlowSubsystem* Flow = GetGameFlowSubsystem(World))
		{
			Flow->RequestLeaveSession();
		}
	}

	/** UI와 같은 현재 투표 ID로 응답하며 선택한 과거 ID의 거절도 시험합니다. */
	void RespondExitVote(const TArray<FString>& Args, UWorld* World)
	{
		const APDStationGameState* State = World ? World->GetGameState<APDStationGameState>() : nullptr;
		if (!State || Args.IsEmpty() || Args.Num() > 2 || (Args[0] != TEXT("0") && Args[0] != TEXT("1")))
		{
			WriteMessage(TEXT("Usage: PD.Station.ExitVote <0|1> [VoteId]"));
			return;
		}
		FGuid VoteId = State->GetStationSnapshot().ExitVoteId;
		if (Args.Num() == 2 && !FGuid::Parse(Args[1], VoteId))
		{
			WriteMessage(TEXT("Invalid VoteId."));
			return;
		}
		if (APDPlayerController* Controller = GetLocalRequestController(World))
		{
			Controller->RequestRespondStationExitVote(VoteId, Args[0] == TEXT("1"));
		}
	}

	/** 호스트의 현재 투표 취소를 실제 소유자 RPC로 요청합니다. */
	void CancelExitVote(const TArray<FString>& Args, UWorld* World)
	{
		const APDStationGameState* State = World ? World->GetGameState<APDStationGameState>() : nullptr;
		if (!Args.IsEmpty() || !State)
		{
			WriteMessage(TEXT("Usage: PD.Station.ExitVote.Cancel"));
			return;
		}
		if (APDPlayerController* Controller = GetLocalRequestController(World))
		{
			Controller->RequestCancelStationExitVote(State->GetStationSnapshot().ExitVoteId);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs LeaveCommand(
		TEXT("PD.Session.Leave"), TEXT("정거장 나가기·종료 투표 또는 레이드 개인 이탈·호스트 전체 종료"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&LeaveStation));
	FAutoConsoleCommandWithWorldAndArgs ExitVoteCommand(
		TEXT("PD.Station.ExitVote"), TEXT("현재 종료 투표 응답: PD.Station.ExitVote <0|1> [VoteId]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RespondExitVote));
	FAutoConsoleCommandWithWorldAndArgs CancelExitVoteCommand(
		TEXT("PD.Station.ExitVote.Cancel"), TEXT("호스트 종료 투표 취소"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CancelExitVote));
	FAutoConsoleCommandWithWorldAndArgs RaidReturnCommand(
		TEXT("PD.Raid.Return"), TEXT("호스트 개발 전용 귀환: 미탈출자를 실패 처리한 뒤 정거장으로 이동"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ReturnRaidParty));
	FAutoConsoleCommandWithWorldAndArgs RaidStatusCommand(
		TEXT("PD.Raid.Status"), TEXT("복제된 레이드 상태와 서버 로딩 인원 확인: PD.Raid.Status"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PrintRaidStatus));
	FAutoConsoleCommandWithWorldAndArgs RaidDownCommand(
		TEXT("PD.Raid.Down"), TEXT("호스트 개발 전용 기절 시험: PD.Raid.Down [PlayerId]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DownRaidPlayer));
	FAutoConsoleCommandWithWorldAndArgs RaidExtractionEnterCommand(
		TEXT("PD.Raid.Extraction.Enter"), TEXT("탈출구 진입 시험: PD.Raid.Extraction.Enter <ExitId> [PlayerId]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&EnterRaidExtraction));
	FAutoConsoleCommandWithWorldAndArgs RaidExtractionExitCommand(
		TEXT("PD.Raid.Extraction.Exit"), TEXT("탈출구 이탈 시험: PD.Raid.Extraction.Exit <ExitId> [PlayerId]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ExitRaidExtraction));
	FAutoConsoleCommandWithWorldAndArgs RaidExtractionCompleteCommand(
		TEXT("PD.Raid.Extraction.Complete"), TEXT("탈출구 체류 완료 시험: PD.Raid.Extraction.Complete <ExitId> [PlayerId]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CompleteRaidExtractionStay));
	FAutoConsoleCommandWithWorldAndArgs StationReadyCommand(
		TEXT("PD.Station.Ready"), TEXT("준비 또는 준비 취소 요청: PD.Station.Ready <0|1>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetStationReady));
	FAutoConsoleCommandWithWorldAndArgs StationStartCommand(
		TEXT("PD.Station.Start"), TEXT("호스트 출격 승인 요청: PD.Station.Start"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartStationRaid));
	FAutoConsoleCommandWithWorldAndArgs StationRegionCommand(
		TEXT("PD.Station.Region"), TEXT("호스트 지역 선택 요청: PD.Station.Region <RegionId>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SelectStationRegion));
	FAutoConsoleCommandWithWorldAndArgs StationStatusCommand(
		TEXT("PD.Station.Status"), TEXT("복제된 정거장 상태 확인: PD.Station.Status"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PrintStationStatus));

	FAutoConsoleCommandWithWorldAndArgs CreateCommand(
		TEXT("PD.Session.Create"),
		TEXT("Creates a session. Usage: PD.Session.Create <Public|Password> <RoomName> [Password]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CreateSession));
	FAutoConsoleCommandWithWorldAndArgs FindCommand(
		TEXT("PD.Session.Find"),
		TEXT("Searches PADO sessions. Usage: PD.Session.Find"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FindSessions));
	FAutoConsoleCommandWithWorldAndArgs ListCommand(
		TEXT("PD.Session.List"),
		TEXT("Lists cached search results. Usage: PD.Session.List"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ListSessions));
	FAutoConsoleCommandWithWorldAndArgs JoinCommand(
		TEXT("PD.Session.Join"),
		TEXT("Joins a result. Usage: PD.Session.Join <SearchIndex> [Password]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&JoinSession));
	FAutoConsoleCommandWithWorldAndArgs PasswordCommand(
		TEXT("PD.Session.Password"),
		TEXT("Submits a pending room password. Usage: PD.Session.Password <Password>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SubmitPassword));
	FAutoConsoleCommandWithWorldAndArgs RetryJoinCleanupCommand(
		TEXT("PD.Session.RetryJoinCleanup"), TEXT("참가 실패 후 로컬 세션 정리 재시도"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RetryJoinCleanup));
	FAutoConsoleCommandWithWorldAndArgs CancelJoinCommand(
		TEXT("PD.Session.CancelJoin"), TEXT("데이터 선택·비밀번호 재입력 후보 취소"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CancelJoin));
	FAutoConsoleCommandWithWorldAndArgs ContinueJoinCommand(
		TEXT("PD.Session.ContinueJoin"), TEXT("데이터 선택 완료 후 참가 계속: PD.Session.ContinueJoin"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ContinueJoin));
	FAutoConsoleCommandWithWorldAndArgs LockCommand(
		TEXT("PD.Session.Lock"),
		TEXT("Locks new station admissions. Usage: PD.Session.Lock"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&LockAdmission));
	FAutoConsoleCommandWithWorldAndArgs UnlockCommand(
		TEXT("PD.Session.Unlock"),
		TEXT("Opens new station admissions. Usage: PD.Session.Unlock"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&UnlockAdmission));
	FAutoConsoleCommandWithWorldAndArgs StatusCommand(
		TEXT("PD.Session.Status"),
		TEXT("Prints PADO session flow status. Usage: PD.Session.Status"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PrintStatus));
	FAutoConsoleCommandWithWorldAndArgs DestroyCommand(
		TEXT("PD.Session.Destroy"),
		TEXT("Destroys the local session. Usage: PD.Session.Destroy"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DestroySession));
}

#endif
