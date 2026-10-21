#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UI/Common/PDUITheme.h"
#include "Internationalization/StringTable.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/Struct/PDSessionSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/PendingNetGame.h"
#include "GameFramework/PlayerController.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/Struct/PDProfileOperationResult.h"
#include "Core/Profile/Struct/PDProfileSlotInfo.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"
#include "UI/Common/Struct/PDConfirmDialogArgs.h"

namespace PDFrontEndViewModel
{
	/** 코어의 비밀번호 재시도 대기와 같은 값이다. 코어가 남은 시간을 알려 주면 그 값을 쓴다. */
	constexpr double PasswordRetryDelaySeconds = 60.0;
	constexpr int32 MinPasswordLength = 4;
	constexpr int32 MaxPasswordLength = 16;
}

FText UPDFrontEndViewModel::Text(const TCHAR* Key)
{
	const UStringTable* Table = UPDUITheme::Get()->FrontEndTextTable;
	const FName TableId = Table ? Table->GetStringTableId() : FName(TEXT("/Game/PADO/UI/Localization/ST_FrontEnd.ST_FrontEnd"));
	return FText::FromStringTable(TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

void UPDFrontEndViewModel::SetStatus(FText Message)
{
	UE_MVVM_SET_PROPERTY_VALUE(StatusText, Message);
}

TArray<FPDFrontEndSession> UPDFrontEndViewModel::GetFilteredSessions(const FString& SearchText) const
{
	const FString Query = SearchText.TrimStartAndEnd();
	return Sessions.FilterByPredicate([&Query](const FPDFrontEndSession& Entry)
	{
		return Query.IsEmpty() || Entry.DisplayName.ToString().Contains(Query, ESearchCase::IgnoreCase);
	});
}

bool UPDFrontEndViewModel::Request(FPDFrontEndRequest InRequest)
{
	if (bBusy) return false;
	const bool bExternalBackend = OnRequest.IsBound() || OnNativeRequest.IsBound();
	const bool bProfileOperation = InRequest.Operation == EPDFrontEndOperation::QuerySlots || InRequest.Operation == EPDFrontEndOperation::DeleteSlot
		|| InRequest.Operation == EPDFrontEndOperation::CreateSlot || InRequest.Operation == EPDFrontEndOperation::LoadSlot;
	// 저장 슬롯은 세션 흐름과 무관하다. 세션 요청은 메뉴 상태를 확인한다.
	if (!bExternalBackend && GameFlow && !bProfileOperation)
	{
		const EPDGameFlowState State = GameFlow->GetFlowState();
		const bool bSubmittingPassword = InRequest.Operation == EPDFrontEndOperation::JoinSession &&
			State == EPDGameFlowState::AwaitingPassword && GameFlow->HasPendingJoin();
		if (State != EPDGameFlowState::MainMenu && !bSubmittingPassword)
		{
			SetStatus(Text(TEXT("Status.SessionBusy")));
			return false;
		}
	}
	if (!bExternalBackend && InRequest.Operation == EPDFrontEndOperation::StartGame)
	{
		FString Error;
		if (!GameFlow || !GameFlow->CanEnterStationSession(Error))
		{
			SetStatus(Text(TEXT("Status.ProfileNotReady")));
			return false;
		}
	}
	if (InRequest.bFriendsOnly && !bSupportsFriendsPassword)
	{
		SetStatus(Text(TEXT("Status.FriendsPending")));
		return false;
	}
	const bool bSendsPassword = (InRequest.Operation == EPDFrontEndOperation::StartGame && InRequest.bFriendsOnly)
		|| (InRequest.Operation == EPDFrontEndOperation::JoinSession && !InRequest.Password.IsEmpty());
	if (bSendsPassword && !IsValidPasswordFormat(InRequest.Password))
	{
		SetStatus(Text(TEXT("Status.PasswordFormat")));
		return false;
	}
	if (InRequest.Operation == EPDFrontEndOperation::JoinSession && GetPasswordRetrySeconds() > 0)
	{
		UpdatePasswordRetryStatus();
		return false;
	}
	if (!bExternalBackend && (bProfileOperation ? !Profile : !GameFlow))
	{
		SetStatus(Text(TEXT("Status.BackendUnavailable")));
		return false;
	}
	InRequest.RequestId = FGuid::NewGuid();
	PendingId = InRequest.RequestId;
	PendingOperation = InRequest.Operation;
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, true);
	SetStatus(Text(TEXT("Status.Working")));
	ArmTimeout();
	if (bExternalBackend)
	{
		OnRequest.Broadcast(InRequest);
		OnNativeRequest.Broadcast(InRequest);
	}
	else if (bProfileOperation)
	{
		HandleProfileRequest(InRequest);
	}
	else
	{
		HandleSessionRequest(InRequest);
	}
	return true;
}

bool UPDFrontEndViewModel::CompleteRequest(FGuid RequestId, bool bSuccess, FText Message,
	const TArray<FPDFrontEndSlot>& NewSlots, const TArray<FPDFrontEndSession>& NewSessions)
{
	if (!bBusy || RequestId != PendingId) return false;
	if (TimerWorld.IsValid()) TimerWorld->GetTimerManager().ClearTimer(TimeoutHandle);
	PendingId.Invalidate();
	if (bSuccess)
	{
		if (PendingOperation == EPDFrontEndOperation::CreateSlot || PendingOperation == EPDFrontEndOperation::LoadSlot)
		{
			UE_MVVM_SET_PROPERTY_VALUE(bProfileSelected, true);
		}
		if (PendingOperation == EPDFrontEndOperation::QuerySlots || PendingOperation == EPDFrontEndOperation::DeleteSlot)
		{
			// Reject duplicate/out-of-range slot indices instead of presenting another player's data.
			TSet<int32> Seen;
			for (const auto& Slot : NewSlots)
			{
				if (Slot.SlotIndex < 0 || Slot.SlotIndex >= MaxSlots || Seen.Contains(Slot.SlotIndex))
				{
					UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
					SetStatus(Text(TEXT("Status.InvalidData")));
					return false;
				}
				Seen.Add(Slot.SlotIndex);
			}
			Slots = NewSlots;
			UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Slots);
			UE_MVVM_SET_PROPERTY_VALUE(bSlotsKnown, true);
		}
		if (PendingOperation == EPDFrontEndOperation::QuerySessions)
		{
			Sessions = NewSessions;
			bSessionsKnown = true;
			UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Sessions);
		}
	}
	SetStatus(Message);
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	return true;
}

