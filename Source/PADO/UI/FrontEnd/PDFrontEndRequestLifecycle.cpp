#include "UI/FrontEnd/PDFrontEndViewModel.h"

#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UI/PDUILog.h"

void UPDFrontEndViewModel::LogRequest(const TCHAR* Event, FGuid RequestId, EPDFrontEndOperation Operation) const
{
	FName Table; FString Key;
	if (!FTextInspector::GetTableIdAndKey(StatusText, Table, Key)) Key = StatusText.IsEmpty() ? TEXT("Empty") : TEXT("CompositeOrExternal");
	UE_LOG(LogPDUI, Log, TEXT("FrontEnd.%s UI=%s Op=%s Pending=%s Backend=%s Profile=%lld TrackedCore=%s ActiveCore=%s Flow=%s Busy=%d Recovery=%d TimerGeneration=%llu World=%s StatusKey=%s"),
		Event, *RequestId.ToString(), *UEnum::GetValueAsString(Operation), *PendingId.ToString(), *BackendRequestId.ToString(),
		PendingProfileRequestId, *TrackedFlowRequestId.ToString(), *(GameFlow ? GameFlow->GetActiveRequestId() : FGuid()).ToString(),
		GameFlow ? *UEnum::GetValueAsString(GameFlow->GetFlowState()) : TEXT("NoGameFlow"), bBusy, bJoinRecoveryUi,
		TimeoutGeneration, *GetNameSafe(GetOwningLocalPlayer() ? GetOwningLocalPlayer()->GetWorld() : nullptr), *Key);
}

void UPDFrontEndViewModel::ClearRequestTimeout()
{
	if (ArmedTimeout.Generation != 0) LogRequest(TEXT("TimeoutDisarm"), ArmedTimeout.RequestId, ArmedTimeout.Operation);
	++TimeoutGeneration;
	if (TimerWorld.IsValid()) TimerWorld->GetTimerManager().ClearTimer(TimeoutHandle);
	TimeoutHandle.Invalidate(); TimerWorld.Reset(); ArmedTimeout = FRequestTimeoutContext();
}

void UPDFrontEndViewModel::ArmTimeout()
{
	ClearRequestTimeout();
	if (!bBusy || (bJoinRecoveryUi ? !TrackedFlowRequestId.IsValid() || bJoinCleanupFailed : !PendingId.IsValid()))
	{
		LogRequest(TEXT("TimeoutArmIgnored"), PendingId, PendingOperation);
		return;
	}
	ArmedTimeout = { TimeoutGeneration, PendingId, PendingOperation, TrackedFlowRequestId, bJoinRecoveryUi };
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	TimerWorld = Player ? Player->GetWorld() : nullptr;
	LogRequest(TimerWorld.IsValid() ? TEXT("TimeoutArm") : TEXT("TimeoutNoWorld"), PendingId, PendingOperation);
	if (TimerWorld.IsValid())
	{
		FTimerDelegate Callback;
		Callback.BindWeakLambda(this, [this, Context = ArmedTimeout]{ HandleTimeout(Context); });
		TimerWorld->GetTimerManager().SetTimer(TimeoutHandle, Callback, 20.f, false);
	}
}

void UPDFrontEndViewModel::HandleTimeout(const FRequestTimeoutContext& Context)
{
	const bool bMatches = Context.Generation != 0 && Context.Generation == TimeoutGeneration && bBusy
		&& (Context.bRecovery
			? bJoinRecoveryUi && !bJoinCleanupFailed && Context.RecoveryId.IsValid() && Context.RecoveryId == TrackedFlowRequestId
				&& (!GameFlow || GameFlow->GetFlowState() == EPDGameFlowState::RecoveringJoin)
			: !bJoinRecoveryUi && Context.RequestId.IsValid() && Context.RequestId == PendingId && Context.Operation == PendingOperation);
	LogRequest(bMatches ? TEXT("TimeoutApply") : TEXT("TimeoutIgnored"), Context.RequestId, Context.Operation);
	UE_LOG(LogPDUI, Log, TEXT("FrontEnd.TimeoutContext CapturedGeneration=%llu CapturedRecovery=%s Recovery=%d"),
		Context.Generation, *Context.RecoveryId.ToString(), Context.bRecovery);
	if (!bMatches) return;
	const bool bRecovery = Context.bRecovery;
	ClearRequestTimeout();
	if (!bRecovery)
	{
		PendingId.Invalidate(); BackendRequestId.Invalidate(); PendingProfileRequestId = 0;
		TrackedFlowRequestId.Invalidate(); TrackedFlowOperation = EPDSessionOperation::None;
		bJoinRecoveryUi = false; bJoinCancelRequested = false; DeferredPassword.Reset();
		UE_MVVM_SET_PROPERTY_VALUE(bJoinCleanupFailed, false);
		UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	}
	// 정리 중에는 코어 결과를 기다린다. UI의 대기 만료로 정리 실패를 만들어 내지 않는다.
	SetStatus(Text(TEXT("Status.Timeout")));
}

