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
	Collection.InitializeDependency<UPDProfileSubsystem>();
	SessionSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionSubsystem>() : nullptr;
	if (!SessionSubsystem)
	{
		UE_LOG(LogPDSession, Error, TEXT("PDGameFlowSubsystem: PDSessionSubsystem is unavailable."));
		return;
	}

	SessionSubsystem->OnOperationCompleteDetailed.AddDynamic(this, &ThisClass::HandleSessionOperationResult);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
	RegionWorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::HandleRegionWorldCleanup);
	TArray<FText> ConfigurationErrors;
	GetDefault<UPDGameFlowSettings>()->ValidateConfiguration(ConfigurationErrors);
	for (const FText& Error : ConfigurationErrors)
	{
		UE_LOG(LogPDSession, Warning, TEXT("PD.Region.Configuration: %s"), *Error.ToString());
	}
	if (GEngine)
	{
		TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &ThisClass::HandleTravelFailure);
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddUObject(this, &ThisClass::HandleNetworkFailure);
	}
}

void UPDGameFlowSubsystem::Deinitialize()
{
	CancelRegionAssetPreparation();
	FWorldDelegates::OnWorldCleanup.Remove(RegionWorldCleanupHandle);
	RegionWorldCleanupHandle.Reset();
	if (SessionSubsystem)
	{
		SessionSubsystem->OnOperationCompleteDetailed.RemoveDynamic(this, &ThisClass::HandleSessionOperationResult);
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
	FString Error;
	if (!CanEnterStationSession(Error))
	{
		const bool bBusy = SessionSubsystem && (SessionSubsystem->IsOperationInProgress() || bJoinRecoveryActive || bClientStationJoin
			|| FlowState == EPDGameFlowState::CreatingSession || FlowState == EPDGameFlowState::SearchingSessions);
		PublishFailure(bBusy ? EPDSessionResultCode::OperationInProgress
			: CanBeginSessionOperation() ? EPDSessionResultCode::ProfileNotReady : EPDSessionResultCode::InvalidState,
			Error, EPDSessionOperation::Create, true);
		return;
	}
	BeginFlowRequest(EPDSessionOperation::Create);

	const FString Station = GetConfiguredMapPackageName(true);
	if (Station.IsEmpty() || !FPackageName::DoesPackageExist(Station)
		|| Station == GetConfiguredMapPackageName(false) || !ValidateMainMenuReturn(Error))
	{
		FailFlow(Error.IsEmpty() ? TEXT("메뉴와 다른 유효한 캠프 맵을 설정해 주세요.") : Error, EPDSessionResultCode::InvalidMapConfiguration);
		return;
	}

	SetFlowState(EPDGameFlowState::CreatingSession);
	PartyRegionId = NAME_None;
	TGuardValue<EPDSessionOperation> SubmissionGuard(SubmittingSessionOperation, EPDSessionOperation::Create);
	SessionSubsystem->CreateSession(Settings, Password);
}

void UPDGameFlowSubsystem::RequestFindSessions(const FString& ProductId, const int32 MaxResults)
{
	if (!CanBeginSessionOperation())
	{
		PublishFailure(EPDSessionResultCode::OperationInProgress, TEXT("A session flow operation is already in progress."),
			EPDSessionOperation::Search, true);
		return;
	}
	BeginFlowRequest(EPDSessionOperation::Search);

	SetFlowState(EPDGameFlowState::SearchingSessions);
	TGuardValue<EPDSessionOperation> SubmissionGuard(SubmittingSessionOperation, EPDSessionOperation::Search);
	SessionSubsystem->FindSessions(ProductId, MaxResults);
}

void UPDGameFlowSubsystem::RequestJoinStation(const FPDSessionEntry& Session)
{
	if (!CanBeginSessionOperation())
	{
		PublishFailure(EPDSessionResultCode::OperationInProgress, TEXT("A session flow operation is already in progress."),
			EPDSessionOperation::Join, true);
		return;
	}
	BeginFlowRequest(EPDSessionOperation::Join);

	if (!Session.SessionResult.OnlineResult.IsValid())
	{
		FailFlow(TEXT("The selected session is invalid or has expired."), EPDSessionResultCode::SessionUnavailable);
		return;
	}
	LastJoinError.Reset();
	LastJoinFailure = {};
	PendingJoinFailureCode = EPDSessionResultCode::None;
	PendingJoin.Session = Session;
	bHasPendingJoin = true;
	FString Error;
	const UPDProfileSubsystem* Profile = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (!Profile || !Profile->CanUseSelectedProfileForSession(Error))
	{
		SetFlowState(EPDGameFlowState::AwaitingProfile);
		OnProfileSelectionRequired.Broadcast(PendingJoin);
		return;
	}
	BeginPendingJoin();
}

void UPDGameFlowSubsystem::ContinuePendingJoin()
{
	if (!bHasPendingJoin || !CanBeginSessionOperation(EPDGameFlowState::AwaitingProfile))
	{
		PublishFailure(EPDSessionResultCode::InvalidState, TEXT("메뉴에서 데이터를 선택 중인 참가 요청만 계속할 수 있습니다."),
			EPDSessionOperation::Join, true);
		return;
	}
	FString Error;
	const UPDProfileSubsystem* Profile = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (!Profile || !Profile->CanUseSelectedProfileForSession(Error))
	{
		PublishFailure(EPDSessionResultCode::ProfileNotReady, Error.IsEmpty() ? TEXT("선택 프로필이 준비되지 않았습니다.") : Error);
		return;
	}
	BeginPendingJoin();
}

void UPDGameFlowSubsystem::BeginPendingJoin()
{
	if (!PendingJoin.Session.SessionResult.OnlineResult.IsValid())
	{
		ClearPendingJoin();
		FailFlow(TEXT("참가 대상이 만료되었습니다. 목록에서 다시 선택해 주세요."), EPDSessionResultCode::SessionUnavailable);
		return;
	}

	if (PendingJoin.Session.bRequiresPassword)
	{
		SetFlowState(EPDGameFlowState::AwaitingPassword);
		OnPasswordRequired.Broadcast(PendingJoin);
		return;
	}

	bClientStationJoin = true;
	SetFlowState(EPDGameFlowState::JoiningSession);
	TGuardValue<EPDSessionOperation> SubmissionGuard(SubmittingSessionOperation, EPDSessionOperation::Join);
	SessionSubsystem->JoinSession(PendingJoin.Session.SessionResult);
}

void UPDGameFlowSubsystem::SubmitPendingJoinPassword(const FString& Password)
{
	if (!bHasPendingJoin || FlowState != EPDGameFlowState::AwaitingPassword)
	{
		PublishFailure(EPDSessionResultCode::InvalidState, TEXT("There is no pending password-protected session to join."),
			EPDSessionOperation::Password, true, false);
		return;
	}
	FString Error;
	const UPDProfileSubsystem* Profile = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (!CanBeginSessionOperation(EPDGameFlowState::AwaitingPassword)
		|| !Profile || !Profile->CanUseSelectedProfileForSession(Error))
	{
		PublishFailure(Error.IsEmpty() ? EPDSessionResultCode::InvalidState : EPDSessionResultCode::ProfileNotReady,
			Error.IsEmpty() ? TEXT("메뉴의 선택 프로필과 세션 상태를 확인해 주세요.") : Error,
			EPDSessionOperation::Password, true, false);
		return;
	}

	if (!PDSessionAccess::IsValidPasswordFormat(Password))
	{
		PublishFailure(EPDSessionResultCode::PasswordFormatInvalid, TEXT("Password must be 4-16 alphanumeric characters."),
			EPDSessionOperation::Password, true, false);
		return;
	}

	BeginFlowRequest(EPDSessionOperation::Join);
	PendingJoinPassword = Password;
	bClientStationJoin = true;
	LastJoinError.Reset();
	LastJoinFailure = {};
	PendingJoinFailureCode = EPDSessionResultCode::None;
	SetFlowState(EPDGameFlowState::JoiningSession);
	TGuardValue<EPDSessionOperation> SubmissionGuard(SubmittingSessionOperation, EPDSessionOperation::Join);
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
	if (!bHasPendingJoin || (FlowState != EPDGameFlowState::AwaitingPassword && FlowState != EPDGameFlowState::AwaitingProfile))
	{
		return;
	}

	ClearPendingJoin();
	SetFlowState(EPDGameFlowState::MainMenu);
}

void UPDGameFlowSubsystem::HandleCreateSessionComplete(const bool bSuccess, const FString& Error)
{
	if (FlowState != EPDGameFlowState::CreatingSession)
	{
		return;
	}

	if (!bSuccess)
	{
		FailFlow(Error.IsEmpty() ? TEXT("Unable to create the session.") : Error,
			SessionCallbackCode == EPDSessionResultCode::None ? EPDSessionResultCode::CreateFailed : SessionCallbackCode);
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
		BeginJoinRecovery(ConnectString.IsEmpty() ? TEXT("Unable to join the session.") : ConnectString,
			SessionCallbackCode == EPDSessionResultCode::None ? EPDSessionResultCode::JoinFailed : SessionCallbackCode);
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

	const FGuid CompletedRequestId = ActiveFlowRequestId;
	SetFlowState(EPDGameFlowState::MainMenu);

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
	if (!bSuccess)
	{
		/** 기존 검색 실패 이벤트는 그대로 두고 코드형 구독자에게만 상세 실패를 추가합니다. */
		PublishFailure(SessionCallbackCode == EPDSessionResultCode::None ? EPDSessionResultCode::SearchFailed : SessionCallbackCode,
			TEXT("Session search failed."), EPDSessionOperation::Search, false, false, CompletedRequestId);
	}
}

void UPDGameFlowSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (LoadedWorld && LoadedWorld == GetWorld() && IsMainMenuWorld(LoadedWorld))
	{
		bApprovedMenuReturn = false;
		bSessionDestroyedForMenu = false;
		bRaidDisconnectHandled = false;
		UE_LOG(LogPDSession, Display, TEXT("PD.Session.ReturnMenu: main menu loaded; selected profile cache and save retries retained."));
	}
	RefreshGameplayWorldState(LoadedWorld);
}

void UPDGameFlowSubsystem::RefreshGameplayWorldState(UWorld* LoadedWorld)
{
	if (!LoadedWorld || LoadedWorld != GetWorld())
	{
		return;
	}

	if (const APDStationGameState* StationState = LoadedWorld->GetGameState<APDStationGameState>())
	{
		const EPDStationPhase Phase = StationState->GetStationSnapshot().Phase;
		if (bApprovedMenuReturn)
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
		if (bApprovedMenuReturn)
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
	else if (IsMainMenuWorld(LoadedWorld))
	{
		/** 메뉴의 상태 알림이 검색·생성·데이터 선택·비밀번호 입력을 취소하지 않도록 합니다. */
		if (!bClientStationJoin && !bJoinRecoveryActive
			&& (FlowState == EPDGameFlowState::MainMenu || FlowState == EPDGameFlowState::ReturningToMainMenu))
		{
			SetFlowState(EPDGameFlowState::MainMenu);
		}
	}
}

void UPDGameFlowSubsystem::HandleTravelFailure(UWorld* FailedWorld, ETravelFailure::Type Type, const FString& Error)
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
			CapturePasswordRetryTime(Error);
			if (PendingJoinFailureCode == EPDSessionResultCode::None)
			{
				PendingJoinFailureCode = ClassifyTravelFailure(Type, Error);
			}
			if (Pending && Pending->NetDriver && TryHandleStationJoinDisconnect(FailedWorld, Pending->NetDriver))
			{
				return;
			}
			BeginJoinRecovery(Error.IsEmpty() ? TEXT("Travel to the station failed.") : Error);
			return;
		}
	}
	if (FailedWorld == GetWorld() && bApprovedMenuReturn)
	{
		SetFlowState(EPDGameFlowState::ClosingSession);
		PublishFailure(ClassifyTravelFailure(Type, Error), Error, EPDSessionOperation::ReturnToMenu);
		return;
	}
	if (FailedWorld && FailedWorld == GetWorld() && (FlowState == EPDGameFlowState::TravelingToRaid
		|| FlowState == EPDGameFlowState::ReturningToStation))
	{
		const EPDSessionOperation FailedOperation = FlowState == EPDGameFlowState::ReturningToStation
			? EPDSessionOperation::ReturnToStation : EPDSessionOperation::TravelToRaid;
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
		PublishFailure(ClassifyTravelFailure(Type, Error), Error, FailedOperation);
		return;
	}
	if (!bClientStationJoin && FlowState == EPDGameFlowState::TravelingToStation && FailedWorld == GetWorld())
	{
		BeginJoinRecovery(Error.IsEmpty() ? TEXT("Travel to the station failed.") : Error, ClassifyTravelFailure(Type, Error));
	}
}

