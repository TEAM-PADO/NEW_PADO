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
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "GameFramework/OnlineReplStructs.h"
#include "Kismet/GameplayStatics.h"
#include "UI/PDUILog.h"

namespace PDFrontEndViewModel
{
	/** 코어의 비밀번호 재시도 대기와 같은 값이다. 코어가 남은 시간을 알려 주면 그 값을 쓴다. */
	constexpr double PasswordRetryDelaySeconds = 60.0;
	constexpr int32 MinPasswordLength = 4;
	constexpr int32 MaxPasswordLength = 16;
	/** 저장 기능의 슬롯 위치다. 파일 이름은 계정 ID와 함께 만들어진다. */
	constexpr int32 SaveUserIndex = 0;
	/** Steam 계정이 없을 때(오프라인, PIE)의 계정 구분값이다. */
	const TCHAR* const LocalOwnerId = TEXT("Local");
	const FName SteamIdType(TEXT("STEAM"));

	/** 저장 기능의 실패 문장을 화면 문구로 바꾼다. 코어가 사유 코드를 제공하면 코드 비교로 바꾼다. */
	FText ProfileErrorText(const FString& Error, const TCHAR* FallbackKey)
	{
		if (Error.Contains(TEXT("이미 저장 파일"))) return UPDFrontEndViewModel::Text(TEXT("Status.SlotOccupied"));
		if (Error.Contains(TEXT("미저장 변경")) || Error.Contains(TEXT("진행 작업"))) return UPDFrontEndViewModel::Text(TEXT("Status.ProfileBusy"));
		if (Error.Contains(TEXT("올바르지 않습니다")) && !Error.Contains(TEXT("형식"))) return UPDFrontEndViewModel::Text(TEXT("Status.ProfileInvalid"));
		return UPDFrontEndViewModel::Text(FallbackKey);
	}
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

bool UPDFrontEndViewModel::Request(FPDFrontEndRequest InRequest)
{
	if (bBusy) return false;
	const bool bExternalBackend = OnRequest.IsBound() || OnNativeRequest.IsBound();
	const bool bProfileOperation = InRequest.Operation == EPDFrontEndOperation::QuerySlots || InRequest.Operation == EPDFrontEndOperation::DeleteSlot
		|| InRequest.Operation == EPDFrontEndOperation::CreateSlot || InRequest.Operation == EPDFrontEndOperation::LoadSlot;
	// 저장 슬롯은 세션 흐름과 무관하다. 세션 요청만 개인 거점 상태를 확인한다.
	if (!bExternalBackend && GameFlow && !bProfileOperation)
	{
		const EPDGameFlowState State = GameFlow->GetFlowState();
		const bool bSubmittingPassword = InRequest.Operation == EPDFrontEndOperation::JoinSession &&
			State == EPDGameFlowState::AwaitingPassword && PendingSessionId == InRequest.Destination;
		if (State != EPDGameFlowState::PersonalBase && !bSubmittingPassword)
		{
			SetStatus(Text(TEXT("Status.SessionBusy")));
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
			UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Sessions);
		}
	}
	SetStatus(Message);
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	return true;
}

void UPDFrontEndViewModel::HandleTimeout()
{
	PendingId.Invalidate();
	BackendRequestId.Invalidate();
	PendingSaveId = 0;
	DeferredPassword.Reset();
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
		Profile->OnLoadComplete.RemoveDynamic(this, &ThisClass::HandleProfileLoaded);
		Profile->OnSaveComplete.RemoveDynamic(this, &ThisClass::HandleProfileSaved);
	}
	Profile = nullptr;
	PendingSaveId = 0;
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
		Profile->OnLoadComplete.AddDynamic(this, &ThisClass::HandleProfileLoaded);
		Profile->OnSaveComplete.AddDynamic(this, &ThisClass::HandleProfileSaved);
	}
	GameFlow = bFirstPlayer ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!GameFlow) return;
	GameFlow->OnSessionSearchComplete.AddDynamic(this, &ThisClass::HandleSessionSearch);
	GameFlow->OnFlowStateChanged.AddDynamic(this, &ThisClass::HandleFlowState);
	GameFlow->OnFlowFailed.AddDynamic(this, &ThisClass::HandleFlowFailed);
	GameFlow->OnPasswordRequired.AddDynamic(this, &ThisClass::HandlePasswordRequired);
	GameFlow->OnPasswordRejected.AddDynamic(this, &ThisClass::HandlePasswordRejected);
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
	UE_MVVM_SET_PROPERTY_VALUE(bCanCreateSession, true);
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

