#include "UI/FrontEnd/PDFrontEndViewModel.h"

#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UI/PDUILog.h"

namespace
{
bool MatchesOperation(EPDSessionOperation Expected, EPDSessionOperation Actual)
{
	return Expected == Actual || (Expected == EPDSessionOperation::Join && Actual == EPDSessionOperation::Password)
		|| ((Expected == EPDSessionOperation::Join || Expected == EPDSessionOperation::Create)
			&& Actual == EPDSessionOperation::JoinCleanup);
}
}

FText UPDFrontEndViewModel::SessionResultText(EPDSessionResultCode Code)
{
	const TCHAR* Key = TEXT("Status.SessionFailed");
	switch (Code)
	{
	case EPDSessionResultCode::PasswordFormatInvalid: Key = TEXT("Status.PasswordFormat"); break;
	case EPDSessionResultCode::PasswordIncorrect: Key = TEXT("Status.PasswordIncorrect"); break;
	case EPDSessionResultCode::PasswordCooldown: Key = TEXT("Status.PasswordRetry"); break;
	case EPDSessionResultCode::SessionFull: Key = TEXT("Status.SessionFull"); break;
	case EPDSessionResultCode::JoinClosed: Key = TEXT("Status.JoinClosed"); break;
	case EPDSessionResultCode::SessionUnavailable: Key = TEXT("Status.SessionExpired"); break;
	case EPDSessionResultCode::OperationInProgress: Key = TEXT("Status.SessionBusy"); break;
	case EPDSessionResultCode::ServiceUnavailable: Key = TEXT("Status.SessionUnavailable"); break;
	case EPDSessionResultCode::LocalPlayerUnavailable: Key = TEXT("Status.BackendUnavailable"); break;
	case EPDSessionResultCode::ProfileNotReady: Key = TEXT("Status.ProfileNotReady"); break;
	case EPDSessionResultCode::SearchFailed: Key = TEXT("Status.SearchFailed"); break;
	case EPDSessionResultCode::ConnectionTimeout: Key = TEXT("Status.Timeout"); break;
	case EPDSessionResultCode::JoinCleanupFailed: Key = TEXT("Status.JoinCleanupFailed"); break;
	default: break;
	}
	return Text(Key);
}

void UPDFrontEndViewModel::SubmitFlowRequest(EPDSessionOperation Operation, TFunctionRef<void()> Submit)
{
	const FGuid UIRequest = BackendRequestId;
	TGuardValue<EPDSessionOperation> Submitting(SubmittingFlowOperation, Operation);
	Submit();
	// 동기 거절은 별도 ID로 완료될 수 있다. 그 결과를 버리거나 진행 중 코어 ID로 덮어쓰지 않는다.
	if (GameFlow && UIRequest.IsValid() && BackendRequestId == UIRequest)
	{
		TrackedFlowRequestId = GameFlow->GetActiveRequestId();
		TrackedFlowOperation = Operation;
	}
}