void UPDGameFlowSubsystem::HandleNetworkFailure(UWorld* FailedWorld, UNetDriver* NetDriver, ENetworkFailure::Type Type, const FString& Error)
{
	if (IsOwnPendingJoinFailure(FailedWorld, NetDriver))
	{
		LastJoinError = Error;
		CapturePasswordRetryTime(Error);
		PendingJoinFailureCode = ClassifyNetworkFailure(Type, Error);
		/** 이벤트 실행 순서에 의존해 Pending을 먼저 파괴하지 않습니다. 실제 취소는 OnlineSession 훅이 담당합니다. */
		return;
	}
	if (FailedWorld == GetWorld() && bApprovedMenuReturn)
	{
		/** 승인된 복귀의 연결 종료를 레이드 실패나 미저장 결과로 오인하지 않습니다. */
		UE_LOG(LogPDSession, Display, TEXT("Approved main menu return disconnected: %s"), *Error);
		return;
	}
	if (FailedWorld == GetWorld() && (FlowState == EPDGameFlowState::TravelingToRaid
		|| FlowState == EPDGameFlowState::RaidLoading || FlowState == EPDGameFlowState::RaidActive
		|| FlowState == EPDGameFlowState::ReturningToStation))
	{
		UE_LOG(LogPDSession, Error, TEXT("Party connection failed: %s"), *Error);
		PublishFailure(ClassifyNetworkFailure(Type, Error), Error, EPDSessionOperation::Connection);
		return;
	}
	if (!bClientStationJoin && FlowState == EPDGameFlowState::TravelingToStation && FailedWorld == GetWorld())
	{
		FailFlow(Error.IsEmpty() ? TEXT("Connection to the station failed.") : Error, ClassifyNetworkFailure(Type, Error));
	}
}

