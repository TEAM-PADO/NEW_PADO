#include "Core/Session/PDSessionSubsystem.h"

#include "PADO.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Hash/Blake3.h"
#include "Misc/Base64.h"
#include "Misc/Guid.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSessionSettings.h"
#include "OnlineSubsystem.h"

#if WITH_PD_STEAM_LOBBY_VISIBILITY
#include "SteamSharedModule.h"
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END
#endif

namespace PDSessionKeys
{
	const FName ProductId(TEXT("PADO_ProductId"));
	const FName RoomName(TEXT("PADO_RoomName"));
	const FName Visibility(TEXT("PADO_AccessType"));
	const FName GamePlayers(TEXT("PADO_GamePlayers"));
}

namespace
{
	/** 온라인 목록은 주기적으로 갱신하며 실패 시 매 프레임 재요청하지 않습니다. */
	constexpr float PopulationRefreshSeconds = 1.0f;
	constexpr double PopulationRetrySeconds = 5.0;
	constexpr double InvisibleRetrySeconds = 5.0;
	FString CreatePasswordVerifier(const FString& Password, const FString& Salt)
	{
		const FString SaltedPassword = Salt + TEXT(":") + Password;
		FTCHARToUTF8 Utf8Password(*SaltedPassword);
		return LexToString(FBlake3::HashBuffer(Utf8Password.Get(), Utf8Password.Length()));
	}
}

void UPDSessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (IOnlineSubsystem* OnlineSubsystem = IOnlineSubsystem::Get())
	{
		SessionProvider = OnlineSubsystem->GetSubsystemName();
		SessionInterface = OnlineSubsystem->GetSessionInterface();
		IdentityInterface = OnlineSubsystem->GetIdentityInterface();
	}

	if (!SessionInterface.IsValid())
	{
		UE_LOG(LogPDSession, Error, TEXT("PDSessionSubsystem: OnlineSession interface is unavailable. Check OnlineSubsystem configuration."));
		return;
	}

	CreateHandle = SessionInterface->AddOnCreateSessionCompleteDelegate_Handle(
		FOnCreateSessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleCreateComplete));
	JoinHandle = SessionInterface->AddOnJoinSessionCompleteDelegate_Handle(
		FOnJoinSessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleJoinComplete));
	DestroyHandle = SessionInterface->AddOnDestroySessionCompleteDelegate_Handle(
		FOnDestroySessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleDestroyComplete));
	FindHandle = SessionInterface->AddOnFindSessionsCompleteDelegate_Handle(
		FOnFindSessionsCompleteDelegate::CreateUObject(this, &ThisClass::HandleFindComplete));
	ExternalInviteHandle = SessionInterface->AddOnSessionUserInviteAcceptedDelegate_Handle(
		FOnSessionUserInviteAcceptedDelegate::CreateUObject(this, &ThisClass::HandleExternalInviteAccepted));
	PopulationUpdateHandle = SessionInterface->AddOnUpdateSessionCompleteDelegate_Handle(
		FOnUpdateSessionCompleteDelegate::CreateUObject(this, &ThisClass::HandlePopulationUpdateComplete));
	PopulationTicker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &ThisClass::RefreshAdvertisedPopulation), PopulationRefreshSeconds);
}

void UPDSessionSubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(PopulationTicker);
	PopulationTicker.Reset();
	if (SessionInterface.IsValid())
	{
		SessionInterface->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
		SessionInterface->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
		SessionInterface->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
		SessionInterface->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
		SessionInterface->ClearOnSessionUserInviteAcceptedDelegate_Handle(ExternalInviteHandle);
		SessionInterface->ClearOnUpdateSessionCompleteDelegate_Handle(PopulationUpdateHandle);
	}

	ActiveSearch.Reset();
	ClearActiveSessionAccess();
	ClearPendingSessionAccess();
	SessionInterface.Reset();
	IdentityInterface.Reset();
	Super::Deinitialize();
}

