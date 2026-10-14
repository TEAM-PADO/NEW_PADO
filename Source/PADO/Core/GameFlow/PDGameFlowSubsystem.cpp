#include "Core/GameFlow/PDGameFlowSubsystem.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Character/PDPlayerController.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/GameState.h"
#include "Misc/PackageName.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/PendingNetGame.h"
#include "Engine/NetDriver.h"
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
	SessionSubsystem->OnDestroyComplete.AddDynamic(this, &ThisClass::HandleBaseReturnDestroyComplete);
	SessionSubsystem->OnDestroyComplete.AddDynamic(this, &ThisClass::HandleFailedJoinDestroyComplete);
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
		SessionSubsystem->OnDestroyComplete.RemoveDynamic(this, &ThisClass::HandleBaseReturnDestroyComplete);
		SessionSubsystem->OnDestroyComplete.RemoveDynamic(this, &ThisClass::HandleFailedJoinDestroyComplete);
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
		OnFlowFailed.Broadcast(TEXT("A session flow operation is already in progress."));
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
		OnFlowFailed.Broadcast(TEXT("A session flow operation is already in progress."));
		return;
	}

	SetFlowState(EPDGameFlowState::SearchingSessions);
	SessionSubsystem->FindSessions(ProductId, MaxResults);
}

void UPDGameFlowSubsystem::RequestJoinStation(const FPDSessionEntry& Session)
{
	if (!CanBeginSessionOperation())
	{
		OnFlowFailed.Broadcast(TEXT("A session flow operation is already in progress."));
		return;
	}

	if (!Session.SessionResult.OnlineResult.IsValid())
	{
		FailFlow(TEXT("The selected session is invalid or has expired."));
		return;
	}
	LastJoinError.Reset();

	if (Session.bRequiresPassword)
	{
		PendingJoin.Session = Session;
		bHasPendingJoin = true;
		SetFlowState(EPDGameFlowState::AwaitingPassword);
		OnPasswordRequired.Broadcast(PendingJoin);
		return;
	}

	bClientStationJoin = true;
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
	bClientStationJoin = true;
	LastJoinError.Reset();
	SetFlowState(EPDGameFlowState::JoiningSession);
	SessionSubsystem->JoinSession(PendingJoin.Session.SessionResult);
}

void UPDGameFlowSubsystem::CancelPendingJoin()
{
	if (bJoinRecoveryActive)
	{
		bCancelJoinAfterCleanup = true;
		BeginFailedJoinCleanup();
		return;
	}
	if (!bHasPendingJoin || FlowState != EPDGameFlowState::AwaitingPassword)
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
		BeginJoinRecovery(ConnectString.IsEmpty() ? TEXT("Unable to join the session.") : ConnectString);
		return;
	}

	FString Password = MoveTemp(PendingJoinPassword);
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
	if (LoadedWorld && LoadedWorld == GetWorld() && LoadedWorld->GetOutermost()->GetName() == GetConfiguredMapPackageName(false))
	{
		bApprovedBaseReturn = false;
		bSessionDestroyedForBase = false;
		bRaidDisconnectHandled = false;
		UE_LOG(LogPDSession, Display, TEXT("PD.Session.ReturnBase: personal base loaded; selected profile cache retained."));
	}
	RefreshGameplayWorldState(LoadedWorld);
}