bool UPDGameFlowSubsystem::IsMainMenuWorld(const UWorld* World)
{
	const FString Menu = GetDefault<UPDGameFlowSettings>()->MainMenuMap.ToSoftObjectPath().GetLongPackageName();
	return World && World->IsGameWorld() && World->GetNetMode() == NM_Standalone && !Menu.IsEmpty()
		&& !World->GetGameState<APDStationGameState>() && !World->GetGameState<APDRaidGameState>()
		&& UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == Menu;
}

bool UPDGameFlowSubsystem::IsInMainMenu() const
{
	return IsMainMenuWorld(GetWorld());
}

bool UPDGameFlowSubsystem::CanEnterStationSession(FString& OutError) const
{
	OutError.Reset();
	if (!CanBeginSessionOperation())
	{
		OutError = TEXT("방 생성·참가는 세션 정리가 끝난 메인 메뉴에서만 가능합니다.");
		return false;
	}
	const UPDProfileSubsystem* Profile = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (!Profile)
	{
		OutError = TEXT("개인 프로필 서브시스템이 준비되지 않았습니다.");
		return false;
	}
	return Profile->CanUseSelectedProfileForSession(OutError);
}

bool UPDGameFlowSubsystem::CanBeginSessionOperation(const EPDGameFlowState ExpectedState) const
{
	const UWorld* World = GetWorld();
	const FWorldContext* Context = GetGameInstance() ? GetGameInstance()->GetWorldContext() : nullptr;
	return SessionSubsystem && !SessionSubsystem->IsOperationInProgress()
		&& !SessionSubsystem->HasActiveSession() && !bClientStationJoin && !bJoinRecoveryActive
		&& !bApprovedMenuReturn && IsInMainMenu() && FlowState == ExpectedState
		&& World && World->NextURL.IsEmpty() && !World->IsInSeamlessTravel() && (!Context || !Context->PendingNetGame);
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
		: GetDefault<UPDGameFlowSettings>()->MainMenuMap;
	return Map.IsNull() ? FString() : Map.ToSoftObjectPath().GetLongPackageName();
}