void UPDFrontEndViewModel::HandleTimeout()
{
	if (GameFlow && GameFlow->GetFlowState() == EPDGameFlowState::RecoveringJoin)
	{
		ShowJoinCleanupFailed();
		return;
	}
	PendingId.Invalidate();
	BackendRequestId.Invalidate();
	PendingProfileRequestId = 0;
	bJoinRecoveryUi = false;
	bJoinCancelRequested = false;
	DeferredPassword.Reset();
	UE_MVVM_SET_PROPERTY_VALUE(bJoinCleanupFailed, false);
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	SetStatus(Text(TEXT("Status.Timeout")));
}

void UPDFrontEndViewModel::OnViewModelDeinitialized()
{
	CancelPendingJoin();
	if (GameFlow)
	{
		GameFlow->OnSessionSearchComplete.RemoveDynamic(this, &ThisClass::HandleSessionSearch);
		GameFlow->OnFlowStateChanged.RemoveDynamic(this, &ThisClass::HandleFlowState);
		GameFlow->OnFlowFailed.RemoveDynamic(this, &ThisClass::HandleFlowFailed);
		GameFlow->OnPasswordRequired.RemoveDynamic(this, &ThisClass::HandlePasswordRequired);
		GameFlow->OnPasswordRejected.RemoveDynamic(this, &ThisClass::HandlePasswordRejected);
		GameFlow->OnProfileSelectionRequired.RemoveDynamic(this, &ThisClass::HandleProfileSelectionRequired);
	}
	GameFlow = nullptr;
	if (GEngine)
	{
		GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	}
	NetworkFailureHandle.Reset();
	TravelFailureHandle.Reset();
	if (Profile)
	{
		Profile->OnProfileOperationComplete.RemoveDynamic(this, &ThisClass::HandleProfileOperation);
	}
	Profile = nullptr;
	PendingProfileRequestId = 0;
	FailedCreateSlot = INDEX_NONE;
	bJoinRecoveryUi = false;
	bJoinCancelRequested = false;
	bJoinCleanupFailed = false;
	if (const ULocalPlayer* Player = GetOwningLocalPlayer(); Player && Player->GetWorld())
	{
		Player->GetWorld()->GetTimerManager().ClearTimer(PasswordRetryHandle);
	}
	SessionEntries.Empty();
	BackendRequestId.Invalidate();
	DeferredPassword.Reset();
	if (TimerWorld.IsValid()) TimerWorld->GetTimerManager().ClearTimer(TimeoutHandle);
	TimerWorld.Reset();
	PendingId.Invalidate();
	OnRequest.Clear();
	OnNativeRequest.Clear();
}