void UPDGameFlowSubsystem::RefreshGameplayWorldState(UWorld* LoadedWorld)
{
	if (!LoadedWorld || LoadedWorld != GetWorld())
	{
		return;
	}

	const FString LoadedMapPackage = LoadedWorld->GetOutermost()->GetName();
	if (const APDStationGameState* StationState = LoadedWorld->GetGameState<APDStationGameState>())
	{
		const EPDStationPhase Phase = StationState->GetStationSnapshot().Phase;
		if (bApprovedBaseReturn)
		{
			return;
		}
		if (Phase == EPDStationPhase::Closing)
		{
			SetFlowState(EPDGameFlowState::ClosingSession);
		}
		else if (Phase == EPDStationPhase::TravellingToRaid || Phase == EPDStationPhase::Starting)
		{
			SetFlowState(EPDGameFlowState::TravelingToRaid);
		}
		else if (Phase == EPDStationPhase::ReturningToStation)
		{
			SetFlowState(EPDGameFlowState::ReturningToStation);
		}
		else if (Phase == EPDStationPhase::StationOpen)
		{
			/** 실제 정거장 월드를 수신한 뒤에만 접속 후보와 재시도 문맥을 제거합니다. */
			bClientStationJoin = false;
			ClearPendingJoin();
			bReturningParty = false;
			SetFlowState(EPDGameFlowState::Station);
		}
	}
	else if (const APDRaidGameState* RaidState = LoadedWorld->GetGameState<APDRaidGameState>())
	{
		if (bApprovedBaseReturn)
		{
			return;
		}
		if (RaidState->IsRaidClosing())
		{
			SetFlowState(EPDGameFlowState::ClosingSession);
			return;
		}
		SetFlowState(RaidState->HasMatchEnded() ? EPDGameFlowState::ReturningToStation
			: RaidState->IsMatchInProgress() ? EPDGameFlowState::RaidActive : EPDGameFlowState::RaidLoading);
	}
	else if (LoadedMapPackage == GetConfiguredMapPackageName(false))
	{
		/** 참가 또는 실패 정리 중 원래 거점의 상태 알림으로 흐름을 덮어쓰지 않습니다. */
		if (!bClientStationJoin && !bJoinRecoveryActive && FlowState != EPDGameFlowState::AwaitingPassword)
		{
			SetFlowState(EPDGameFlowState::PersonalBase);
		}
	}
}

void UPDGameFlowSubsystem::HandleTravelFailure(UWorld* FailedWorld, ETravelFailure::Type, const FString& Error)
{
	if (bClientStationJoin && FlowState == EPDGameFlowState::TravelingToStation)
	{
		const FWorldContext* Context = GetGameInstance() ? GetGameInstance()->GetWorldContext() : nullptr;
		UPendingNetGame* Pending = Context ? Context->PendingNetGame.Get() : nullptr;
		/** null World만으로 전역 실패를 가져오지 않고 본인 Pending의 실제 오류를 대조합니다. */
		const bool bOwnFailure = FailedWorld ? FailedWorld == GetWorld()
			: Pending && (Pending->HasFailedTravel() || !Pending->ConnectionError.IsEmpty());
		if (bOwnFailure)
		{
			LastJoinError = Error;
			if (Pending && Pending->NetDriver && TryHandleStationJoinDisconnect(FailedWorld, Pending->NetDriver))
			{
				return;
			}
			BeginJoinRecovery(Error.IsEmpty() ? TEXT("Travel to the station failed.") : Error);
			return;
		}
	}
	if (FailedWorld == GetWorld() && bApprovedBaseReturn)
	{
		SetFlowState(EPDGameFlowState::ClosingSession);
		OnFlowFailed.Broadcast(Error);
		return;
	}
	if (FailedWorld == GetWorld() && (FlowState == EPDGameFlowState::TravelingToRaid
		|| FlowState == EPDGameFlowState::ReturningToStation))
	{
		/** 원래 서버 월드가 남아 있는 경우에만 재시도 가능한 상태로 복구합니다. */
		if (APDStationGameMode* StationMode = FailedWorld->GetAuthGameMode<APDStationGameMode>())
		{
			StationMode->RestoreAfterTravelFailure();
		}
		else if (APDRaidGameMode* RaidMode = FailedWorld->GetAuthGameMode<APDRaidGameMode>())
		{
			bReturningParty = false;
			RaidMode->RestoreAfterTravelFailure();
		}
		RefreshGameplayWorldState(FailedWorld);
		UE_LOG(LogPDSession, Error, TEXT("Party travel failed: %s"), *Error);
		OnFlowFailed.Broadcast(Error);
		return;
	}
	if (!bClientStationJoin && FlowState == EPDGameFlowState::TravelingToStation && FailedWorld == GetWorld())
	{
		FailFlow(Error.IsEmpty() ? TEXT("Travel to the station failed.") : Error);
	}
}

