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

	/** 비밀번호 후보를 취소합니다. 정리 중이면 정리 성공 이후 취소를 완료합니다. */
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
		WriteMessage(FString::Printf(TEXT("Station Phase=%s, Players=%d, AllReady=%s, CanStart=%s, Admission=%s"),
			*StaticEnum<EPDStationPhase>()->GetNameStringByValue(static_cast<int64>(Snapshot.Phase)),
			Snapshot.Participants.Num(), StationState->AreAllPlayersReady() ? TEXT("Yes") : TEXT("No"),
			StationState->CanHostStartRaid() ? TEXT("Yes") : TEXT("No"), Snapshot.bAdmissionOpen ? TEXT("Open") : TEXT("Closed")));
		for (const FPDStationParticipant& Participant : Snapshot.Participants)
		{
			WriteMessage(FString::Printf(TEXT("Player=%s, Host=%s, Ready=%s, ExchangeComplete=%s, Leaving=%s"),
				IsValid(Participant.PlayerState) ? *Participant.PlayerState->GetPlayerName() : TEXT("Awaiting PlayerState replication"),
				Participant.bHost ? TEXT("Yes") : TEXT("No"), Participant.bReady ? TEXT("Yes") : TEXT("No"),
				Participant.bExchangeComplete ? TEXT("Yes") : TEXT("No"), Participant.bLeaving ? TEXT("Yes") : TEXT("No")));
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
		WriteMessage(RaidMode->TryReturnPartyToStation(Error) ? TEXT("Party return requested.") : Error);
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
		WriteMessage(FString::Printf(TEXT("Raid MatchState=%s, ReplicatedPlayers=%d, Active=%s, Map=%s"),
			*State->GetMatchState().ToString(), State->PlayerArray.Num(),
			State->IsMatchInProgress() ? TEXT("Yes") : TEXT("No"), *World->GetMapName()));
		if (APDRaidGameMode* Mode = World->GetAuthGameMode<APDRaidGameMode>())
		{
			WriteMessage(FString::Printf(TEXT("Server loaded players=%d, Travelling=%d"), Mode->GetNumPlayers() - Mode->NumTravellingPlayers, Mode->NumTravellingPlayers));
		}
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
			Flow->RequestLeaveStation();
		}
	}

	/** 완료 확인만 제공합니다. 취소 정책은 후속 합의 대상입니다. */
	void ConfirmExchange(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsEmpty())
		{
			WriteMessage(TEXT("Usage: PD.Station.ExchangeComplete"));
			return;
		}
		if (APDPlayerController* Controller = GetLocalRequestController(World))
		{
			Controller->RequestConfirmStationExchange();
		}
	}

	FAutoConsoleCommandWithWorldAndArgs LeaveCommand(
		TEXT("PD.Session.Leave"), TEXT("저장 확인 후 정거장 나가기 또는 호스트 정상 종료"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&LeaveStation));
	FAutoConsoleCommandWithWorldAndArgs ExchangeCompleteCommand(
		TEXT("PD.Station.ExchangeComplete"), TEXT("본인의 정거장 교환 완료 확인"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ConfirmExchange));
	FAutoConsoleCommandWithWorldAndArgs RaidReturnCommand(
		TEXT("PD.Raid.Return"), TEXT("호스트 개발 전용 파티 귀환: PD.Raid.Return"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ReturnRaidParty));
	FAutoConsoleCommandWithWorldAndArgs RaidStatusCommand(
		TEXT("PD.Raid.Status"), TEXT("복제된 레이드 상태와 서버 로딩 인원 확인: PD.Raid.Status"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PrintRaidStatus));
	FAutoConsoleCommandWithWorldAndArgs StationReadyCommand(
		TEXT("PD.Station.Ready"), TEXT("준비 또는 준비 취소 요청: PD.Station.Ready <0|1>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetStationReady));
	FAutoConsoleCommandWithWorldAndArgs StationStartCommand(
		TEXT("PD.Station.Start"), TEXT("호스트 출격 승인 요청: PD.Station.Start"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartStationRaid));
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
		TEXT("PD.Session.CancelJoin"), TEXT("비밀번호 재입력 후보 취소"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CancelJoin));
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