void UPDFrontEndViewModel::OnViewModelInitialized()
{
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UGameInstance* Instance = Player ? Player->GetGameInstance() : nullptr;
	// The current session and profile APIs operate on the first local player only.
	const bool bFirstPlayer = Instance && Instance->GetFirstGamePlayer() == Player;
	Profile = bFirstPlayer ? Instance->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (Profile)
	{
		Profile->OnProfileOperationComplete.AddDynamic(this, &ThisClass::HandleProfileOperation);
	}
	GameFlow = bFirstPlayer ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!GameFlow) return;
	GameFlow->OnSessionSearchComplete.AddDynamic(this, &ThisClass::HandleSessionSearch);
	GameFlow->OnFlowStateChanged.AddDynamic(this, &ThisClass::HandleFlowState);
	GameFlow->OnFlowFailed.AddDynamic(this, &ThisClass::HandleFlowFailed);
	GameFlow->OnPasswordRequired.AddDynamic(this, &ThisClass::HandlePasswordRequired);
	GameFlow->OnPasswordRejected.AddDynamic(this, &ThisClass::HandlePasswordRejected);
	GameFlow->OnProfileSelectionRequired.AddDynamic(this, &ThisClass::HandleProfileSelectionRequired);
	// 서버가 접속을 거절하면 엔진이 월드 없이 실패를 알려 코어 흐름이 받지 못한다. 화면 요청은 여기서 바로 마무리한다.
	if (GEngine)
	{
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddWeakLambda(this,
			[this](UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type, const FString& Error)
			{
				if (IsOwnConnectionFailure(World, NetDriver)) HandleConnectionFailed(Error);
			});
		TravelFailureHandle = GEngine->OnTravelFailure().AddWeakLambda(this,
			[this](UWorld* World, ETravelFailure::Type, const FString& Error)
			{
				if (IsOwnConnectionFailure(World, nullptr)) HandleConnectionFailed(Error);
			});
	}
	bSupportsFriendsPassword = true;
	RefreshCapabilities();
	if (GameFlow->GetFlowState() == EPDGameFlowState::AwaitingProfile) HandleProfileSelectionRequired(FPDPendingJoin());
	else if (GameFlow->GetFlowState() == EPDGameFlowState::AwaitingPassword) HandlePasswordRequired(FPDPendingJoin());
}

bool UPDFrontEndViewModel::IsOwnConnectionFailure(const UWorld* World, const UNetDriver* NetDriver) const
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UGameInstance* Instance = Player ? Player->GetGameInstance() : nullptr;
	if (!Instance)
	{
		return false;
	}
	if (World)
	{
		return World->GetGameInstance() == Instance;
	}
	// 접속 단계 실패는 월드 없이 오므로, 이 게임 인스턴스의 접속 중인 드라이버인지로 구분한다(PIE 여러 창 대비).
	const FWorldContext* Context = Instance->GetWorldContext();
	return Context && Context->PendingNetGame && (!NetDriver || Context->PendingNetGame->GetNetDriver() == NetDriver);
}

void UPDFrontEndViewModel::HandleConnectionFailed(const FString& Error)
{
	const bool bTravelRequest = BackendOperation == EPDFrontEndOperation::JoinSession || BackendOperation == EPDFrontEndOperation::StartGame;
	if (!BackendRequestId.IsValid() || !bTravelRequest)
	{
		return;
	}
	UE_LOG(LogPDUI, Log, TEXT("Session connection failed: %s"), *Error);
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	CompleteSessionRequest(false, SessionErrorText(Error));
	if (Error.Contains(TEXT("Too many"))) StartPasswordRetryWait();
}

void UPDFrontEndViewModel::ArmTimeout()
{
	if (TimerWorld.IsValid()) TimerWorld->GetTimerManager().ClearTimer(TimeoutHandle);
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	TimerWorld = Player ? Player->GetWorld() : nullptr;
	if (TimerWorld.IsValid())
	{
		TimerWorld->GetTimerManager().SetTimer(TimeoutHandle, this, &ThisClass::HandleTimeout, 20.f, false);
	}
}

void UPDFrontEndViewModel::OnPlayerControllerChanged(APlayerController*)
{
	if (bBusy) ArmTimeout();
}

FText UPDFrontEndViewModel::SessionErrorText(const FString& Error)
{
	const TCHAR* Key = TEXT("Status.SessionFailed");
	if (Error.Contains(TEXT("4-16"))) Key = TEXT("Status.PasswordFormat");
	else if (Error.Contains(TEXT("Too many"))) Key = TEXT("Status.PasswordRetry");
	else if (Error.Contains(TEXT("incorrect"))) Key = TEXT("Status.PasswordIncorrect");
	else if (Error.Contains(TEXT("full"))) Key = TEXT("Status.SessionFull");
	else if (Error.Contains(TEXT("no longer accepting"))) Key = TEXT("Status.JoinClosed");
	else if (Error.Contains(TEXT("expired")) || Error.Contains(TEXT("invalid"))) Key = TEXT("Status.SessionExpired");
	else if (Error.Contains(TEXT("already in progress"))) Key = TEXT("Status.SessionBusy");
	else if (Error.Contains(TEXT("unavailable"))) Key = TEXT("Status.SessionUnavailable");
	return Text(Key);
}