void UPDGameFlowSubsystem::FailFlow(const FString& Error, const EPDSessionResultCode Code)
{
	UE_LOG(LogPDSession, Warning, TEXT("PDGameFlowSubsystem: %s"), *Error);
	const FGuid FailedRequestId = ActiveFlowRequestId;
	const EPDSessionOperation FailedOperation = ActiveFlowOperation;
	SetFlowState(EPDGameFlowState::MainMenu);
	PublishFailure(Code, Error, FailedOperation, false, true, FailedRequestId);
}

bool UPDGameFlowSubsystem::ValidateMainMenuReturn(FString& OutError) const
{
	OutError.Reset();
	const FString Menu = GetConfiguredMapPackageName(false);
	const bool bMenuIsRaid = GetDefault<UPDGameFlowSettings>()->Regions.ContainsByPredicate([&Menu](const FPDRegionDefinition& Region)
	{
		return Region.Level.ToSoftObjectPath().GetLongPackageName() == Menu;
	});
	if (!SessionSubsystem || Menu.IsEmpty() || !FPackageName::DoesPackageExist(Menu)
		|| Menu == GetConfiguredMapPackageName(true) || bMenuIsRaid)
	{
		OutError = TEXT("캠프·레이드와 다른 유효한 메인 메뉴 맵과 세션 서브시스템이 필요합니다.");
		return false;
	}
	return true;
}