void UPDSessionSubsystem::CreateSession(const FPDSessionSettings& Settings, const FString& Password)
{
	if (Operation != EOperation::None)
	{
		FailCreate(TEXT("Another session operation is already in progress."), EPDSessionResultCode::OperationInProgress, true);
		return;
	}
	ActiveRequestId = FGuid::NewGuid();

	if (!SessionInterface.IsValid())
	{
		FailCreate(TEXT("Online session interface is unavailable."), EPDSessionResultCode::ServiceUnavailable);
		return;
	}

	if (!GetLocalPlayer())
	{
		FailCreate(TEXT("No local player is available."), EPDSessionResultCode::LocalPlayerUnavailable);
		return;
	}

	PendingCreateSettings = Settings;
	PendingCreateSettings.ProductId = PendingCreateSettings.ProductId.TrimStartAndEnd();
	PendingCreateSettings.RoomName = PendingCreateSettings.RoomName.TrimStartAndEnd();
	PendingCreateSettings.MaxConnections = FMath::Clamp(PendingCreateSettings.MaxConnections, 1, 4);

	if (PendingCreateSettings.ProductId.IsEmpty())
	{
		FailCreate(TEXT("ProductId must not be empty."), EPDSessionResultCode::InvalidArgument);
		return;
	}

	if (PendingCreateSettings.Visibility == EPDSessionVisibility::PasswordProtected
		&& !PDSessionAccess::IsValidPasswordFormat(Password))
	{
		FailCreate(TEXT("Password-protected sessions require a 4-16 character alphanumeric password."), EPDSessionResultCode::PasswordFormatInvalid);
		return;
	}

	if (PendingCreateSettings.Visibility == EPDSessionVisibility::Public && !Password.IsEmpty())
	{
		FailCreate(TEXT("Public sessions must not specify a password."), EPDSessionResultCode::InvalidArgument);
		return;
	}

	ConfigurePendingSessionAccess(PendingCreateSettings, Password);

	if (SessionInterface->GetNamedSession(NAME_GameSession))
	{
		Operation = EOperation::Destroying;
		bCreateAfterDestroy = true;
		if (!SessionInterface->DestroySession(NAME_GameSession))
		{
			bCreateAfterDestroy = false;
			Operation = EOperation::None;
			ClearPendingSessionAccess();
			FailCreate(TEXT("Could not destroy the existing session before creation."), EPDSessionResultCode::DestroyFailed);
		}
		return;
	}

	BeginCreate(PendingCreateSettings);
}

void UPDSessionSubsystem::FindSessions(const FString& ProductId, const int32 MaxResults)
{
	if (Operation != EOperation::None)
	{
		PublishOperationResult(EPDSessionOperation::Search, EPDSessionResultCode::OperationInProgress,
			TEXT("Another session operation is already in progress."), {}, {}, true);
		return;
	}
	ActiveRequestId = FGuid::NewGuid();
	if (!SessionInterface.IsValid() || !GetLocalPlayer())
	{
		PublishOperationResult(EPDSessionOperation::Search, !SessionInterface.IsValid()
			? EPDSessionResultCode::ServiceUnavailable : EPDSessionResultCode::LocalPlayerUnavailable,
			TEXT("Online session interface or local player is unavailable."));
		return;
	}

	PendingSearchProductId = ProductId.TrimStartAndEnd();
	if (PendingSearchProductId.IsEmpty())
	{
		PublishOperationResult(EPDSessionOperation::Search, EPDSessionResultCode::InvalidArgument, TEXT("ProductId must not be empty."));
		return;
	}

	ActiveSearch = MakeShared<FOnlineSessionSearch>();
	ActiveSearch->MaxSearchResults = FMath::Clamp(MaxResults, 1, 100);
	ActiveSearch->bIsLanQuery = false;
	ActiveSearch->QuerySettings.Set(SEARCH_LOBBIES, true, EOnlineComparisonOp::Equals);
	ActiveSearch->QuerySettings.Set(PDSessionKeys::ProductId, PendingSearchProductId, EOnlineComparisonOp::Equals);

	Operation = EOperation::Finding;
	if (!SessionInterface->FindSessions(GetLocalPlayer()->GetControllerId(), ActiveSearch.ToSharedRef()))
	{
		Operation = EOperation::None;
		PublishOperationResult(EPDSessionOperation::Search, EPDSessionResultCode::SearchFailed,
			TEXT("FindSessions was rejected immediately by the online subsystem."));
	}
}

void UPDSessionSubsystem::JoinSession(const FBlueprintSessionResult& SessionResult)
{
	if (Operation != EOperation::None)
	{
		FailJoin(TEXT("Another session operation is already in progress."), EPDSessionResultCode::OperationInProgress, true);
		return;
	}
	ActiveRequestId = FGuid::NewGuid();

	if (!SessionInterface.IsValid() || !GetLocalPlayer())
	{
		FailJoin(TEXT("Online session interface or local player is unavailable."), !SessionInterface.IsValid()
			? EPDSessionResultCode::ServiceUnavailable : EPDSessionResultCode::LocalPlayerUnavailable);
		return;
	}

	if (!SessionResult.OnlineResult.IsValid())
	{
		FailJoin(TEXT("The selected session result is invalid or expired."), EPDSessionResultCode::SessionUnavailable);
		return;
	}

	/** 검색 결과는 과거 스냅샷입니다. 최종 입장은 OSS와 서버의 현재 정원 검사에 맡깁니다. */

	PendingJoinResult = SessionResult;
	if (SessionInterface->GetNamedSession(NAME_GameSession))
	{
		Operation = EOperation::Destroying;
		bJoinAfterDestroy = true;
		if (!SessionInterface->DestroySession(NAME_GameSession))
		{
			bJoinAfterDestroy = false;
			Operation = EOperation::None;
			FailJoin(TEXT("Could not leave the existing session before joining."), EPDSessionResultCode::DestroyFailed);
		}
		return;
	}

	BeginJoin();
}