void UPDFrontEndViewModel::HandleSessionRequest(const FPDFrontEndRequest& InRequest)
{
	BackendRequestId = InRequest.RequestId;
	BackendOperation = InRequest.Operation;
	switch (InRequest.Operation)
	{
	case EPDFrontEndOperation::QuerySlots:
	case EPDFrontEndOperation::DeleteSlot:
	case EPDFrontEndOperation::CreateSlot:
	case EPDFrontEndOperation::LoadSlot:
		HandleProfileRequest(InRequest);
		break;
	case EPDFrontEndOperation::QuerySessions:
		GameFlow->RequestFindSessions(FPDSessionSettings().ProductId);
		break;
	case EPDFrontEndOperation::StartGame:
	{
		FPDSessionSettings Settings;
		Settings.RoomName = InRequest.RoomName.TrimStartAndEnd();
		Settings.Visibility = InRequest.bFriendsOnly ? EPDSessionVisibility::PasswordProtected : EPDSessionVisibility::Public;
		if (Settings.RoomName.IsEmpty())
		{
			CompleteSessionRequest(false, Text(TEXT("Status.InputRequired")));
			break;
		}
		GameFlow->RequestCreateStationSession(Settings, InRequest.bFriendsOnly ? InRequest.Password : FString());
		break;
	}
	case EPDFrontEndOperation::JoinSession:
	{
		if (GameFlow->HasPendingJoin() && GameFlow->GetFlowState() == EPDGameFlowState::AwaitingPassword)
		{
			GameFlow->SubmitPendingJoinPassword(InRequest.Password);
			break;
		}
		const FPDSessionEntry* Entry = SessionEntries.Find(InRequest.Destination);
		if (!Entry || Entry->CurrentPlayers >= Entry->MaxPlayers)
		{
			CompleteSessionRequest(false, Text(Entry ? TEXT("Status.SessionFull") : TEXT("Status.SessionExpired")));
			break;
		}
		if (GameFlow->HasPendingJoin() && PendingSessionId == InRequest.Destination)
		{
			GameFlow->SubmitPendingJoinPassword(InRequest.Password);
		}
		else
		{
			PendingSessionId = InRequest.Destination;
			DeferredPassword = InRequest.Password;
			GameFlow->RequestJoinStation(*Entry);
		}
		break;
	}
	case EPDFrontEndOperation::JoinAddress:
		CompleteSessionRequest(false, Text(TEXT("Status.DirectPending")));
		break;
	}
}

void UPDFrontEndViewModel::CompleteSessionRequest(bool bSuccess, FText Message)
{
	const FGuid Id = BackendRequestId;
	BackendRequestId.Invalidate();
	DeferredPassword.Reset();
	CompleteRequest(Id, bSuccess, Message, {}, {});
}

void UPDFrontEndViewModel::HandleSessionSearch(bool bSuccess, const TArray<FPDSessionEntry>& Entries)
{
	if (!bBusy || BackendRequestId != PendingId || BackendOperation != EPDFrontEndOperation::QuerySessions) return;
	TArray<FPDFrontEndSession> Rows;
	if (bSuccess)
	{
		SessionEntries.Empty();
		for (const FPDSessionEntry& Entry : Entries)
		{
			FPDFrontEndSession Row;
			Row.SessionId = FGuid::NewGuid().ToString();
			Row.DisplayName = FText::AsCultureInvariant(Entry.RoomName);
			Row.Players = Entry.CurrentPlayers;
			Row.Capacity = Entry.MaxPlayers;
			Row.bCanJoin = Entry.SessionResult.OnlineResult.IsValid() && Entry.MaxPlayers > 0 && Entry.CurrentPlayers < Entry.MaxPlayers;
			Row.bRequiresPassword = Entry.bRequiresPassword;
			SessionEntries.Add(Row.SessionId, Entry);
			Rows.Add(Row);
		}
	}
	const FGuid Id = BackendRequestId;
	BackendRequestId.Invalidate();
	CompleteRequest(Id, bSuccess, Text(bSuccess ? TEXT("Status.SearchComplete") : TEXT("Status.SearchFailed")), {}, Rows);
}

void UPDFrontEndViewModel::BeginJoinRecoveryUi()
{
	// 엔진 실패 알림과 코어 상태 변경 중 먼저 온 쪽이 요청을 닫고, 정리가 끝날 때까지 새 요청을 막는다.
	if (BackendRequestId.IsValid()) CompleteSessionRequest(false, FText::GetEmpty());
	bJoinRecoveryUi = true;
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	UE_MVVM_SET_PROPERTY_VALUE(bJoinCleanupFailed, false);
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, true);
	SetStatus(Text(TEXT("Status.JoinRecovering")));
	ArmTimeout();
}

void UPDFrontEndViewModel::ShowJoinCleanupFailed()
{
	if (BackendRequestId.IsValid()) CompleteSessionRequest(false, FText::GetEmpty());
	if (TimerWorld.IsValid()) TimerWorld->GetTimerManager().ClearTimer(TimeoutHandle);
	PendingId.Invalidate();
	bJoinRecoveryUi = true;
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	UE_MVVM_SET_PROPERTY_VALUE(bJoinCleanupFailed, true);
	SetStatus(Text(TEXT("Status.JoinCleanupFailed")));
}

