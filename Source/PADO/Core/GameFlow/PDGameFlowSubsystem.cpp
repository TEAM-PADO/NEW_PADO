#include "Core/GameFlow/PDGameFlowSubsystem.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UObjectGlobals.h"

void UPDGameFlowSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Collection.InitializeDependency<UPDSessionSubsystem>();
	SessionSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionSubsystem>() : nullptr;
	if (!SessionSubsystem)
	{
		UE_LOG(LogPDSession, Error, TEXT("PDGameFlowSubsystem: PDSessionSubsystem is unavailable."));
		return;
	}

	SessionSubsystem->OnCreateComplete.AddDynamic(this, &ThisClass::HandleCreateSessionComplete);
	SessionSubsystem->OnJoinComplete.AddDynamic(this, &ThisClass::HandleJoinSessionComplete);
	SessionSubsystem->OnFindComplete.AddDynamic(this, &ThisClass::HandleFindSessionsComplete);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
	if (GEngine)
	{
		TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &ThisClass::HandleTravelFailure);
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddUObject(this, &ThisClass::HandleNetworkFailure);
	}
}

void UPDGameFlowSubsystem::Deinitialize()
{
	if (SessionSubsystem)
	{
		SessionSubsystem->OnCreateComplete.RemoveDynamic(this, &ThisClass::HandleCreateSessionComplete);
		SessionSubsystem->OnJoinComplete.RemoveDynamic(this, &ThisClass::HandleJoinSessionComplete);
		SessionSubsystem->OnFindComplete.RemoveDynamic(this, &ThisClass::HandleFindSessionsComplete);
	}

	if (PostLoadMapHandle.IsValid())
	{
		FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
		PostLoadMapHandle.Reset();
	}

	if (GEngine && TravelFailureHandle.IsValid())
	{
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
		TravelFailureHandle.Reset();
	}

	if (GEngine && NetworkFailureHandle.IsValid())
	{
		GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
		NetworkFailureHandle.Reset();
	}

	SessionSubsystem = nullptr;
	Super::Deinitialize();
}

void UPDGameFlowSubsystem::RequestCreateStationSession(const FPDSessionSettings& Settings, const FString& Password)
{
	if (!CanBeginSessionOperation())
	{
		FailFlow(TEXT("A session flow operation is already in progress."));
		return;
	}

	if (GetConfiguredMapPackageName(true).IsEmpty())
	{
		FailFlow(TEXT("Station map is not configured. Set Project Settings > Game > PADO Game Flow."));
		return;
	}

	SetFlowState(EPDGameFlowState::CreatingSession);
	SessionSubsystem->CreateSession(Settings, Password);
}

void UPDGameFlowSubsystem::RequestFindSessions(const FString& ProductId, const int32 MaxResults)
{
	if (!CanBeginSessionOperation())
	{
		FailFlow(TEXT("A session flow operation is already in progress."));
		return;
	}

	SetFlowState(EPDGameFlowState::SearchingSessions);
	SessionSubsystem->FindSessions(ProductId, MaxResults);
}

void UPDGameFlowSubsystem::RequestJoinStation(const FPDSessionEntry& Session)
{
	if (!CanBeginSessionOperation())
	{
		FailFlow(TEXT("A session flow operation is already in progress."));
		return;
	}

	if (!Session.SessionResult.OnlineResult.IsValid())
	{
		FailFlow(TEXT("The selected session is invalid or has expired."));
		return;
	}

	if (Session.bRequiresPassword)
	{
		PendingJoin.Session = Session;
		bHasPendingJoin = true;
		SetFlowState(EPDGameFlowState::AwaitingPassword);
		OnPasswordRequired.Broadcast(PendingJoin);
		return;
	}

	SetFlowState(EPDGameFlowState::JoiningSession);
	SessionSubsystem->JoinSession(Session.SessionResult);
}

void UPDGameFlowSubsystem::SubmitPendingJoinPassword(const FString& Password)
{
	if (!bHasPendingJoin || FlowState != EPDGameFlowState::AwaitingPassword)
	{
		OnPasswordRejected.Broadcast(TEXT("There is no pending password-protected session to join."));
		return;
	}

	if (!PDSessionAccess::IsValidPasswordFormat(Password))
	{
		OnPasswordRejected.Broadcast(TEXT("Password must be 4-16 alphanumeric characters."));
		return;
	}

	PendingJoinPassword = Password;
	SetFlowState(EPDGameFlowState::JoiningSession);
	SessionSubsystem->JoinSession(PendingJoin.Session.SessionResult);
}

void UPDGameFlowSubsystem::CancelPendingJoin()
{
	if (!bHasPendingJoin)
	{
		return;
	}

	ClearPendingJoin();
	SetFlowState(EPDGameFlowState::PersonalBase);
}

void UPDGameFlowSubsystem::HandleCreateSessionComplete(const bool bSuccess, const FString& Error)
{
	if (FlowState != EPDGameFlowState::CreatingSession)
	{
		return;
	}

	if (!bSuccess)
	{
		FailFlow(Error.IsEmpty() ? TEXT("Unable to create the session.") : Error);
		return;
	}

	TravelHostToStation();
}

void UPDGameFlowSubsystem::HandleJoinSessionComplete(const bool bSuccess, const FString& ConnectString)
{
	if (FlowState != EPDGameFlowState::JoiningSession)
	{
		return;
	}

	if (!bSuccess)
	{
		ClearPendingJoin();
		FailFlow(ConnectString.IsEmpty() ? TEXT("Unable to join the session.") : ConnectString);
		return;
	}

	FString Password = MoveTemp(PendingJoinPassword);
	ClearPendingJoin();
	TravelClientToStation(ConnectString, Password);
}