void UPDGameFlowSubsystem::HandleNetworkFailure(UWorld* FailedWorld, UNetDriver* NetDriver, ENetworkFailure::Type, const FString& Error)
{
	if (IsOwnPendingJoinFailure(FailedWorld, NetDriver))
	{
		LastJoinError = Error;
		/** 이벤트 실행 순서에 의존해 Pending을 먼저 파괴하지 않습니다. 실제 취소는 OnlineSession 훅이 담당합니다. */
		return;
	}
	if (FailedWorld == GetWorld() && bApprovedBaseReturn)
	{
		/** 승인된 복귀의 연결 종료를 레이드 실패나 미저장 결과로 오인하지 않습니다. */
		UE_LOG(LogPDSession, Display, TEXT("Approved personal base return disconnected: %s"), *Error);
		return;
	}
	if (FailedWorld == GetWorld() && (FlowState == EPDGameFlowState::TravelingToRaid
		|| FlowState == EPDGameFlowState::RaidLoading || FlowState == EPDGameFlowState::RaidActive
		|| FlowState == EPDGameFlowState::ReturningToStation))
	{
		UE_LOG(LogPDSession, Error, TEXT("Party connection failed: %s"), *Error);
		OnFlowFailed.Broadcast(Error);
		return;
	}
	if (!bClientStationJoin && FlowState == EPDGameFlowState::TravelingToStation && FailedWorld == GetWorld())
	{
		FailFlow(Error.IsEmpty() ? TEXT("Connection to the station failed.") : Error);
	}
}