void UPDFrontEndViewModel::HandleFlowState(EPDGameFlowState State)
{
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
	if (!BackendRequestId.IsValid()) return;
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	CompleteSessionRequest(false, SessionErrorText(Error));
	if (Error.Contains(TEXT("Too many"))) StartPasswordRetryWait();
}

void UPDFrontEndViewModel::HandlePasswordRequired(const FPDPendingJoin&)
{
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

FString UPDFrontEndViewModel::ResolveOwnerId(const ULocalPlayer* Player)
{
	// Steam 계정만 실행마다 같은 값을 보장한다. 다른 온라인 ID는 실행마다 바뀔 수 있어 쓰지 않는다.
	if (Player)
	{
		const FUniqueNetIdRepl NetId = Player->GetPreferredUniqueNetId();
		if (NetId.IsValid() && NetId.GetType() == PDFrontEndViewModel::SteamIdType)
		{
			return NetId.ToString();
		}
	}
	// PIE 창은 같은 디스크를 쓰므로 두 번째 창부터 번호를 붙여 저장이 섞이지 않게 한다.
	const UWorld* World = Player ? Player->GetWorld() : nullptr;
	const int32 PIEInstance = World && World->WorldType == EWorldType::PIE ? World->GetOutermost()->GetPIEInstanceID() : INDEX_NONE;
	return PIEInstance > 0 ? FString::Printf(TEXT("%s_%d"), PDFrontEndViewModel::LocalOwnerId, PIEInstance) : FString(PDFrontEndViewModel::LocalOwnerId);
}

FString UPDFrontEndViewModel::SlotIdOf(const int32 SlotIndex)
{
	return FString::Printf(TEXT("slot%d"), SlotIndex + 1);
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
	if (InRequest.Operation == EPDFrontEndOperation::QuerySlots)
	{
		RefreshSlots();
		return;
	}
	if (InRequest.Operation == EPDFrontEndOperation::DeleteSlot)
	{
		// 코어에 슬롯 삭제 함수가 생기면 연결한다. 그 전에는 파일을 직접 지우지 않는다.
		CompleteSessionRequest(false, Text(TEXT("Slots.DeletePending")));
		return;
	}
	if (InRequest.SlotIndex < 0 || InRequest.SlotIndex >= MaxSlots || !Profile)
	{
		CompleteSessionRequest(false, Text(TEXT("Status.InvalidData")));
		return;
	}

	const FString OwnerId = ResolveOwnerId(GetOwningLocalPlayer());
	const FString SlotId = SlotIdOf(InRequest.SlotIndex);
	FString Error;
	if (InRequest.Operation == EPDFrontEndOperation::LoadSlot)
	{
		if (!Profile->RequestLoadProfile(OwnerId, SlotId, Error))
		{
			UE_LOG(LogPDUI, Log, TEXT("Profile load rejected: %s"), *Error);
			CompleteSessionRequest(false, PDFrontEndViewModel::ProfileErrorText(Error, TEXT("Status.ProfileLoadFailed")));
			return;
		}
		SetStatus(Text(TEXT("Status.ProfileLoading")));
		return;
	}

	// 저장에 실패한 새 데이터가 남아 있으면 같은 슬롯을 다시 눌렀을 때 그 데이터를 다시 저장한다.
	FString SlotName;
	UPDProfileSubsystem::MakeSlotName(OwnerId, SlotId, SlotName);
	const bool bRetrySave = Profile->HasProfile() && Profile->IsDirty() && Profile->GetSelectedSlotName() == SlotName;
	if (!bRetrySave && !Profile->CreateProfile(OwnerId, SlotId, Error))
	{
		UE_LOG(LogPDUI, Log, TEXT("Profile creation rejected: %s"), *Error);
		CompleteSessionRequest(false, PDFrontEndViewModel::ProfileErrorText(Error, TEXT("Status.ProfileCreateFailed")));
		return;
	}
	PendingSaveId = Profile->RequestSave(Error);
	if (PendingSaveId == 0)
	{
		UE_LOG(LogPDUI, Log, TEXT("Profile save rejected: %s"), *Error);
		CompleteSessionRequest(false, Text(TEXT("Status.ProfileSaveFailed")));
		return;
	}
	SetStatus(Text(TEXT("Status.ProfileSaving")));
}

void UPDFrontEndViewModel::RefreshSlots()
{
	const FString OwnerId = ResolveOwnerId(GetOwningLocalPlayer());
	TArray<FPDFrontEndSlot> Rows;
	for (int32 Index = 0; Index < MaxSlots; ++Index)
	{
		FPDFrontEndSlot& Row = Rows.AddDefaulted_GetRef();
		Row.SlotIndex = Index;
		FString SlotName;
		Row.bOccupied = UPDProfileSubsystem::MakeSlotName(OwnerId, SlotIdOf(Index), SlotName)
			&& UGameplayStatics::DoesSaveGameExist(SlotName, PDFrontEndViewModel::SaveUserIndex);
		Row.DisplayName = Text(Row.bOccupied ? TEXT("Slots.Saved") : TEXT("Slots.Empty"));
	}
	const FGuid Id = BackendRequestId;
	BackendRequestId.Invalidate();
	CompleteRequest(Id, true, FText::GetEmpty(), Rows, {});
}

void UPDFrontEndViewModel::HandleProfileSaved(const FPDProfileSaveResult& Result)
{
	if (!BackendRequestId.IsValid() || BackendOperation != EPDFrontEndOperation::CreateSlot || Result.RequestId != PendingSaveId) return;
	PendingSaveId = 0;
	if (!Result.bSuccess)
	{
		UE_LOG(LogPDUI, Log, TEXT("Profile save failed: %s"), *Result.Error);
		CompleteSessionRequest(false, Text(TEXT("Status.ProfileSaveFailed")));
		return;
	}
	EnterBase();
}

void UPDFrontEndViewModel::HandleProfileLoaded(const bool bSuccess, const FString& Error)
{
	if (!BackendRequestId.IsValid() || BackendOperation != EPDFrontEndOperation::LoadSlot) return;
	if (!bSuccess)
	{
		UE_LOG(LogPDUI, Log, TEXT("Profile load failed: %s"), *Error);
		CompleteSessionRequest(false, PDFrontEndViewModel::ProfileErrorText(Error, TEXT("Status.ProfileLoadFailed")));
		return;
	}
	EnterBase();
}

void UPDFrontEndViewModel::EnterBase()
{
	// 코어에 거점 입장 함수가 생기면 그 함수로 바꾼다. 거점 상태 전환은 코어가 맵 로드에서 처리한다.
	const TSoftObjectPtr<UWorld> BaseMap = GetDefault<UPDGameFlowSettings>()->PersonalBaseMap;
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UWorld* World = Player ? Player->GetWorld() : nullptr;
	if (BaseMap.IsNull() || !World)
	{
		CompleteSessionRequest(false, Text(TEXT("Status.BaseUnavailable")));
		return;
	}
	CompleteSessionRequest(true, Text(TEXT("Status.EnteringBase")));
	UGameplayStatics::OpenLevelBySoftObjectPtr(World, BaseMap);
}

void UPDFrontEndViewModel::CancelPendingJoin()
{
	if (GameFlow && bAwaitingPassword && GameFlow->GetFlowState() == EPDGameFlowState::AwaitingPassword)
	{
		GameFlow->CancelPendingJoin();
	}
	PendingSessionId.Reset();
	DeferredPassword.Reset();
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
}