void UPDGameFlowSubsystem::HandleFindSessionsComplete(const bool bSuccess, const TArray<FPDSessionEntry>& Sessions)
{
	if (FlowState != EPDGameFlowState::SearchingSessions)
	{
		return;
	}

	SetFlowState(EPDGameFlowState::PersonalBase);

#if !UE_BUILD_SHIPPING
	DebugLastFoundSessions = Sessions;
	UE_LOG(LogPDSession, Display, TEXT("PD.Session.Find: %d session(s) found."), Sessions.Num());
	for (int32 Index = 0; Index < Sessions.Num(); ++Index)
	{
		const FPDSessionEntry& Session = Sessions[Index];
		UE_LOG(LogPDSession, Display, TEXT("  [%d] %s | Host: %s | %d/%d | Password: %s"),
			Index,
			*Session.RoomName,
			*Session.HostName,
			Session.CurrentPlayers,
			Session.MaxPlayers,
			Session.bRequiresPassword ? TEXT("Yes") : TEXT("No"));
	}
#endif

	OnSessionSearchComplete.Broadcast(bSuccess, Sessions);
}

void UPDGameFlowSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (!LoadedWorld || LoadedWorld != GetWorld())
	{
		return;
	}

	const FString LoadedMapPackage = LoadedWorld->GetOutermost()->GetName();
	if (LoadedMapPackage == GetConfiguredMapPackageName(true))
	{
		SetFlowState(EPDGameFlowState::Station);
	}
	else if (LoadedMapPackage == GetConfiguredMapPackageName(false))
	{
		SetFlowState(EPDGameFlowState::PersonalBase);
	}
}

void UPDGameFlowSubsystem::HandleTravelFailure(UWorld* FailedWorld, ETravelFailure::Type, const FString& Error)
{
	if (FlowState == EPDGameFlowState::TravelingToStation && FailedWorld == GetWorld())
	{
		FailFlow(Error.IsEmpty() ? TEXT("Travel to the station failed.") : Error);
	}
}

void UPDGameFlowSubsystem::HandleNetworkFailure(UWorld* FailedWorld, UNetDriver*, ENetworkFailure::Type, const FString& Error)
{
	if (FlowState == EPDGameFlowState::TravelingToStation && FailedWorld == GetWorld())
	{
		FailFlow(Error.IsEmpty() ? TEXT("Connection to the station failed.") : Error);
	}
}

bool UPDGameFlowSubsystem::CanBeginSessionOperation() const
{
	return SessionSubsystem && !SessionSubsystem->IsOperationInProgress()
		&& FlowState == EPDGameFlowState::PersonalBase;
}

APlayerController* UPDGameFlowSubsystem::GetLocalPlayerController() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const ULocalPlayer* LocalPlayer = GameInstance ? GameInstance->GetFirstGamePlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetPlayerController(GetWorld()) : nullptr;
}

FString UPDGameFlowSubsystem::GetConfiguredMapPackageName(const bool bStation) const
{
	const TSoftObjectPtr<UWorld>& Map = bStation
		? GetDefault<UPDGameFlowSettings>()->StationMap
		: GetDefault<UPDGameFlowSettings>()->PersonalBaseMap;
	return Map.IsNull() ? FString() : Map.ToSoftObjectPath().GetLongPackageName();
}

void UPDGameFlowSubsystem::FailFlow(const FString& Error)
{
	UE_LOG(LogPDSession, Warning, TEXT("PDGameFlowSubsystem: %s"), *Error);
	SetFlowState(EPDGameFlowState::PersonalBase);
	OnFlowFailed.Broadcast(Error);
}

void UPDGameFlowSubsystem::ClearPendingJoin()
{
	PendingJoin = {};
	PendingJoinPassword.Reset();
	bHasPendingJoin = false;
}

void UPDGameFlowSubsystem::SetFlowState(const EPDGameFlowState NewState)
{
	if (FlowState == NewState)
	{
		return;
	}

	FlowState = NewState;
	OnFlowStateChanged.Broadcast(FlowState);
}

void UPDGameFlowSubsystem::TravelHostToStation()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		FailFlow(TEXT("Only the host can travel a created session to the station."));
		return;
	}

	const FString StationMap = GetConfiguredMapPackageName(true);
	if (StationMap.IsEmpty())
	{
		FailFlow(TEXT("Station map is not configured."));
		return;
	}

	SetFlowState(EPDGameFlowState::TravelingToStation);
	World->ServerTravel(FString::Printf(TEXT("%s?listen"), *StationMap));
}

void UPDGameFlowSubsystem::TravelClientToStation(const FString& ConnectString, const FString& Password)
{
	APlayerController* PlayerController = GetLocalPlayerController();
	if (!PlayerController || ConnectString.IsEmpty())
	{
		FailFlow(TEXT("Unable to find a local player controller or station connection address."));
		return;
	}

	FString TravelUrl = ConnectString;
	if (!Password.IsEmpty())
	{
		TravelUrl += FString::Printf(TEXT("?%s=%s"), PDSessionAccess::PasswordOptionName, *Password);
	}

	SetFlowState(EPDGameFlowState::TravelingToStation);
	PlayerController->ClientTravel(TravelUrl, TRAVEL_Absolute);
}