void UPDGameFlowSubsystem::RequestLeaveStation()
{
	if (!bApprovedMenuReturn)
	{
		BeginFlowRequest(EPDSessionOperation::Leave);
	}
	if (bApprovedMenuReturn)
	{
		BeginApprovedMainMenuReturn();
	}
	else if (APDPlayerController* Controller = Cast<APDPlayerController>(GetLocalPlayerController()))
	{
		Controller->RequestLeaveStation();
	}
	else
	{
		PublishFailure(EPDSessionResultCode::LocalPlayerUnavailable, TEXT("나가기에는 소유 PDPlayerController가 필요합니다."));
	}
}

void UPDGameFlowSubsystem::BeginApprovedMainMenuReturn()
{
	CancelRegionAssetPreparation();
	if (!bApprovedMenuReturn && !bJoinRecoveryActive)
	{
		BeginFlowRequest(EPDSessionOperation::ReturnToMenu);
	}
	bApprovedMenuReturn = true;
	if (bDestroyForMenuInProgress || FlowState == EPDGameFlowState::ReturningToMainMenu)
	{
		return;
	}
	SetFlowState(EPDGameFlowState::ClosingSession);
	FString Error;
	const UPDProfileSubsystem* Profile = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (!ValidateMainMenuReturn(Error))
	{
		PublishFailure(EPDSessionResultCode::InvalidMapConfiguration, Error, EPDSessionOperation::ReturnToMenu);
		return;
	}
	if (Profile && (Profile->IsBusy() || Profile->IsDirty()))
	{
		UE_LOG(LogPDSession, Warning, TEXT("ReturnMenu continues while profile save is pending or failed. Only completed saves are recoverable."));
	}
	if (bSessionDestroyedForMenu)
	{
		OpenMainMenu();
		return;
	}
	if (SessionSubsystem->IsOperationInProgress())
	{
		PublishFailure(EPDSessionResultCode::OperationInProgress, TEXT("다른 세션 작업이 진행 중입니다. 나가기를 다시 요청하세요."),
			EPDSessionOperation::ReturnToMenu);
		return;
	}
	bDestroyForMenuInProgress = true;
	TGuardValue<EPDSessionOperation> SubmissionGuard(SubmittingSessionOperation, EPDSessionOperation::Destroy);
	SessionSubsystem->DestroySession();
}

