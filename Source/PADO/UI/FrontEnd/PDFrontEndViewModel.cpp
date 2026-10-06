#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UI/Common/PDUITheme.h"
#include "Internationalization/StringTable.h"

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
	if (InRequest.bFriendsOnly && !bSupportsFriendsPassword)
	{
		SetStatus(Text(TEXT("Status.FriendsPending")));
		return false;
	}
	if (!OnRequest.IsBound() && !OnNativeRequest.IsBound())
	{
		SetStatus(Text(TEXT("Status.BackendUnavailable")));
		return false;
	}
	InRequest.RequestId = FGuid::NewGuid();
	PendingId = InRequest.RequestId;
	PendingOperation = InRequest.Operation;
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, true);
	SetStatus(Text(TEXT("Status.Working")));
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UWorld* World = Player->GetWorld())
			World->GetTimerManager().SetTimer(TimeoutHandle, this, &ThisClass::HandleTimeout, 20.f, false);
	}
	OnRequest.Broadcast(InRequest);
	OnNativeRequest.Broadcast(InRequest);
	return true;
}

bool UPDFrontEndViewModel::CompleteRequest(FGuid RequestId, bool bSuccess, FText Message,
	const TArray<FPDFrontEndSlot>& NewSlots, const TArray<FPDFrontEndSession>& NewSessions)
{
	if (!bBusy || RequestId != PendingId) return false;
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
		if (UWorld* World = Player->GetWorld()) World->GetTimerManager().ClearTimer(TimeoutHandle);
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
	UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	SetStatus(Text(TEXT("Status.Timeout")));
}

void UPDFrontEndViewModel::OnViewModelDeinitialized()
{
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
		if (UWorld* World = Player->GetWorld()) World->GetTimerManager().ClearTimer(TimeoutHandle);
	PendingId.Invalidate();
	OnRequest.Clear();
	OnNativeRequest.Clear();
}