void UPDFrontEndViewModel::ObserveMenuReturn(EPDGameFlowState State)
{
	if (State == EPDGameFlowState::Station)
	{
		// 새 세션에 들어갔으므로 그 이전 메뉴 요청의 실패는 정상 종료 안내에 남기지 않는다.
		bPreserveReturnFailure = false;
	}
	else if (State == EPDGameFlowState::ReturningToMainMenu && !bMenuReturnPending)
	{
		bMenuReturnPending = true; MenuReturnRequestId = PendingId;
		LogRequest(TEXT("MenuReturnBegin"), PendingId, PendingOperation);
	}
	else if (State == EPDGameFlowState::MainMenu && bMenuReturnPending && (!GameFlow || GameFlow->IsInMainMenu()))
	{
		FinishMenuReturn();
	}
}

void UPDFrontEndViewModel::FinishMenuReturn()
{
	if (!bMenuReturnPending) return;
	const bool bProfileRequest = PendingProfileRequestId > 0 || (PendingId.IsValid() && (PendingOperation == EPDFrontEndOperation::QuerySlots
		|| PendingOperation == EPDFrontEndOperation::CreateSlot || PendingOperation == EPDFrontEndOperation::LoadSlot
		|| PendingOperation == EPDFrontEndOperation::DeleteSlot));
	const bool bNewMenuRequest = PendingId.IsValid() && PendingId != MenuReturnRequestId;
	bMenuReturnPending = false; MenuReturnRequestId.Invalidate();
	if (bProfileRequest || bNewMenuRequest)
	{
		LogRequest(TEXT("MenuReturnKeepCurrentRequest"), PendingId, PendingOperation);
		if (!bProfileRequest) return;
	}
	else
	{
		LogRequest(bPreserveReturnFailure ? TEXT("MenuReturnKeepFailure") : TEXT("MenuReturnReset"), PendingId, PendingOperation);
		ClearRequestTimeout();
		PendingId.Invalidate(); BackendRequestId.Invalidate(); PendingProfileRequestId = 0;
		UE_MVVM_SET_PROPERTY_VALUE(bBusy, false);
	}
	ResetPasswordRetryWait();
	TrackedFlowRequestId.Invalidate(); TrackedFlowOperation = EPDSessionOperation::None;
	OriginalJoinFailureCode = EPDSessionResultCode::None;
	DeferredPassword.Reset(); PendingSessionId.Reset(); bJoinRecoveryUi = false; bJoinCancelRequested = false;
	UE_MVVM_SET_PROPERTY_VALUE(bJoinCleanupFailed, false);
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	UE_MVVM_SET_PROPERTY_VALUE(bAwaitingProfile, false);
	UE_MVVM_SET_PROPERTY_VALUE(bPendingJoinReady, false);
	if (!bProfileRequest && !bPreserveReturnFailure) SetStatus(FText::GetEmpty());
}

void UPDFrontEndViewModel::OnWorldChanged()
{
	LogRequest(TEXT("WorldChanged"), PendingId, PendingOperation);
	if (GameFlow) ObserveMenuReturn(GameFlow->GetFlowState());
}

void UPDFrontEndViewModel::OnPlayerControllerChanged(APlayerController*)
{
	OnWorldChanged();
	if (bBusy) ArmTimeout();
}