void UPDGameFlowSubsystem::RequestLeaveSession()
{
	if (!bApprovedMenuReturn)
	{
		BeginFlowRequest(EPDSessionOperation::Leave);
	}
	if (bApprovedMenuReturn)
	{
		BeginApprovedMainMenuReturn();
	}
	else if (APDPlayerController* Controller = Cast<APDPlayerController>(GetLocalPlayerController()))
	{
		Controller->RequestLeaveSession();
	}
	else
	{
		PublishFailure(EPDSessionResultCode::LocalPlayerUnavailable, TEXT("나가기에는 소유 PDPlayerController가 필요합니다."));
	}
}

bool UPDGameFlowSubsystem::CanRetryApprovedMenuReturn() const
{
	return bApprovedMenuReturn && !bDestroyForMenuInProgress && FlowState == EPDGameFlowState::ClosingSession
		&& LastFlowFailure.RequestId == ActiveFlowRequestId && LastFlowFailure.Operation == EPDSessionOperation::ReturnToMenu;
}

bool UPDGameFlowSubsystem::ShouldApplyRaidDisconnectLoss(const bool bMatchStarted, const bool bHasRaidRecord, const bool bExtractionConfirmed)
{
	return (bMatchStarted || bHasRaidRecord) && !bExtractionConfirmed;
}

