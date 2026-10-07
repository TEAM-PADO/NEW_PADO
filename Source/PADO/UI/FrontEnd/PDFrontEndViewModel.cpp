#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UI/Common/PDUITheme.h"
#include "Internationalization/StringTable.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/Struct/PDSessionSettings.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"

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
	if (!bExternalBackend && GameFlow)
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
	if (!bExternalBackend && !GameFlow)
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
				if (Slot.SlotIndex < 0 || Slot.SlotIndex >= 3 || Seen.Contains(Slot.SlotIndex))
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
	// The current session API operates on the first local player only.
	GameFlow = Instance && Instance->GetFirstGamePlayer() == Player ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!GameFlow) return;
	GameFlow->OnSessionSearchComplete.AddDynamic(this, &ThisClass::HandleSessionSearch);
	GameFlow->OnFlowStateChanged.AddDynamic(this, &ThisClass::HandleFlowState);
	GameFlow->OnFlowFailed.AddDynamic(this, &ThisClass::HandleFlowFailed);
	GameFlow->OnPasswordRequired.AddDynamic(this, &ThisClass::HandlePasswordRequired);
	GameFlow->OnPasswordRejected.AddDynamic(this, &ThisClass::HandlePasswordRejected);
	bSupportsFriendsPassword = true;
	UE_MVVM_SET_PROPERTY_VALUE(bCanCreateSession, true);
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
		CompleteSessionRequest(false, Text(TEXT("Status.SavePending")));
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