void UPDFrontEndViewModel::EndJoinRecoveryUi(FText Message)
{
	if (TimerWorld.IsValid()) TimerWorld->GetTimerManager().ClearTimer(TimeoutHandle);
	bJoinRecoveryUi = false;
	bJoinCancelRequested = false;
	UE_MVVM_SET_PROPERTY_VALUE(bJoinCleanupFailed, false);
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	SetStatus(MoveTemp(Message));
}

void UPDFrontEndViewModel::RetryJoinCleanup()
{
	if (!GameFlow || GameFlow->GetFlowState() != EPDGameFlowState::RecoveringJoin) return;
	BeginJoinRecoveryUi();
	GameFlow->RetryFailedJoinCleanup();
}

void UPDFrontEndViewModel::HandleFlowState(EPDGameFlowState State)
{
	RefreshCapabilities();
	if (State == EPDGameFlowState::RecoveringJoin)
	{
		bJoinCancelRequested = false;
		BeginJoinRecoveryUi();
		return;
	}
	// 정리 뒤 취소면 여기서 끝난다. 취소가 아니면 이어서 오는 실패 알림(HandleFlowFailed)이 사유를 보여 준다.
	if (bJoinRecoveryUi && bJoinCancelRequested && State == EPDGameFlowState::MainMenu)
	{
		EndJoinRecoveryUi(Text(TEXT("Status.JoinCancelled")));
		return;
	}
	if (!BackendRequestId.IsValid()) return;
	if (State == EPDGameFlowState::TravelingToStation)
	{
		SetStatus(Text(TEXT("Status.Traveling")));
	}
	else if (State == EPDGameFlowState::Station)
	{
		UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
		CompleteSessionRequest(true, Text(TEXT("Status.Connected")));
	}
}

void UPDFrontEndViewModel::HandleFlowFailed(const FString& Error)
{
	// An invitation can fail while a slot operation is still running; its completion is separate.
	if (PendingProfileRequestId > 0 && !bJoinRecoveryUi) return;
	if (GameFlow && GameFlow->GetFlowState() == EPDGameFlowState::RecoveringJoin)
	{
		ShowJoinCleanupFailed();
		return;
	}
	if (bJoinRecoveryUi)
	{
		EndJoinRecoveryUi(SessionErrorText(Error));
		if (Error.Contains(TEXT("Too many"))) StartPasswordRetryWait();
		return;
	}
	if (!BackendRequestId.IsValid()) return;
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	CompleteSessionRequest(false, SessionErrorText(Error));
	if (Error.Contains(TEXT("Too many"))) StartPasswordRetryWait();
}

void UPDFrontEndViewModel::HandlePasswordRequired(const FPDPendingJoin&)
{
	if (bJoinRecoveryUi)
	{
		// 비밀번호 오류로 정리가 끝나 다시 입력을 받는다. 이어서 오는 거절 알림이 오류 사유를 덮어쓴다.
		EndJoinRecoveryUi(Text(TEXT("Status.PasswordRequired")));
		UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, true);
		return;
	}
	if (!BackendRequestId.IsValid() && GameFlow && GameFlow->HasPendingJoin())
	{
		UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, true);
		SetStatus(Text(TEXT("Status.PasswordRequired")));
		return;
	}
	if (!BackendRequestId.IsValid() || BackendOperation != EPDFrontEndOperation::JoinSession) return;
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, true);
	if (!DeferredPassword.IsEmpty())
	{
		FString Password = MoveTemp(DeferredPassword);
		GameFlow->SubmitPendingJoinPassword(Password);
		Password.Reset();
	}
	else
	{
		CompleteSessionRequest(true, Text(TEXT("Status.PasswordRequired")));
	}
}

void UPDFrontEndViewModel::HandlePasswordRejected(const FString& Error)
{
	if (BackendRequestId.IsValid()) CompleteSessionRequest(false, SessionErrorText(Error));
	else if (bAwaitingPassword) SetStatus(SessionErrorText(Error));
	if (Error.Contains(TEXT("Too many"))) StartPasswordRetryWait();
}

bool UPDFrontEndViewModel::IsValidPasswordFormat(const FString& Password)
{
	if (Password.Len() < PDFrontEndViewModel::MinPasswordLength || Password.Len() > PDFrontEndViewModel::MaxPasswordLength) return false;
	for (const TCHAR Character : Password)
	{
		if (!FChar::IsAlnum(Character) || Character > 0x7F) return false;
	}
	return true;
}