bool UPDGameFlowSubsystem::TryHandleSessionDisconnect(UWorld* FailedWorld, UNetDriver* NetDriver)
{
	/** 다른 PIE 월드, Pending 참가 연결, 서버의 원격 참가자 연결 오류는 처리하지 않습니다. */
	if (!FailedWorld || FailedWorld != GetWorld() || !NetDriver || NetDriver != FailedWorld->GetNetDriver()
		|| FailedWorld->GetNetMode() != NM_Client)
	{
		return false;
	}
	const APDRaidGameState* State = FailedWorld->GetGameState<APDRaidGameState>();
	if (!State && !FailedWorld->GetGameState<APDStationGameState>())
	{
		return false;
	}
	if (!bApprovedMenuReturn && !bRaidDisconnectHandled)
	{
		bRaidDisconnectHandled = true;
		const APDPlayerController* Controller = Cast<APDPlayerController>(GetLocalPlayerController());
		const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(Controller ? Controller->PlayerState.Get() : nullptr) : nullptr;
		UPDProfileSubsystem* Profile = GetGameInstance()->GetSubsystem<UPDProfileSubsystem>();
		/** 기록이 있으면 시작 복제가 늦은 실제 단절도 미완료 출격입니다. 서버가 승인한 정상 취소만 보존합니다. */
		const bool bExtractionConfirmed = (Controller && Controller->HasConfirmedRaidExtraction())
			|| (Participant && Participant->State == EPDRaidParticipantState::Extracted);
		const bool bLoseCarried = State && ShouldApplyRaidDisconnectLoss(State->HasMatchStarted(),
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
		UE_LOG(LogPDSession, Warning, TEXT("Session host connection lost: LoseCarried=%d. Returning to main menu."), bLoseCarried);
		BeginFlowRequest(EPDSessionOperation::Connection);
		PublishFailure(EPDSessionResultCode::ConnectionLost, bLoseCarried
			? TEXT("호스트 연결이 종료되어 메인 메뉴로 돌아갑니다. 미탈출 휴대품은 손실됩니다.")
			: TEXT("호스트 연결이 종료되어 메인 메뉴로 돌아갑니다. 이미 전달받은 확정 프로필은 유지하며 미저장 변경의 복구는 보장하지 않습니다."));
	}
	BeginApprovedMainMenuReturn();
	return true;
}

void UPDGameFlowSubsystem::HandleMenuReturnDestroyComplete(bool bSuccess, const FString& Error)
{
	if (!bDestroyForMenuInProgress)
	{
		return;
	}
	bDestroyForMenuInProgress = false;
	UE_LOG(LogPDSession, Display, TEXT("PD.Session.ReturnMenu: local session destroy Success=%d Error=%s"), bSuccess, *Error);
	if (!bSuccess)
	{
		PublishFailure(SessionCallbackCode == EPDSessionResultCode::None ? EPDSessionResultCode::DestroyFailed : SessionCallbackCode,
			Error, EPDSessionOperation::ReturnToMenu);
		return;
	}
	bSessionDestroyedForMenu = true;
	OpenMainMenu();
}

void UPDGameFlowSubsystem::OpenMainMenu()
{
	FString Error;
	if (!ValidateMainMenuReturn(Error))
	{
		PublishFailure(EPDSessionResultCode::InvalidMapConfiguration, Error, EPDSessionOperation::ReturnToMenu);
		return;
	}
	PartyRegionId = NAME_None;
	bReturningParty = false;
	ClearPendingJoin();
	SetFlowState(EPDGameFlowState::ReturningToMainMenu);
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

void UPDGameFlowSubsystem::BeginJoinRecovery(const FString& Error, EPDSessionResultCode Code)
{
	if (bJoinRecoveryActive)
	{
		return;
	}
	LastJoinError = Error;
	if (!ActiveFlowRequestId.IsValid())
	{
		BeginFlowRequest(EPDSessionOperation::Join);
	}
	CapturePasswordRetryTime(Error);
	if (Code == EPDSessionResultCode::UnknownFailure)
	{
		Code = PDSessionAccess::ClassifyServerRejection(Error);
		if (Code == EPDSessionResultCode::UnknownFailure && PendingJoinFailureCode != EPDSessionResultCode::None)
		{
			Code = PendingJoinFailureCode;
		}
	}
	LastJoinFailure = {};
	LastJoinFailure.RequestId = ActiveFlowRequestId;
	LastJoinFailure.Operation = ActiveFlowOperation;
	LastJoinFailure.Code = Code;
	LastJoinFailure.Error = PDSessionAccess::SanitizeError(Error);
	if (Code == EPDSessionResultCode::PasswordCooldown)
	{
		GetPasswordRetryRemainingSeconds(ActiveFlowRequestId, LastJoinFailure.PasswordRetryRemainingSeconds);
	}
	bClientStationJoin = false;
	PendingJoinPassword.Reset();
	bJoinRecoveryActive = true;
	bCancelJoinAfterCleanup = false;
	bPasswordReentryAfterCleanup = bHasPendingJoin && PendingJoin.Session.bRequiresPassword
		&& (Code == EPDSessionResultCode::PasswordIncorrect || Code == EPDSessionResultCode::PasswordCooldown);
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
		PublishFailure(EPDSessionResultCode::JoinCleanupFailed,
			TEXT("Failed join cleanup is unavailable or busy. Retry cleanup before joining again."), EPDSessionOperation::JoinCleanup);
		return;
	}
	bJoinCleanupInProgress = true;
	TGuardValue<EPDSessionOperation> SubmissionGuard(SubmittingSessionOperation, EPDSessionOperation::Destroy);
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
		PublishFailure(EPDSessionResultCode::JoinCleanupFailed,
			Error.IsEmpty() ? TEXT("Failed to clean up the joined session. Retry cleanup.") : Error, EPDSessionOperation::JoinCleanup);
		return;
	}
	const FString Failure = LastJoinError;
	const EPDSessionResultCode FailureCode = LastJoinFailure.Code;
	const FGuid FailureRequestId = LastJoinFailure.RequestId;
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
		if (FlowState == EPDGameFlowState::AwaitingPassword && bHasPendingJoin && ActiveFlowRequestId == FailureRequestId)
		{
			/** 비밀번호 거절은 코드형으로만 통지하며 일반 실패 이벤트로 바꾸지 않습니다. */
			PublishFailure(FailureCode, Failure, EPDSessionOperation::Join, false, false, FailureRequestId);
		}
	}
	else
	{
		ClearPendingJoin();
		if (bCancelled)
		{
			SetFlowState(EPDGameFlowState::MainMenu);
		}
		else
		{
			FailFlow(Failure, FailureCode);
		}
		if (GetWorld() && !IsInMainMenu())
		{
			/** 생성 직후 이동에 실패해 메뉴 밖에 남아도 정리한 방을 다시 만들지 않고 메뉴만 엽니다. */
			bSessionDestroyedForMenu = true;
			BeginApprovedMainMenuReturn();
		}
	}
}