bool UPDGameFlowSubsystem::CanBeginSessionOperation() const
{
	return SessionSubsystem && !SessionSubsystem->IsOperationInProgress()
		&& !bClientStationJoin && !bJoinRecoveryActive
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

bool UPDGameFlowSubsystem::ValidatePersonalBaseReturn(FString& OutError) const
{
	OutError.Reset();
	const FString Base = GetConfiguredMapPackageName(false);
	if (!SessionSubsystem || Base.IsEmpty() || !FPackageName::DoesPackageExist(Base)
		|| Base == GetConfiguredMapPackageName(true) || Base == GetDefault<UPDGameFlowSettings>()->RaidMap.ToSoftObjectPath().GetLongPackageName())
	{
		OutError = TEXT("유효한 별도 개인 거점 맵과 세션 서브시스템이 필요합니다.");
		return false;
	}
	return true;
}

void UPDGameFlowSubsystem::RequestLeaveStation()
{
	if (bApprovedBaseReturn)
	{
		BeginApprovedPersonalBaseReturn();
	}
	else if (APDPlayerController* Controller = Cast<APDPlayerController>(GetLocalPlayerController()))
	{
		Controller->RequestLeaveStation();
	}
	else
	{
		OnFlowFailed.Broadcast(TEXT("나가기에는 소유 PDPlayerController가 필요합니다."));
	}
}

void UPDGameFlowSubsystem::BeginApprovedPersonalBaseReturn()
{
	bApprovedBaseReturn = true;
	if (bDestroyForBaseInProgress || FlowState == EPDGameFlowState::ReturningToPersonalBase)
	{
		return;
	}
	SetFlowState(EPDGameFlowState::ClosingSession);
	FString Error;
	const UPDProfileSubsystem* Profile = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (!ValidatePersonalBaseReturn(Error))
	{
		OnFlowFailed.Broadcast(Error);
		return;
	}
	if (Profile && (Profile->IsBusy() || Profile->IsDirty()))
	{
		UE_LOG(LogPDSession, Warning, TEXT("ReturnBase continues while profile save is pending or failed. Only completed saves are recoverable."));
	}
	if (bSessionDestroyedForBase)
	{
		OpenPersonalBase();
		return;
	}
	if (SessionSubsystem->IsOperationInProgress())
	{
		OnFlowFailed.Broadcast(TEXT("다른 세션 작업이 진행 중입니다. 나가기를 다시 요청하세요."));
		return;
	}
	bDestroyForBaseInProgress = true;
	SessionSubsystem->DestroySession();
}

void UPDGameFlowSubsystem::RequestLeaveSession()
{
	if (bApprovedBaseReturn)
	{
		BeginApprovedPersonalBaseReturn();
	}
	else if (APDPlayerController* Controller = Cast<APDPlayerController>(GetLocalPlayerController()))
	{
		Controller->RequestLeaveSession();
	}
	else
	{
		OnFlowFailed.Broadcast(TEXT("나가기에는 소유 PDPlayerController가 필요합니다."));
	}
}

bool UPDGameFlowSubsystem::ShouldApplyRaidDisconnectLoss(const bool bMatchStarted, const bool bHasRaidRecord, const bool bExtractionConfirmed)
{
	return (bMatchStarted || bHasRaidRecord) && !bExtractionConfirmed;
}

bool UPDGameFlowSubsystem::TryHandleRaidDisconnect(UWorld* FailedWorld, UNetDriver* NetDriver)
{
	/** 다른 PIE 월드, Pending 참가 연결, 서버의 원격 참가자 연결 오류는 처리하지 않습니다. */
	if (!FailedWorld || FailedWorld != GetWorld() || !NetDriver || NetDriver != FailedWorld->GetNetDriver()
		|| FailedWorld->GetNetMode() != NM_Client)
	{
		return false;
	}
	const APDRaidGameState* State = FailedWorld->GetGameState<APDRaidGameState>();
	if (!State)
	{
		return false;
	}
	if (!bApprovedBaseReturn && !bRaidDisconnectHandled)
	{
		bRaidDisconnectHandled = true;
		const APDPlayerController* Controller = Cast<APDPlayerController>(GetLocalPlayerController());
		const FPDRaidParticipant* Participant = State->FindRaidParticipant(Controller ? Controller->PlayerState.Get() : nullptr);
		UPDProfileSubsystem* Profile = GetGameInstance()->GetSubsystem<UPDProfileSubsystem>();
		/** 기록이 있으면 시작 복제가 늦은 실제 단절도 미완료 출격입니다. 서버가 승인한 정상 취소만 보존합니다. */
		const bool bExtractionConfirmed = (Controller && Controller->HasConfirmedRaidExtraction())
			|| (Participant && Participant->State == EPDRaidParticipantState::Extracted);
		const bool bLoseCarried = ShouldApplyRaidDisconnectLoss(State->HasMatchStarted(),
			Profile && Profile->GetProfile().ActiveRaidId.IsValid(), bExtractionConfirmed);
		FString Error;
		if (bLoseCarried && (!Profile || !Profile->CommitDisconnectedRaidLoss(Error) || Profile->RequestSave(Error, true) == 0))
		{
			UE_LOG(LogPDSession, Error, TEXT("Raid disconnect loss save unavailable: %s"), *Error);
		}
		/** 뒤늦은 세션 체크포인트가 단절 후 손실 결과를 덮어쓰지 못하도록 현재 바인딩을 끝냅니다. */
		if (Profile)
		{
			Profile->ReleaseSessionBinding();
		}
		UE_LOG(LogPDSession, Warning, TEXT("Raid host connection lost: LoseCarried=%d. Returning to personal base."), bLoseCarried);
		OnFlowFailed.Broadcast(bLoseCarried
			? TEXT("호스트 연결이 종료되어 개인 거점으로 돌아갑니다. 미탈출 휴대품은 손실됩니다.")
			: TEXT("호스트 연결이 종료되어 개인 거점으로 돌아갑니다. 확정된 개인 프로필은 유지합니다."));
	}
	BeginApprovedPersonalBaseReturn();
	return true;
}

void UPDGameFlowSubsystem::HandleBaseReturnDestroyComplete(bool bSuccess, const FString& Error)
{
	if (!bDestroyForBaseInProgress)
	{
		return;
	}
	bDestroyForBaseInProgress = false;
	UE_LOG(LogPDSession, Display, TEXT("PD.Session.ReturnBase: local session destroy Success=%d Error=%s"), bSuccess, *Error);
	if (!bSuccess)
	{
		OnFlowFailed.Broadcast(Error);
		return;
	}
	bSessionDestroyedForBase = true;
	OpenPersonalBase();
}

void UPDGameFlowSubsystem::OpenPersonalBase()
{
	FString Error;
	if (!ValidatePersonalBaseReturn(Error))
	{
		OnFlowFailed.Broadcast(Error);
		return;
	}
	bReturningParty = false;
	ClearPendingJoin();
	SetFlowState(EPDGameFlowState::ReturningToPersonalBase);
	/** 각자의 로컬 맵을 절대 이동으로 열어 이전 listen 옵션과 서버 연결을 제거합니다. */
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*GetConfiguredMapPackageName(false)), true);
}

bool UPDGameFlowSubsystem::IsOwnPendingJoinFailure(UWorld* FailedWorld, UNetDriver* NetDriver) const
{
	const UGameInstance* Instance = GetGameInstance();
	const FWorldContext* Context = Instance ? Instance->GetWorldContext() : nullptr;
	return bClientStationJoin && FlowState == EPDGameFlowState::TravelingToStation
		&& MatchesPendingJoinContext(Context, Instance, FailedWorld, NetDriver);
}