void UPDSessionSubsystem::BeginJoin()
{
	/** 기존 방 정리 중 플레이어가 사라졌거나 검색 결과가 무효가 된 경우도 다시 검사합니다. */
	if (!SessionInterface.IsValid() || !GetLocalPlayer() || !PendingJoinResult.OnlineResult.IsValid())
	{
		Operation = EOperation::None;
		FailJoin(TEXT("Online session interface, local player or selected session is unavailable."),
			!SessionInterface.IsValid() ? EPDSessionResultCode::ServiceUnavailable
			: !GetLocalPlayer() ? EPDSessionResultCode::LocalPlayerUnavailable : EPDSessionResultCode::SessionUnavailable);
		return;
	}
	Operation = EOperation::Joining;
	if (!SessionInterface->JoinSession(GetLocalPlayer()->GetControllerId(), NAME_GameSession, PendingJoinResult.OnlineResult))
	{
		Operation = EOperation::None;
		FailJoin(TEXT("JoinSession was rejected immediately by the online subsystem."));
	}
}

void UPDSessionSubsystem::DestroySession()
{
	if (Operation != EOperation::None)
	{
		PublishOperationResult(EPDSessionOperation::Destroy, EPDSessionResultCode::OperationInProgress,
			TEXT("Another session operation is already in progress."), {}, {}, true);
		return;
	}
	ActiveRequestId = FGuid::NewGuid();

	if (!SessionInterface.IsValid())
	{
		PublishOperationResult(EPDSessionOperation::Destroy, EPDSessionResultCode::ServiceUnavailable,
			TEXT("Online session interface is unavailable."));
		return;
	}

	if (!SessionInterface->GetNamedSession(NAME_GameSession))
	{
		/** 실제 세션이 없어도 이전 바인딩·서버 캐시가 다음 메뉴 참가로 넘어가지 않게 정리합니다. */
		ClearActiveSessionAccess();
		PublishOperationResult(EPDSessionOperation::Destroy, EPDSessionResultCode::Success);
		return;
	}

	Operation = EOperation::Destroying;
	if (!SessionInterface->DestroySession(NAME_GameSession))
	{
		Operation = EOperation::None;
		PublishOperationResult(EPDSessionOperation::Destroy, EPDSessionResultCode::DestroyFailed,
			TEXT("DestroySession was rejected immediately by the online subsystem."));
	}
}

bool UPDSessionSubsystem::IsOperationInProgress() const
{
	return Operation != EOperation::None;
}

bool UPDSessionSubsystem::IsCurrentSessionFull() const
{
	const int32 Maximum = GetCurrentSessionMaxPlayers();
	return Maximum > 0 && CountGamePlayers(GetWorld()) >= Maximum;
}

int32 UPDSessionSubsystem::GetCurrentSessionMaxPlayers() const
{
	const FNamedOnlineSession* Session = SessionInterface.IsValid()
		? SessionInterface->GetNamedSession(NAME_GameSession)
		: nullptr;
	return Session ? FMath::Clamp(Session->SessionSettings.NumPublicConnections, 1, 4) : 0;
}

int32 UPDSessionSubsystem::CountGamePlayers(const UWorld* World)
{
	int32 Count = 0;
	if (World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (IsValid(It->Get()) && !It->Get()->IsActorBeingDestroyed())
			{
				++Count;
			}
		}
	}
	return Count;
}

bool UPDSessionSubsystem::RefreshAdvertisedPopulation(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	FNamedOnlineSession* Session = SessionInterface.IsValid() ? SessionInterface->GetNamedSession(NAME_GameSession) : nullptr;
	RetryInvisibleLobby(Session);
	if (!World || !World->IsGameWorld()
		|| World->GetNetMode() == NM_Client || !World->GetAuthGameMode() || World->IsInSeamlessTravel()
		|| !World->NextURL.IsEmpty())
	{
		return true;
	}
	UpdateAdvertisedPopulation(Session, CountGamePlayers(World));
	return true;
}

