#include "Core/GameFlow/PDGameFlowSubsystem.h"

#if !UE_BUILD_SHIPPING

#include "PADO.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Core/Station/PDStationGameMode.h"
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
		WriteMessage(bOpen ? TEXT("New player admission opened.") : TEXT("New player admission locked."));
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