void UPDFrontEndViewModel::HandleFlowFailureDetailed(const FPDSessionOperationResult& Result)
{
	if (!Result.RequestId.IsValid() || Result.Code == EPDSessionResultCode::None
		|| Result.Code == EPDSessionResultCode::Success || PendingProfileRequestId > 0) return;

	const bool bInlineResult = SubmittingFlowOperation != EPDSessionOperation::None
		&& MatchesOperation(SubmittingFlowOperation, Result.Operation);
	const EPDSessionOperation ButtonOperation = BackendOperation == EPDFrontEndOperation::QuerySessions ? EPDSessionOperation::Search
		: BackendOperation == EPDFrontEndOperation::StartGame ? EPDSessionOperation::Create
		: BackendOperation == EPDFrontEndOperation::JoinSession ? EPDSessionOperation::Join : EPDSessionOperation::None;
	const bool bTrackedResult = Result.RequestId == TrackedFlowRequestId
		&& MatchesOperation(TrackedFlowOperation, Result.Operation)
		&& (!BackendRequestId.IsValid() || MatchesOperation(ButtonOperation, Result.Operation));
	// 레이드/귀환/연결 단절은 UI 버튼 밖에서 시작할 수 있다. 현재 GameFlow 문맥만 받는다.
	const bool bSystemResult = GameFlow && !BackendRequestId.IsValid() && !bJoinRecoveryUi
		&& Result.RequestId == GameFlow->GetActiveRequestId()
		&& (Result.Operation == EPDSessionOperation::Connection || Result.Operation == EPDSessionOperation::TravelToRaid
			|| Result.Operation == EPDSessionOperation::ReturnToStation || Result.Operation == EPDSessionOperation::ReturnToMenu
			|| Result.Operation == EPDSessionOperation::Leave);
	if (!bInlineResult && !bTrackedResult && !bSystemResult) return;
	bPreserveReturnFailure = true;
	UE_LOG(LogPDUI, Log, TEXT("GameFlow failure %s/%s Request=%s: %s"),
		*UEnum::GetValueAsString(Result.Operation), *UEnum::GetValueAsString(Result.Code),
		*Result.RequestId.ToString(), *Result.Error);

	if (Result.Code == EPDSessionResultCode::JoinCleanupFailed)
	{
		ResetPasswordRetryWait();
		OriginalJoinFailureCode = Result.OriginalCode;
		if (OriginalJoinFailureCode == EPDSessionResultCode::None && GameFlow)
		{
			const auto Original = GameFlow->GetLastJoinFailure();
			if (Original.RequestId == Result.RequestId) OriginalJoinFailureCode = Original.Code;
		}
		ShowJoinCleanupFailed();
		return;
	}

	const FText Message = SessionResultText(Result.Code);
	const bool bPasswordResult = Result.Code == EPDSessionResultCode::PasswordFormatInvalid
		|| Result.Code == EPDSessionResultCode::PasswordIncorrect || Result.Code == EPDSessionResultCode::PasswordCooldown;
	if (!bPasswordResult || (GameFlow && GameFlow->GetFlowState() != EPDGameFlowState::AwaitingPassword))
	{
		UE_MVVM_SET_PROPERTY_VALUE(bAwaitingPassword, false);
	}
	if (Result.Code != EPDSessionResultCode::PasswordCooldown) ResetPasswordRetryWait();
	if (bJoinRecoveryUi) EndJoinRecoveryUi(Message);
	else if (BackendRequestId.IsValid()) CompleteSessionRequest(false, Message);
	else SetStatus(Message);
	// 재입력 창은 OnPasswordRequired만 연다. 코드 수신으로 정리를 건너뛰지 않는다.
	if (Result.Code == EPDSessionResultCode::PasswordCooldown && bAwaitingPassword)
	{
		ResetPasswordRetryWait();
		PasswordRetryRequestId = Result.RequestId;
		double RemainingSeconds = -1.0;
		const bool bKnown = GameFlow
			&& GameFlow->GetPasswordRetryRemainingSeconds(Result.RequestId, RemainingSeconds);
		ApplyPasswordRetryTime(Result.RequestId,
			bKnown ? TOptional<double>(RemainingSeconds) : TOptional<double>());
	}
	if (!bAwaitingPassword && !bJoinRecoveryUi && !bSystemResult)
	{
		TrackedFlowRequestId.Invalidate();
		TrackedFlowOperation = EPDSessionOperation::None;
	}
}

int32 UPDFrontEndViewModel::GetPasswordRetrySeconds() const
{
	if (!PasswordRetryRequestId.IsValid()) return 0;
	if (!PasswordRetryAllowedAt.IsSet()) return -1;
	return FMath::Max(0, FMath::CeilToInt32(PasswordRetryAllowedAt.GetValue() - FPlatformTime::Seconds()));
}

void UPDFrontEndViewModel::ResetPasswordRetryWait()
{
	if (PasswordRetryWorld.IsValid()) PasswordRetryWorld->GetTimerManager().ClearTimer(PasswordRetryHandle);
	PasswordRetryWorld.Reset();
	PasswordRetryRequestId.Invalidate();
	PasswordRetryAllowedAt.Reset();
}

void UPDFrontEndViewModel::ApplyPasswordRetryTime(FGuid FlowRequestId, TOptional<double> RemainingSeconds)
{
	// 같은 참가 요청에서 조회한 현재 남은 시간만 사용한다. 불명이면 시간을 추측하지 않는다.
	if (!FlowRequestId.IsValid() || FlowRequestId != PasswordRetryRequestId || FlowRequestId != TrackedFlowRequestId
		|| !bAwaitingPassword || bBusy || (RemainingSeconds.IsSet() && !FMath::IsFinite(RemainingSeconds.GetValue()))) return;
	if (PasswordRetryWorld.IsValid()) PasswordRetryWorld->GetTimerManager().ClearTimer(PasswordRetryHandle);
	PasswordRetryAllowedAt.Reset();
	if (RemainingSeconds.IsSet()) PasswordRetryAllowedAt = FPlatformTime::Seconds() + FMath::Max(0., RemainingSeconds.GetValue());
	UpdatePasswordRetryStatus();
	if (GetPasswordRetrySeconds() > 0)
	{
		const ULocalPlayer* Player = GetOwningLocalPlayer();
		PasswordRetryWorld = Player ? Player->GetWorld() : nullptr;
		if (PasswordRetryWorld.IsValid()) PasswordRetryWorld->GetTimerManager().SetTimer(
			PasswordRetryHandle, this, &ThisClass::UpdatePasswordRetryStatus, 1.f, true);
	}
}

void UPDFrontEndViewModel::UpdatePasswordRetryStatus()
{
	if (!bAwaitingPassword || bBusy || PasswordRetryRequestId != TrackedFlowRequestId)
	{
		ResetPasswordRetryWait();
		return;
	}
	const int32 Seconds = GetPasswordRetrySeconds();
	if (Seconds < 0) SetStatus(Text(TEXT("Status.PasswordRetry")));
	else if (Seconds > 0) SetStatus(FText::Format(Text(TEXT("Status.PasswordRetryWait")), Seconds));
	else
	{
		ResetPasswordRetryWait();
		SetStatus(Text(TEXT("Status.PasswordRetryReady")));
	}
}