FText UPDFrontEndViewModel::ProfileResultText(const EPDProfileResultCode Code, const TCHAR* FallbackKey)
{
	switch (Code)
	{
	case EPDProfileResultCode::NotLoggedIn: return Text(TEXT("Status.ProfileNotLoggedIn"));
	case EPDProfileResultCode::AccountUnavailable: return Text(TEXT("Status.ProfileAccountUnavailable"));
	case EPDProfileResultCode::AccountChanged: return Text(TEXT("Status.ProfileAccountChanged"));
	case EPDProfileResultCode::Busy:
	case EPDProfileResultCode::RequestLimit: return Text(TEXT("Status.ProfileBusy"));
	case EPDProfileResultCode::SessionBound: return Text(TEXT("Status.ProfileSessionBound"));
	case EPDProfileResultCode::UnsavedChanges: return Text(TEXT("Status.ProfileUnsaved"));
	case EPDProfileResultCode::SlotOccupied: return Text(TEXT("Status.SlotOccupied"));
	case EPDProfileResultCode::SlotNotFound: return Text(TEXT("Status.SlotNotFound"));
	case EPDProfileResultCode::ReadFailed:
	case EPDProfileResultCode::InvalidProfile: return Text(TEXT("Status.ProfileInvalid"));
	case EPDProfileResultCode::UnsupportedVersion: return Text(TEXT("Status.ProfileUnsupported"));
	case EPDProfileResultCode::OwnerMismatch: return Text(TEXT("Status.ProfileOwnerMismatch"));
	case EPDProfileResultCode::SaveFailed:
	case EPDProfileResultCode::Cancelled: return Text(TEXT("Status.ProfileSaveFailed"));
	case EPDProfileResultCode::DeleteFailed: return Text(TEXT("Status.ProfileDeleteFailed"));
	default: return Text(FallbackKey);
	}
}

FPDFrontEndSlot UPDFrontEndViewModel::MakeSlotRow(const FPDProfileSlotInfo& Info)
{
	FPDFrontEndSlot Row;
	Row.SlotIndex = Info.SlotIndex;
	// 손상·다른 버전·다른 계정 파일도 점유된 슬롯이다. 새 데이터로 덮어쓰지 않고 삭제만 허용한다.
	Row.bOccupied = Info.bExists;
	Row.bReadable = !Info.bExists || Info.Code == EPDProfileResultCode::Success;
	Row.bHasUnfinishedRaid = Row.bReadable && Info.bHasUnfinishedRaid;
	if (Row.bOccupied && Row.bReadable) Row.LastSavedAtUtc = Info.LastSavedAtUtc;
	Row.DisplayName = Text(!Row.bOccupied ? TEXT("Slots.Empty") : Row.bReadable ? TEXT("Slots.Saved") : TEXT("Slots.Unreadable"));
	if (!Row.bReadable) Row.Description = ProfileResultText(Info.Code, TEXT("Status.ProfileInvalid"));
	else if (Row.bHasUnfinishedRaid) Row.Description = Text(TEXT("Slots.UnfinishedRaid"));
	return Row;
}

int32 UPDFrontEndViewModel::GetPasswordRetrySeconds() const
{
	const double Remaining = PasswordRetryAllowedAt - FPlatformTime::Seconds();
	return Remaining > 0.0 ? FMath::CeilToInt32(Remaining) : 0;
}

void UPDFrontEndViewModel::StartPasswordRetryWait()
{
	// 같은 대기 중에 다시 거절되어도 처음 거절 시점 기준을 유지한다.
	if (GetPasswordRetrySeconds() <= 0)
	{
		PasswordRetryAllowedAt = FPlatformTime::Seconds() + PDFrontEndViewModel::PasswordRetryDelaySeconds;
	}
	UpdatePasswordRetryStatus();
	if (const ULocalPlayer* Player = GetOwningLocalPlayer(); Player && Player->GetWorld())
	{
		Player->GetWorld()->GetTimerManager().SetTimer(PasswordRetryHandle, this, &ThisClass::UpdatePasswordRetryStatus, 1.f, true);
	}
}

void UPDFrontEndViewModel::UpdatePasswordRetryStatus()
{
	const int32 Seconds = GetPasswordRetrySeconds();
	if (Seconds > 0)
	{
		SetStatus(FText::Format(Text(TEXT("Status.PasswordRetryWait")), Seconds));
		return;
	}
	if (const ULocalPlayer* Player = GetOwningLocalPlayer(); Player && Player->GetWorld())
	{
		Player->GetWorld()->GetTimerManager().ClearTimer(PasswordRetryHandle);
	}
	SetStatus(Text(TEXT("Status.PasswordRetryReady")));
}