void UPDSessionSubsystem::UpdateAdvertisedPopulation(const FNamedOnlineSession* Session, const int32 PlayerCount)
{
	if (!SessionInterface.IsValid() || !IsLocalSessionHost(Session) || !Session->SessionInfo.IsValid()
		|| !Session->SessionInfo->IsValid() || Operation != EOperation::None || bPopulationUpdateInFlight
		|| FPlatformTime::Seconds() < NextPopulationRetryTime)
	{
		return;
	}
	const int32 Current = FMath::Clamp(PlayerCount, 0, GetCurrentSessionMaxPlayers());
	if (Current == 0 || Current == PublishedPopulation)
	{
		return;
	}
	FOnlineSessionSettings UpdatedSettings = Session->SessionSettings;
	UpdatedSettings.Set(PDSessionKeys::GamePlayers, Current, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	UpdatingPopulation = Current;
	UpdatingSessionId = Session->SessionInfo->GetSessionId().ToString();
	bPopulationUpdateInFlight = true;
	if (!SessionInterface->UpdateSession(NAME_GameSession, UpdatedSettings, true))
	{
		bPopulationUpdateInFlight = false;
		NextPopulationRetryTime = FPlatformTime::Seconds() + PopulationRetrySeconds;
		UE_LOG(LogPDSession, Warning, TEXT("PD.Session.Population: update rejected. Retrying in %.0f seconds."), PopulationRetrySeconds);
	}
}

void UPDSessionSubsystem::HandlePopulationUpdateComplete(const FName SessionName, const bool bSuccess)
{
	if (SessionName != NAME_GameSession || !bPopulationUpdateInFlight)
	{
		return;
	}
	bPopulationUpdateInFlight = false;
	const FNamedOnlineSession* Session = SessionInterface.IsValid() ? SessionInterface->GetNamedSession(NAME_GameSession) : nullptr;
	/** 이전 세션의 늦은 갱신 완료를 새 방의 광고 성공으로 기록하지 않습니다. */
	if (!IsLocalSessionHost(Session) || !Session->SessionInfo.IsValid()
		|| Session->SessionInfo->GetSessionId().ToString() != UpdatingSessionId)
	{
		return;
	}
	/** UpdateSession은 실패 전에도 Public 유형을 적용할 수 있으므로 성공·실패 모두 복구합니다. */
	ApplyInvisibleLobby(Session, TEXT("PopulationUpdate"));
	if (bSuccess)
	{
		PublishedPopulation = UpdatingPopulation;
		UE_LOG(LogPDSession, Display, TEXT("PD.Session.Population: advertised %d/%d game players."),
			PublishedPopulation, GetCurrentSessionMaxPlayers());
	}
	else
	{
		NextPopulationRetryTime = FPlatformTime::Seconds() + PopulationRetrySeconds;
		UE_LOG(LogPDSession, Warning, TEXT("PD.Session.Population: update failed. Retrying in %.0f seconds."), PopulationRetrySeconds);
	}
}

bool UPDSessionSubsystem::IsLocalSessionHost(const FNamedOnlineSession* Session) const
{
	if (!Session || Session->SessionName != NAME_GameSession || !IdentityInterface.IsValid()
		|| Session->SessionState == EOnlineSessionState::NoSession || Session->SessionState == EOnlineSessionState::Destroying
		|| Session->HostingPlayerNum < 0 || Session->HostingPlayerNum >= MAX_LOCAL_PLAYERS
		|| !Session->OwningUserId.IsValid() || !Session->OwningUserId->IsValid())
	{
		return false;
	}
	const FUniqueNetIdPtr LocalUserId = IdentityInterface->GetUniquePlayerId(Session->HostingPlayerNum);
	return LocalUserId.IsValid() && LocalUserId->IsValid()
		&& LocalUserId->GetType() == Session->OwningUserId->GetType() && *LocalUserId == *Session->OwningUserId;
}

uint64 UPDSessionSubsystem::GetInvisibleLobbyTarget(const FNamedOnlineSession* Session) const
{
	if (SessionProvider != FName(TEXT("STEAM")) || !IsLocalSessionHost(Session)
		|| Session->SessionSettings.bIsLANMatch || !Session->SessionSettings.bUseLobbiesIfAvailable
		|| !Session->SessionInfo.IsValid()
		|| !Session->SessionInfo->IsValid())
	{
		return 0;
	}
	uint64 LobbyId = 0;
	const FString Id = Session->SessionInfo->GetSessionId().ToString();
	/** Steam 이외의 ID나 숫자 뒤에 다른 문자가 붙은 값을 SDK에 넘기지 않습니다. */
	if (Id.IsEmpty() || !LexTryParseString(LobbyId, *Id) || LobbyId == 0 || LexToString(LobbyId) != Id)
	{
		return 0;
	}
	return LobbyId;
}

bool UPDSessionSubsystem::ApplyInvisibleLobby(const FNamedOnlineSession* Session, const TCHAR* Reason)
{
	const uint64 LobbyId = Operation != EOperation::Destroying ? GetInvisibleLobbyTarget(Session) : 0;
	if (LobbyId == 0)
	{
		UE_LOG(LogPDSession, Verbose, TEXT("PD.Session.LobbyVisibility: skipped. Reason=%s Provider=%s LocalOwner=%d."),
			Reason, *SessionProvider.ToString(), IsLocalSessionHost(Session));
		return false;
	}
	bool bApplied = false;
#if WITH_DEV_AUTOMATION_TESTS
	if (AutomationSetInvisibleLobby)
	{
		bApplied = AutomationSetInvisibleLobby(LobbyId);
	}
	else
#endif
	{
#if WITH_PD_STEAM_LOBBY_VISIBILITY
		/** OSS의 기존 SDK 수명을 사용하며 별도의 SteamAPI_Init/Shutdown을 호출하지 않습니다. */
		if (FSteamSharedModule::IsAvailable() && FSteamSharedModule::Get().AreSteamDllsLoaded())
		{
			ISteamMatchmaking* Matchmaking = SteamMatchmaking();
			ISteamUser* User = SteamUser();
			ISteamFriends* Friends = SteamFriends();
			const CSteamID Lobby(LobbyId);
			if (Matchmaking && User && Friends && Lobby.IsValid() && Lobby.IsLobby()
				&& Matchmaking->GetLobbyOwner(Lobby) == User->GetSteamID())
			{
				const bool bInvisible = Matchmaking->SetLobbyType(Lobby, k_ELobbyTypeInvisible);
				/** 다른 상태·파티 표시는 건드리지 않고 남아 있을 수 있는 접속 키만 지웁니다. */
				const bool bConnectCleared = Friends->SetRichPresence("connect", nullptr);
				bApplied = bInvisible && bConnectCleared;
			}
		}
#endif
	}
	if (bApplied)
	{
		PendingInvisibleLobbyId = 0;
		NextInvisibleRetryTime = 0.0;
		UE_LOG(LogPDSession, Display, TEXT("PD.Session.LobbyVisibility: Invisible applied. Reason=%s Lobby=%llu. In-game search/join unchanged."), Reason, LobbyId);
	}
	else
	{
		PendingInvisibleLobbyId = LobbyId;
		NextInvisibleRetryTime = FPlatformTime::Seconds() + InvisibleRetrySeconds;
		UE_LOG(LogPDSession, Warning, TEXT("PD.Session.LobbyVisibility: Invisible apply failed. Reason=%s Lobby=%llu. Retrying in %.0f seconds; external joins remain blocked."),
			Reason, LobbyId, InvisibleRetrySeconds);
	}
	return bApplied;
}

void UPDSessionSubsystem::RetryInvisibleLobby(const FNamedOnlineSession* Session)
{
	if (PendingInvisibleLobbyId == 0 || Operation == EOperation::Destroying)
	{
		return;
	}
	if (GetInvisibleLobbyTarget(Session) != PendingInvisibleLobbyId)
	{
		PendingInvisibleLobbyId = 0;
		NextInvisibleRetryTime = 0.0;
		return;
	}
	if (!bPopulationUpdateInFlight && FPlatformTime::Seconds() >= NextInvisibleRetryTime)
	{
		ApplyInvisibleLobby(Session, TEXT("Retry"));
	}
}

bool UPDSessionSubsystem::HasActiveSession() const
{
	return SessionInterface.IsValid() && SessionInterface->GetNamedSession(NAME_GameSession) != nullptr;
}

bool UPDSessionSubsystem::IsActiveSessionPasswordProtected() const
{
	return bActiveSessionPasswordProtected;
}

bool UPDSessionSubsystem::VerifyActiveSessionPassword(const FString& Password) const
{
	return bActiveSessionPasswordProtected
		&& PDSessionAccess::IsValidPasswordFormat(Password)
		&& ActivePasswordVerifier == CreatePasswordVerifier(Password, ActivePasswordSalt);
}

bool UPDSessionSubsystem::ValidateActiveSessionPassword(const FString& SteamId, const FString& Password, FString& OutError)
{
	OutError.Reset();
	if (SteamId.IsEmpty())
	{
		OutError = PDSessionAccess::IdentityRequiredError;
		return false;
	}
	const FDateTime Now = FDateTime::UtcNow();
	const FPasswordAttemptState* Existing = PasswordAttemptsBySteamId.Find(SteamId);
	if (Existing && Existing->RetryAllowedAt > Now)
	{
		OutError = PDSessionAccess::PasswordCooldownError;
		return false;
	}
	if (!VerifyActiveSessionPassword(Password))
	{
		FPasswordAttemptState& Attempt = PasswordAttemptsBySteamId.FindOrAdd(SteamId);
		constexpr int32 MaxFailures = 5;
		constexpr double RetryDelaySeconds = 60.0;
		OutError = PDSessionAccess::IncorrectPasswordError;
		if (++Attempt.FailureCount >= MaxFailures)
		{
			Attempt.FailureCount = 0;
			Attempt.RetryAllowedAt = Now + FTimespan::FromSeconds(RetryDelaySeconds);
			/** @brief 제한을 시작한 다섯 번째 응답부터 기존 UI와 코드형 결과에 대기를 알립니다. */
			OutError = PDSessionAccess::PasswordCooldownError;
		}
		return false;
	}
	PasswordAttemptsBySteamId.Remove(SteamId);
	return true;
}

void UPDSessionSubsystem::BeginCreate(const FPDSessionSettings& Settings)
{
	ClearActiveSessionAccess();
	bActiveSessionPasswordProtected = bPendingSessionPasswordProtected;
	ActivePasswordSalt = MoveTemp(PendingPasswordSalt);
	ActivePasswordVerifier = MoveTemp(PendingPasswordVerifier);
	ClearPendingSessionAccess();

	const FOnlineSessionSettings OnlineSettings = BuildOnlineSettings(Settings);
	Operation = EOperation::Creating;
	if (!SessionInterface->CreateSession(GetLocalPlayer()->GetControllerId(), NAME_GameSession, OnlineSettings))
	{
		Operation = EOperation::None;
		ClearActiveSessionAccess();
		FailCreate(TEXT("CreateSession was rejected immediately by the online subsystem."));
	}
}

FOnlineSessionSettings UPDSessionSubsystem::BuildOnlineSettings(const FPDSessionSettings& Settings)
{
	FOnlineSessionSettings OnlineSettings;
	OnlineSettings.bIsLANMatch = Settings.bIsLANMatch;
	OnlineSettings.NumPublicConnections = Settings.MaxConnections;
	OnlineSettings.bAllowJoinInProgress = Settings.bAllowJoinInProgress;
	OnlineSettings.bAllowInvites = false;
	OnlineSettings.bShouldAdvertise = true;
	/** 기존 Steam 로비 검색·참가에 사용하는 Presence는 유지하고 외부 참가 허용만 해제합니다. */
	OnlineSettings.bUsesPresence = true;
	OnlineSettings.bAllowJoinViaPresence = false;
	OnlineSettings.bAllowJoinViaPresenceFriendsOnly = false;
	OnlineSettings.bUseLobbiesIfAvailable = Settings.bUseLobbiesIfAvailable;
	/** Listen 호스트 1명으로 시작하며 실제 접속 인원은 이후 호스트가 갱신합니다. */
	OnlineSettings.Set(PDSessionKeys::GamePlayers, 1, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	OnlineSettings.Set(PDSessionKeys::ProductId, Settings.ProductId, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	OnlineSettings.Set(PDSessionKeys::Visibility, static_cast<int32>(Settings.Visibility), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	OnlineSettings.Set(
		PDSessionKeys::RoomName,
		FString::Printf(TEXT("B64:%s"), *FBase64::Encode(Settings.RoomName)),
		EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);

	return OnlineSettings;
}

void UPDSessionSubsystem::HandleExternalInviteAccepted(bool, int32, FUniqueNetIdPtr, const FOnlineSessionSearchResult&)
{
	/** 외부 요청에는 JoinSession·세션 파기·GameFlow 전달을 하지 않아 목록 참가와 현재 파티를 보존합니다. */
	UE_LOG(LogPDSession, Display, TEXT("PD.Session.ExternalJoin: ignored Steam invite/friend join. Use the in-game room list."));
}

void UPDSessionSubsystem::HandleCreateComplete(const FName SessionName, const bool bSuccess)
{
	if (SessionName != NAME_GameSession || Operation != EOperation::Creating)
	{
		return;
	}
	Operation = EOperation::None;
	if (!bSuccess)
	{
		ClearActiveSessionAccess();
	}
	else
	{
		ApplyInvisibleLobby(SessionInterface.IsValid() ? SessionInterface->GetNamedSession(NAME_GameSession) : nullptr, TEXT("Create"));
	}
	PublishOperationResult(EPDSessionOperation::Create, bSuccess ? EPDSessionResultCode::Success : EPDSessionResultCode::CreateFailed,
		bSuccess ? FString() : TEXT("The online subsystem failed to create the session."));
}

void UPDSessionSubsystem::HandleJoinComplete(FName SessionName, const EOnJoinSessionCompleteResult::Type Result)
{
	if (SessionName != NAME_GameSession || Operation != EOperation::Joining)
	{
		return;
	}
	Operation = EOperation::None;

	FString ConnectString;
	if (Result == EOnJoinSessionCompleteResult::Success && SessionInterface.IsValid()
		&& SessionInterface->GetResolvedConnectString(SessionName, ConnectString))
	{
		PublishOperationResult(EPDSessionOperation::Join, EPDSessionResultCode::Success, {}, ConnectString);
		return;
	}
	EPDSessionResultCode Code = EPDSessionResultCode::JoinFailed;
	switch (Result)
	{
	case EOnJoinSessionCompleteResult::SessionIsFull: Code = EPDSessionResultCode::SessionFull; break;
	case EOnJoinSessionCompleteResult::SessionDoesNotExist: Code = EPDSessionResultCode::SessionUnavailable; break;
	case EOnJoinSessionCompleteResult::AlreadyInSession: Code = EPDSessionResultCode::AlreadyInSession; break;
	case EOnJoinSessionCompleteResult::CouldNotRetrieveAddress:
	case EOnJoinSessionCompleteResult::Success: Code = EPDSessionResultCode::AddressUnavailable; break;
	default: break;
	}

	const FString Error = Result == EOnJoinSessionCompleteResult::SessionIsFull
		? PDSessionAccess::SessionFullError
		: TEXT("Unable to resolve or join the session.");
	FailJoin(Error, Code);
}

void UPDSessionSubsystem::HandleDestroyComplete(FName SessionName, const bool bSuccess)
{
	if (SessionName != NAME_GameSession || Operation != EOperation::Destroying)
	{
		return;
	}
	Operation = EOperation::None;

	if (bCreateAfterDestroy)
	{
		bCreateAfterDestroy = false;
		if (bSuccess)
		{
			ClearActiveSessionAccess();
			BeginCreate(PendingCreateSettings);
		}
		else
		{
			ClearPendingSessionAccess();
			FailCreate(TEXT("Could not destroy the existing session before creation."), EPDSessionResultCode::DestroyFailed);
		}
		return;
	}

	if (bJoinAfterDestroy)
	{
		bJoinAfterDestroy = false;
		if (bSuccess)
		{
			ClearActiveSessionAccess();
			BeginJoin();
		}
		else
		{
			FailJoin(TEXT("Could not leave the existing session before joining."), EPDSessionResultCode::DestroyFailed);
		}
		return;
	}

	if (bSuccess)
	{
		ClearActiveSessionAccess();
	}

	PublishOperationResult(EPDSessionOperation::Destroy, bSuccess ? EPDSessionResultCode::Success : EPDSessionResultCode::DestroyFailed,
		bSuccess ? FString() : TEXT("The online subsystem failed to destroy the session."));
}

void UPDSessionSubsystem::ConfigurePendingSessionAccess(const FPDSessionSettings& Settings, const FString& Password)
{
	ClearPendingSessionAccess();
	bPendingSessionPasswordProtected = Settings.Visibility == EPDSessionVisibility::PasswordProtected;
	if (bPendingSessionPasswordProtected)
	{
		PendingPasswordSalt = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		PendingPasswordVerifier = CreatePasswordVerifier(Password, PendingPasswordSalt);
	}
}

void UPDSessionSubsystem::ClearActiveSessionAccess()
{
	PendingInvisibleLobbyId = 0;
	NextInvisibleRetryTime = 0.0;
	PublishedPopulation = INDEX_NONE;
	NextPopulationRetryTime = 0.0;
	/** 개인 프로필의 세션 바인딩과 서버 캐시는 OSS 세션 수명에서만 초기화합니다. */
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UPDProfileSubsystem* Profile = Instance->GetSubsystem<UPDProfileSubsystem>())
		{
			Profile->ReleaseSessionBinding();
		}
		if (UPDSessionProfileSubsystem* Profiles = Instance->GetSubsystem<UPDSessionProfileSubsystem>())
		{
			Profiles->ResetSession();
		}
	}
	PasswordAttemptsBySteamId.Reset();
	bActiveSessionPasswordProtected = false;
	ActivePasswordSalt.Reset();
	ActivePasswordVerifier.Reset();
}

void UPDSessionSubsystem::ClearPendingSessionAccess()
{
	bPendingSessionPasswordProtected = false;
	PendingPasswordSalt.Reset();
	PendingPasswordVerifier.Reset();
}

void UPDSessionSubsystem::HandleFindComplete(const bool bSuccess)
{
	if (Operation != EOperation::Finding)
	{
		return;
	}
	Operation = EOperation::None;
	TArray<FPDSessionEntry> Entries;
	const int32 SearchResultCount = ActiveSearch.IsValid() ? ActiveSearch->SearchResults.Num() : 0;

	if (bSuccess && ActiveSearch.IsValid())
	{
		for (const FOnlineSessionSearchResult& Result : ActiveSearch->SearchResults)
		{
			FString ProductId;
			int32 VisibilityValue = INDEX_NONE;
			if (!Result.IsValid()
				|| !Result.Session.SessionSettings.Get(PDSessionKeys::ProductId, ProductId)
				|| ProductId != PendingSearchProductId
				|| !Result.Session.SessionSettings.Get(PDSessionKeys::Visibility, VisibilityValue)
				|| (VisibilityValue != static_cast<int32>(EPDSessionVisibility::Public)
					&& VisibilityValue != static_cast<int32>(EPDSessionVisibility::PasswordProtected)))
			{
				continue;
			}

			FPDSessionEntry& Entry = Entries.AddDefaulted_GetRef();
			FString EncodedRoomName;
			Result.Session.SessionSettings.Get(PDSessionKeys::RoomName, EncodedRoomName);
			Entry.RoomName = EncodedRoomName.StartsWith(TEXT("B64:"))
				&& FBase64::Decode(EncodedRoomName.RightChop(4), Entry.RoomName)
				? Entry.RoomName
				: EncodedRoomName;
			if (Entry.RoomName.IsEmpty())
			{
				Entry.RoomName = Result.Session.OwningUserName;
			}

			Entry.HostName = Result.Session.OwningUserName;
			ReadSearchPopulation(Result.Session, Entry.CurrentPlayers, Entry.MaxPlayers);
			Entry.PingInMs = Result.PingInMs;
			Entry.Visibility = static_cast<EPDSessionVisibility>(VisibilityValue);
			Entry.bRequiresPassword = Entry.Visibility == EPDSessionVisibility::PasswordProtected;
			Entry.SessionResult.OnlineResult = Result;
		}
	}

	UE_LOG(LogPDSession, Display, TEXT("PDSessionSubsystem: Session search completed. Steam results: %d, PADO results: %d."), SearchResultCount, Entries.Num());
	ActiveSearch.Reset();
	PublishOperationResult(EPDSessionOperation::Search, bSuccess ? EPDSessionResultCode::Success : EPDSessionResultCode::SearchFailed,
		bSuccess ? FString() : TEXT("The online subsystem failed to find sessions."), {}, Entries);
}

void UPDSessionSubsystem::ReadSearchPopulation(const FOnlineSession& Session, int32& OutCurrent, int32& OutMaximum)
{
	OutMaximum = FMath::Max(0, Session.SessionSettings.NumPublicConnections);
	int32 Advertised = 0;
	OutCurrent = Session.SessionSettings.Get(PDSessionKeys::GamePlayers, Advertised)
		&& Advertised >= 0 && Advertised <= OutMaximum
		? Advertised
		: FMath::Clamp(OutMaximum - Session.NumOpenPublicConnections, 0, OutMaximum);
}

void UPDSessionSubsystem::PublishOperationResult(const EPDSessionOperation RequestOperation, const EPDSessionResultCode Code,
	const FString& Error, const FString& ConnectString, const TArray<FPDSessionEntry>& Sessions, const bool bRejectedRequest)
{
	FPDSessionOperationResult Result;
	Result.RequestId = bRejectedRequest || !ActiveRequestId.IsValid() ? FGuid::NewGuid() : ActiveRequestId;
	Result.Operation = RequestOperation;
	Result.Code = Code;
	Result.Error = PDSessionAccess::SanitizeError(Error);
	Result.ConnectString = ConnectString;
	Result.Sessions = Sessions;
	LastOperationResult = Result;
	/** 새 경로는 원본 코드와 요청 ID를 받습니다. 이후 기존 이벤트도 같은 값 사본으로 유지합니다. */
	OnOperationCompleteDetailed.Broadcast(Result);
	const bool bSuccess = Code == EPDSessionResultCode::Success;
	switch (RequestOperation)
	{
	case EPDSessionOperation::Create: OnCreateComplete.Broadcast(bSuccess, Error); break;
	case EPDSessionOperation::Join: OnJoinComplete.Broadcast(bSuccess, bSuccess ? ConnectString : Error); break;
	case EPDSessionOperation::Search: OnFindComplete.Broadcast(bSuccess, Sessions); break;
	case EPDSessionOperation::Destroy: OnDestroyComplete.Broadcast(bSuccess, Error); break;
	default: break;
	}
}

void UPDSessionSubsystem::FailCreate(const FString& Error, const EPDSessionResultCode Code, const bool bRejectedRequest)
{
	PublishOperationResult(EPDSessionOperation::Create, Code, Error, {}, {}, bRejectedRequest);
}

void UPDSessionSubsystem::FailJoin(const FString& Error, const EPDSessionResultCode Code, const bool bRejectedRequest)
{
	PublishOperationResult(EPDSessionOperation::Join, Code, Error, {}, {}, bRejectedRequest);
}

ULocalPlayer* UPDSessionSubsystem::GetLocalPlayer() const
{
	return GetGameInstance() ? GetGameInstance()->GetFirstGamePlayer() : nullptr;
}