bool UPDGameFlowSubsystem::MatchesPendingJoinContext(const FWorldContext* Context, const UGameInstance* Instance,
	UWorld* FailedWorld, UNetDriver* NetDriver)
{
	return Instance && Context && Context->OwningGameInstance == Instance && Context->World()
		&& Context->PendingNetGame && NetDriver && Context->PendingNetGame->NetDriver == NetDriver
		&& (!FailedWorld || FailedWorld == Context->World());
}

bool UPDGameFlowSubsystem::TryHandleStationJoinDisconnect(UWorld* FailedWorld, UNetDriver* NetDriver)
{
	if (!IsOwnPendingJoinFailure(FailedWorld, NetDriver) || !GEngine)
	{
		return false;
	}
	FWorldContext* Context = GetGameInstance()->GetWorldContext();
	const FString Error = !Context->PendingNetGame->ConnectionError.IsEmpty()
		? Context->PendingNetGame->ConnectionError : LastJoinError.IsEmpty()
		? TEXT("Connection to the station failed.") : LastJoinError;
	/** 본인 Pending만 취소합니다. 엔진의 기본 맵 이동이나 다른 월드 연결은 건드리지 않습니다. */
	GEngine->CancelPending(Context->World());
	BeginJoinRecovery(Error);
	return true;
}

void UPDGameFlowSubsystem::BeginJoinRecovery(const FString& Error)
{
	if (bJoinRecoveryActive)
	{
		return;
	}
	LastJoinError = Error;
	bClientStationJoin = false;
	PendingJoinPassword.Reset();
	bJoinRecoveryActive = true;
	bCancelJoinAfterCleanup = false;
	bPasswordReentryAfterCleanup = bHasPendingJoin && PendingJoin.Session.bRequiresPassword
		&& (Error.Contains(PDSessionAccess::IncorrectPasswordError) || Error.Contains(PDSessionAccess::PasswordCooldownError));
	SetFlowState(EPDGameFlowState::RecoveringJoin);
	UE_LOG(LogPDSession, Display, TEXT("PD.Session.JoinRecovery: cleaning local session. PasswordRetry=%d"), bPasswordReentryAfterCleanup);
	BeginFailedJoinCleanup();
}

void UPDGameFlowSubsystem::BeginFailedJoinCleanup()
{
	if (!bJoinRecoveryActive || bJoinCleanupInProgress)
	{
		return;
	}
	if (!SessionSubsystem || SessionSubsystem->IsOperationInProgress())
	{
		OnFlowFailed.Broadcast(TEXT("Failed join cleanup is unavailable or busy. Retry cleanup before joining again."));
		return;
	}
	bJoinCleanupInProgress = true;
	SessionSubsystem->DestroySession();
}

void UPDGameFlowSubsystem::RetryFailedJoinCleanup()
{
	BeginFailedJoinCleanup();
}

void UPDGameFlowSubsystem::HandleFailedJoinDestroyComplete(bool bSuccess, const FString& Error)
{
	if (!bJoinRecoveryActive || !bJoinCleanupInProgress)
	{
		return;
	}
	bJoinCleanupInProgress = false;
	UE_LOG(LogPDSession, Display, TEXT("PD.Session.JoinRecovery: destroy Success=%d Error=%s"), bSuccess, *Error);
	if (!bSuccess)
	{
		OnFlowFailed.Broadcast(Error.IsEmpty() ? TEXT("Failed to clean up the joined session. Retry cleanup.") : Error);
		return;
	}
	const FString Failure = LastJoinError;
	const bool bCancelled = bCancelJoinAfterCleanup;
	const bool bReenter = bPasswordReentryAfterCleanup && bHasPendingJoin && !bCancelJoinAfterCleanup;
	bJoinRecoveryActive = false;
	bPasswordReentryAfterCleanup = false;
	bCancelJoinAfterCleanup = false;
	if (bReenter)
	{
		SetFlowState(EPDGameFlowState::AwaitingPassword);
		OnPasswordRequired.Broadcast(PendingJoin);
		/** 콜백에서 새 참가나 취소가 시작됐으면 이전 오류를 새 요청에 통지하지 않습니다. */
		if (FlowState == EPDGameFlowState::AwaitingPassword && bHasPendingJoin)
		{
			OnPasswordRejected.Broadcast(Failure);
		}
	}
	else
	{
		ClearPendingJoin();
		if (bCancelled)
		{
			SetFlowState(EPDGameFlowState::PersonalBase);
		}
		else
		{
			FailFlow(Failure);
		}
	}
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
		BeginJoinRecovery(TEXT("Unable to find a local player controller or station connection address."));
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

bool UPDGameFlowSubsystem::ValidatePartyTravel(const bool bToRaid, FString& OutError) const
{
	OutError.Reset();
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !World->GetAuthGameMode())
	{
		OutError = TEXT("Only the session server can travel the party.");
		return false;
	}
	if (World->IsInSeamlessTravel() || !World->NextURL.IsEmpty())
	{
		OutError = TEXT("A map transition is already in progress.");
		return false;
	}
	const UPDGameFlowSettings* Settings = GetDefault<UPDGameFlowSettings>();
	const FString RaidMap = Settings->RaidMap.ToSoftObjectPath().GetLongPackageName();
	const FString StationMap = GetConfiguredMapPackageName(true);
	if (RaidMap.IsEmpty() || StationMap.IsEmpty() || RaidMap == StationMap
		|| !FPackageName::DoesPackageExist(RaidMap) || !FPackageName::DoesPackageExist(StationMap))
	{
		OutError = TEXT("Configure distinct existing Station Map and Raid Map in PADO Game Flow settings.");
		return false;
	}
	const FString& Destination = bToRaid ? RaidMap : StationMap;
	if (!World->GetAuthGameMode()->bUseSeamlessTravel || !World->GetAuthGameMode()->CanServerTravel(Destination, true))
	{
		OutError = TEXT("The current GameMode must allow Seamless Travel to the destination.");
		return false;
	}
	return true;
}