void UPDFrontEndViewModel::HandleProfileRequest(const FPDFrontEndRequest& InRequest)
{
	BackendRequestId = InRequest.RequestId;
	BackendOperation = InRequest.Operation;
	// 계정 확인·파일 이름·덮어쓰기 방지는 코어가 한다. 화면은 접수 번호의 완료 통지만 기다린다.
	FPDProfileOperationResult Result;
	switch (InRequest.Operation)
	{
	case EPDFrontEndOperation::QuerySlots:
		Result = Profile->RequestQueryProfileSlots();
		break;
	case EPDFrontEndOperation::LoadSlot:
		Result = Profile->RequestLoadProfileSlot(InRequest.SlotIndex);
		break;
	case EPDFrontEndOperation::DeleteSlot:
		Result = Profile->RequestDeleteProfileSlot(InRequest.SlotIndex);
		break;
	case EPDFrontEndOperation::CreateSlot:
		// 최초 저장이 실패한 새 데이터가 남아 있으면 같은 슬롯을 다시 눌렀을 때 그 데이터를 다시 저장한다.
		Result = FailedCreateSlot == InRequest.SlotIndex && Profile->IsDirty()
			? Profile->RequestSaveSelectedProfile(false)
			: Profile->RequestCreateProfileSlot(InRequest.SlotIndex);
		break;
	default:
		CompleteSessionRequest(false, Text(TEXT("Status.InvalidData")));
		return;
	}
	if (Result.Code != EPDProfileResultCode::Pending)
	{
		// 즉시 거절에는 완료 통지가 없다.
		FinishProfileOperation(Result);
		return;
	}
	PendingProfileRequestId = Result.RequestId;
	const TCHAR* WorkingKey = InRequest.Operation == EPDFrontEndOperation::LoadSlot ? TEXT("Status.ProfileLoading")
		: InRequest.Operation == EPDFrontEndOperation::CreateSlot ? TEXT("Status.ProfileSaving")
		: InRequest.Operation == EPDFrontEndOperation::DeleteSlot ? TEXT("Status.ProfileDeleting") : TEXT("Status.Working");
	SetStatus(Text(WorkingKey));
}

void UPDFrontEndViewModel::HandleProfileOperation(const FPDProfileOperationResult& Result)
{
	if (!BackendRequestId.IsValid() || PendingProfileRequestId == 0 || Result.RequestId != PendingProfileRequestId) return;
	PendingProfileRequestId = 0;
	FinishProfileOperation(Result);
}

void UPDFrontEndViewModel::FinishProfileOperation(const FPDProfileOperationResult& Result)
{
	const bool bSuccess = Result.Code == EPDProfileResultCode::Success;
	if (!bSuccess) UE_LOG(LogPDUI, Log, TEXT("Profile operation %s failed: %s"), *UEnum::GetValueAsString(BackendOperation), *Result.Error);
	switch (BackendOperation)
	{
	case EPDFrontEndOperation::QuerySlots:
	{
		if (!bSuccess)
		{
			CompleteSessionRequest(false, ProfileResultText(Result.Code, TEXT("Status.InvalidData")));
			return;
		}
		TArray<FPDFrontEndSlot> Rows;
		for (const FPDProfileSlotInfo& Info : Result.Slots) Rows.Add(MakeSlotRow(Info));
		const FGuid Id = BackendRequestId;
		BackendRequestId.Invalidate();
		CompleteRequest(Id, true, FText::GetEmpty(), Rows, {});
		return;
	}
	case EPDFrontEndOperation::DeleteSlot:
	{
		if (!bSuccess)
		{
			CompleteSessionRequest(false, ProfileResultText(Result.Code, TEXT("Status.ProfileDeleteFailed")));
			return;
		}
		// 삭제가 끝난 슬롯만 빈 슬롯으로 바꾼다. 완료 통지 안에서는 새 목록 조회를 시작할 수 없다.
		TArray<FPDFrontEndSlot> Rows = Slots;
		for (FPDFrontEndSlot& Row : Rows)
		{
			if (Row.SlotIndex != Result.SlotIndex) continue;
			Row = FPDFrontEndSlot();
			Row.SlotIndex = Result.SlotIndex;
			Row.DisplayName = Text(TEXT("Slots.Empty"));
		}
		if (FailedCreateSlot == Result.SlotIndex) FailedCreateSlot = INDEX_NONE;
		const FGuid Id = BackendRequestId;
		BackendRequestId.Invalidate();
		CompleteRequest(Id, true, Text(TEXT("Status.ProfileDeleted")), Rows, {});
		return;
	}
	case EPDFrontEndOperation::CreateSlot:
		if (!bSuccess)
		{
			// 캐시는 만들었지만 파일 저장이 실패했으면 같은 슬롯을 다시 눌러 다시 저장할 수 있다.
			if (Result.Code == EPDProfileResultCode::SaveFailed) FailedCreateSlot = Result.SlotIndex;
			CompleteSessionRequest(false, ProfileResultText(Result.Code, TEXT("Status.ProfileCreateFailed")));
			return;
		}
		FailedCreateSlot = INDEX_NONE;
		SelectProfile();
		return;
	case EPDFrontEndOperation::LoadSlot:
		if (!bSuccess)
		{
			CompleteSessionRequest(false, ProfileResultText(Result.Code, TEXT("Status.ProfileLoadFailed")));
			return;
		}
		FailedCreateSlot = INDEX_NONE;
		if (Profile && Profile->DidRecoverUnfinishedRaid())
		{
			ShowRecoveredRaidNotice();
			return;
		}
		SelectProfile();
		return;
	default:
		CompleteSessionRequest(false, Text(TEXT("Status.InvalidData")));
		return;
	}
}