void UPDGameFlowSubsystem::ClearPendingJoin()
{
	PasswordRetryRequestId.Invalidate();
	PasswordRetryDeadlineSeconds = -1.0;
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
		BeginJoinRecovery(TEXT("Only the host can travel a created session to the station."), EPDSessionResultCode::NotHost);
		return;
	}

	const FString StationMap = GetConfiguredMapPackageName(true);
	if (StationMap.IsEmpty())
	{
		BeginJoinRecovery(TEXT("Station map is not configured."), EPDSessionResultCode::InvalidMapConfiguration);
		return;
	}

	SetFlowState(EPDGameFlowState::TravelingToStation);
	if (!World->ServerTravel(FString::Printf(TEXT("%s?listen"), *StationMap), true))
	{
		BeginJoinRecovery(TEXT("캠프 이동이 거절되어 생성한 세션을 정리합니다."), EPDSessionResultCode::TravelFailed);
	}
}

void UPDGameFlowSubsystem::TravelClientToStation(const FString& ConnectString, const FString& Password)
{
	APlayerController* PlayerController = GetLocalPlayerController();
	if (!PlayerController || ConnectString.IsEmpty())
	{
		BeginJoinRecovery(TEXT("Unable to find a local player controller or station connection address."),
			PlayerController ? EPDSessionResultCode::AddressUnavailable : EPDSessionResultCode::LocalPlayerUnavailable);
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
	FString Destination;
	if (!ResolvePartyDestination(bToRaid, Destination, OutError))
	{
		return false;
	}
	if (!World->GetAuthGameMode()->bUseSeamlessTravel || !World->GetAuthGameMode()->CanServerTravel(Destination, true))
	{
		OutError = TEXT("The current GameMode must allow Seamless Travel to the destination.");
		return false;
	}
	return true;
}

bool UPDGameFlowSubsystem::ResolvePartyDestination(const bool bToRaid, FString& OutMap, FString& OutError) const
{
	OutMap.Reset();
	if (bToRaid)
	{
		const APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
		if (!Mode)
		{
			OutError = TEXT("지역 선택이 확정된 정거장 서버에서만 출격할 수 있습니다.");
			return false;
		}
		return Mode->GetSelectedRaidMap(OutMap, OutError);
	}
	OutMap = GetConfiguredMapPackageName(true);
	if (OutMap.IsEmpty() || OutMap == GetConfiguredMapPackageName(false) || !FPackageName::DoesPackageExist(OutMap))
	{
		OutError = TEXT("유효한 캠프 맵 설정이 필요합니다.");
		OutMap.Reset();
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
	BeginFlowRequest(EPDSessionOperation::TravelToRaid);
	FString Error;
	if (!TravelParty(true, Error))
	{
		StationMode->RestoreAfterTravelFailure();
		UE_LOG(LogPDSession, Error, TEXT("Raid travel rejected: %s"), *Error);
		PublishFailure(EPDSessionResultCode::TravelFailed, Error, EPDSessionOperation::TravelToRaid);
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
	BeginFlowRequest(EPDSessionOperation::ReturnToStation);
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
	FString Destination;
	if (!ResolvePartyDestination(bToRaid, Destination, OutError))
	{
		return false;
	}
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
