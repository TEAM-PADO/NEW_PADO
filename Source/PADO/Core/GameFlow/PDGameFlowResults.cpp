#include "Core/GameFlow/PDGameFlowSubsystem.h"

#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Engine/Engine.h"
#include "HAL/PlatformTime.h"

EPDSessionResultCode UPDGameFlowSubsystem::ClassifyNetworkFailure(const ENetworkFailure::Type Type, const FString& Error)
{
	const EPDSessionResultCode Rejection = PDSessionAccess::ClassifyServerRejection(Error);
	if (Rejection != EPDSessionResultCode::UnknownFailure)
	{
		return Rejection;
	}
	switch (Type)
	{
	case ENetworkFailure::ConnectionTimeout: return EPDSessionResultCode::ConnectionTimeout;
	case ENetworkFailure::ConnectionLost: return EPDSessionResultCode::ConnectionLost;
	default: return EPDSessionResultCode::NetworkFailed;
	}
}

EPDSessionResultCode UPDGameFlowSubsystem::ClassifyTravelFailure(const ETravelFailure::Type Type, const FString& Error)
{
	const EPDSessionResultCode Rejection = PDSessionAccess::ClassifyServerRejection(Error);
	if (Rejection != EPDSessionResultCode::UnknownFailure)
	{
		return Rejection;
	}
	switch (Type)
	{
	case ETravelFailure::NoLevel:
	case ETravelFailure::InvalidURL:
	case ETravelFailure::PackageMissing:
		return EPDSessionResultCode::InvalidMapConfiguration;
	default:
		return EPDSessionResultCode::TravelFailed;
	}
}

void UPDGameFlowSubsystem::BeginFlowRequest(const EPDSessionOperation Operation)
{
	ActiveFlowRequestId = FGuid::NewGuid();
	ActiveFlowOperation = Operation;
	PasswordRetryRequestId.Invalidate();
	PasswordRetryDeadlineSeconds = -1.0;
}

void UPDGameFlowSubsystem::CapturePasswordRetryTime(const FString& Error)
{
	double RemainingSeconds = -1.0;
	if (!ActiveFlowRequestId.IsValid() || !PDSessionAccess::TryGetPasswordRetrySeconds(Error, RemainingSeconds))
	{
		return;
	}
	const double Deadline = FPlatformTime::Seconds() + RemainingSeconds;
	PasswordRetryDeadlineSeconds = PasswordRetryRequestId == ActiveFlowRequestId && PasswordRetryDeadlineSeconds >= 0.0
		? FMath::Min(PasswordRetryDeadlineSeconds, Deadline) : Deadline;
	PasswordRetryRequestId = ActiveFlowRequestId;
}

bool UPDGameFlowSubsystem::GetPasswordRetryRemainingSeconds(const FGuid RequestId, double& OutRemainingSeconds) const
{
	OutRemainingSeconds = -1.0;
	if (!RequestId.IsValid() || RequestId != ActiveFlowRequestId || RequestId != PasswordRetryRequestId
		|| PasswordRetryDeadlineSeconds < 0.0 || !bHasPendingJoin || !PendingJoin.Session.bRequiresPassword || bCancelJoinAfterCleanup)
	{
		return false;
	}
	OutRemainingSeconds = FMath::Max(0.0, PasswordRetryDeadlineSeconds - FPlatformTime::Seconds());
	return true;
}

void UPDGameFlowSubsystem::HandleSessionOperationResult(const FPDSessionOperationResult& Result)
{
	/** 다른 직접 OSS 요청의 즉시 거절이나 다른 수명의 결과를 현재 흐름에 반영하지 않습니다. */
	const bool bOwnImmediateRejection = Result.Code == EPDSessionResultCode::OperationInProgress
		&& SubmittingSessionOperation == Result.Operation;
	if (!SessionSubsystem || !Result.RequestId.IsValid()
		|| (Result.RequestId != SessionSubsystem->GetActiveRequestId() && !bOwnImmediateRejection))
	{
		return;
	}
	TGuardValue<EPDSessionResultCode> CodeGuard(SessionCallbackCode, Result.Code);
	const bool bSuccess = Result.Code == EPDSessionResultCode::Success;
	switch (Result.Operation)
	{
	case EPDSessionOperation::Create:
		HandleCreateSessionComplete(bSuccess, Result.Error);
		break;
	case EPDSessionOperation::Join:
		HandleJoinSessionComplete(bSuccess, bSuccess ? Result.ConnectString : Result.Error);
		break;
	case EPDSessionOperation::Search:
		HandleFindSessionsComplete(bSuccess, Result.Sessions);
		break;
	case EPDSessionOperation::Destroy:
		HandleMenuReturnDestroyComplete(bSuccess, Result.Error);
		HandleFailedJoinDestroyComplete(bSuccess, Result.Error);
		break;
	default:
		break;
	}
}

void UPDGameFlowSubsystem::PublishFailure(const EPDSessionResultCode Code, const FString& Error,
	const EPDSessionOperation Operation, const bool bRejectedRequest, const bool bNotifyLegacy,
	const FGuid& RequestId)
{
	FPDSessionOperationResult Result;
	Result.RequestId = RequestId.IsValid() ? RequestId
		: bRejectedRequest || !ActiveFlowRequestId.IsValid() ? FGuid::NewGuid() : ActiveFlowRequestId;
	Result.Operation = Operation == EPDSessionOperation::None ? ActiveFlowOperation : Operation;
	Result.Code = Code;
	Result.Error = PDSessionAccess::SanitizeError(Error);
	if (Code == EPDSessionResultCode::PasswordCooldown)
	{
		GetPasswordRetryRemainingSeconds(Result.RequestId, Result.PasswordRetryRemainingSeconds);
	}
	if (Result.Operation == EPDSessionOperation::JoinCleanup)
	{
		Result.OriginalCode = LastJoinFailure.Code;
	}
	LastFlowFailure = Result;
	/** 정거장 UI가 사용하는 기존 일반 실패 알림의 문장·시점을 유지합니다. */
	if (bNotifyLegacy)
	{
		OnFlowFailed.Broadcast(Error);
	}
	OnFlowFailureDetailed.Broadcast(Result);
}