void UPDFrontEndViewModel::ShowRecoveredRaidNotice()
{
	// 재실행 전에 끝나지 않은 출격을 코어가 정리했다(휴대품 손실, 창고 유지). 확인한 뒤 방 생성·참가를 선택한다.
	if (TimerWorld.IsValid()) TimerWorld->GetTimerManager().ClearTimer(TimeoutHandle);
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	FPDConfirmDialogArgs Args;
	Args.Title = Text(TEXT("Profile.RecoveredRaidTitle"));
	Args.Body = Text(TEXT("Profile.RecoveredRaidBody"));
	Args.ConfirmText = Text(TEXT("Profile.RecoveredRaidConfirm"));
	Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this)](EPDConfirmDialogResult)
	{
		if (ThisClass* ViewModel = WeakThis.Get()) ViewModel->SelectProfile();
	};
	if (!UI || !UI->ShowConfirmDialog(MoveTemp(Args))) SelectProfile();
}

void UPDFrontEndViewModel::SelectProfile()
{
	// Selecting data never creates a session or travels. Continuing an invitation is explicit.
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingProfile, false);
	RefreshCapabilities();
	CompleteSessionRequest(true, Text(TEXT("Status.ProfileSelected")));
	UE_MVVM_SET_PROPERTY_VALUE(bProfileSelected, true);
	UE_MVVM_SET_PROPERTY_VALUE(bPendingJoinReady, GameFlow && GameFlow->HasPendingJoin());
}

void UPDFrontEndViewModel::RefreshCapabilities()
{
	if (!GameFlow || !Profile) return;
	FString Error;
	UE_MVVM_SET_PROPERTY_VALUE(bCanCreateSession, GameFlow->CanEnterStationSession(Error));
	if (!Profile->HasProfile()) UE_MVVM_SET_PROPERTY_VALUE(bProfileSelected, false);
}

void UPDFrontEndViewModel::HandleProfileSelectionRequired(const FPDPendingJoin&)
{
	if (BackendRequestId.IsValid() && PendingProfileRequestId == 0) CompleteSessionRequest(true, Text(TEXT("Status.SelectProfileForJoin")));
	UE_MVVM_SET_PROPERTY_VALUE(bPendingJoinReady, false);
	UE_MVVM_SET_PROPERTY_VALUE(bProfileSelected, false);
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingProfile, true);
	SetStatus(Text(TEXT("Status.SelectProfileForJoin")));
}

void UPDFrontEndViewModel::BeginProfileSelection()
{
	UE_MVVM_SET_PROPERTY_VALUE(bProfileSelected, false);
}

void UPDFrontEndViewModel::ContinueSelectedJoin()
{
	if (!GameFlow || !Profile || bBusy || !bPendingJoinReady) return;
	FString Error;
	if (!Profile->CanUseSelectedProfileForSession(Error))
	{
		SetStatus(Text(TEXT("Status.ProfileNotReady")));
		return;
	}
	PendingId = FGuid::NewGuid();
	BackendRequestId = PendingId;
	PendingOperation = BackendOperation = EPDFrontEndOperation::JoinSession;
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, true);
	UE_MVVM_SET_PROPERTY_VALUE(bPendingJoinReady, false);
	ArmTimeout();
	GameFlow->ContinuePendingJoin();
}

void UPDFrontEndViewModel::CancelPendingJoin()
{
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingProfile, false);
	UE_MVVM_SET_PROPERTY_VALUE(bPendingJoinReady, false);
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	if (GameFlow && GameFlow->GetFlowState() == EPDGameFlowState::RecoveringJoin)
	{
		// 코어는 정리를 마친 뒤 취소한다. 정리가 다시 실패하면 HandleFlowFailed가 정리 실패 화면을 띄운다.
		BeginJoinRecoveryUi();
		bJoinCancelRequested = true;
		SetStatus(Text(TEXT("Status.JoinCancelling")));
		GameFlow->CancelPendingJoin();
	}
	else if (GameFlow && (GameFlow->GetFlowState() == EPDGameFlowState::AwaitingPassword || GameFlow->GetFlowState() == EPDGameFlowState::AwaitingProfile))
	{
		GameFlow->CancelPendingJoin();
	}
	PendingSessionId.Reset();
	DeferredPassword.Reset();
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingProfile, false);
	UE_MVVM_SET_PROPERTY_VALUE(bPendingJoinReady, false);
}