void UPDGameFlowSubsystem::HandleRaidStartApproved()
{
	UWorld* World = GetWorld();
	APDStationGameMode* StationMode = World ? World->GetAuthGameMode<APDStationGameMode>() : nullptr;
	const APDStationGameState* StationState = World ? World->GetGameState<APDStationGameState>() : nullptr;
	if (!StationMode || !StationState || StationState->GetStationSnapshot().Phase != EPDStationPhase::Starting)
	{
		return;
	}
	StationMode->MarkTravelToRaid();
	FString Error;
	if (!TravelParty(true, Error))
	{
		StationMode->RestoreAfterTravelFailure();
		UE_LOG(LogPDSession, Error, TEXT("Raid travel rejected: %s"), *Error);
		OnFlowFailed.Broadcast(Error);
	}
}

bool UPDGameFlowSubsystem::TravelPartyToStation(FString& OutError)
{
	const APDRaidGameMode* RaidMode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr;
	if (!RaidMode || !RaidMode->IsMatchInProgress())
	{
		OutError = TEXT("Party return requires an active raid server.");
		return false;
	}
	return TravelParty(false, OutError);
}

bool UPDGameFlowSubsystem::TravelParty(const bool bToRaid, FString& OutError)
{
	if (!ValidatePartyTravel(bToRaid, OutError))
	{
		return false;
	}
	/** 출격은 저장 확인을 유지하고 귀환은 최신 서버 상태만 보관하여 파일 저장 완료를 기다리지 않습니다. */
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APDPlayerController* PlayerController = It->IsValid() ? Cast<APDPlayerController>(It->Get()) : nullptr;
		if (!PlayerController || !PlayerController->CaptureSessionProfile(OutError, !bToRaid))
		{
			if (!PlayerController)
			{
				OutError = TEXT("참가자의 개인 프로필 연결이 없습니다.");
			}
			return false;
		}
	}
	const FString Destination = bToRaid ? GetDefault<UPDGameFlowSettings>()->RaidMap.ToSoftObjectPath().GetLongPackageName()
		: GetConfiguredMapPackageName(true);
	const EPDGameFlowState PreviousState = FlowState;
	bReturningParty = !bToRaid;
	const EPDGameFlowState ExpectedState = bToRaid ? EPDGameFlowState::TravelingToRaid : EPDGameFlowState::ReturningToStation;
	SetFlowState(ExpectedState);
	/** 절대 경로로 이동해 이전 맵의 URL 옵션이 다음 맵으로 누적되지 않게 합니다. */
	if (!GetWorld()->ServerTravel(Destination, true) || FlowState != ExpectedState)
	{
		bReturningParty = false;
		SetFlowState(PreviousState);
		OutError = TEXT("ServerTravel rejected the party transition.");
		return false;
	}
	UE_LOG(LogPDSession, Display, TEXT("Party Seamless Travel: %s"), *Destination);
	return true;
}
