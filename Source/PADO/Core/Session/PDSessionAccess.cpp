#include "Core/Session/PDSessionAccess.h"

namespace
{
	/** @brief 엔진이 붙인 접두사만 제거해 서버 거절 분류와 시간 해석에 재사용합니다. */
	FString ServerRejectionReason(const FString& Error)
	{
		FString Reason = Error.TrimStartAndEnd();
		Reason.RemoveFromStart(TEXT("PreLogin failure: "), ESearchCase::CaseSensitive);
		return Reason;
	}
}

EPDSessionResultCode PDSessionAccess::ClassifyServerRejection(const FString& Error)
{
	const FString Reason = ServerRejectionReason(Error);
	if (Reason == IncorrectPasswordError)
	{
		return EPDSessionResultCode::PasswordIncorrect;
	}
	if (Reason == PasswordCooldownError
		|| Reason.StartsWith(FString(PasswordCooldownError) + PasswordRetryMetadata, ESearchCase::CaseSensitive))
	{
		return EPDSessionResultCode::PasswordCooldown;
	}
	if (Reason == SessionFullError)
	{
		return EPDSessionResultCode::SessionFull;
	}
	if (Reason == JoinClosedError)
	{
		return EPDSessionResultCode::JoinClosed;
	}
	if (Reason == SessionUnavailableError)
	{
		return EPDSessionResultCode::SessionUnavailable;
	}
	if (Reason == IdentityRequiredError)
	{
		return EPDSessionResultCode::IdentityRequired;
	}
	return EPDSessionResultCode::UnknownFailure;
}

FString PDSessionAccess::MakePasswordCooldownError(const double RemainingSeconds)
{
	if (!FMath::IsFinite(RemainingSeconds) || RemainingSeconds < 0.0 || RemainingSeconds > PasswordRetryDelaySeconds)
	{
		return PasswordCooldownError;
	}
	return FString::Printf(TEXT("%s%s%d"), PasswordCooldownError, PasswordRetryMetadata,
		FMath::CeilToInt32(RemainingSeconds * 1000.0));
}

bool PDSessionAccess::TryGetPasswordRetrySeconds(const FString& Error, double& OutRemainingSeconds)
{
	OutRemainingSeconds = -1.0;
	const FString Prefix = FString(PasswordCooldownError) + PasswordRetryMetadata;
	const FString Reason = ServerRejectionReason(Error);
	if (!Reason.StartsWith(Prefix, ESearchCase::CaseSensitive))
	{
		return false;
	}
	const FString Value = Reason.Mid(Prefix.Len());
	/** @brief 자릿수를 먼저 제한해 부호·소수·중복 필드·정수 넘침을 허용하지 않습니다. */
	if (Value.IsEmpty() || Value.Len() > 5)
	{
		return false;
	}
	int32 Milliseconds = 0;
	for (const TCHAR Character : Value)
	{
		if (Character < TEXT('0') || Character > TEXT('9'))
		{
			return false;
		}
		Milliseconds = Milliseconds * 10 + Character - TEXT('0');
	}
	if (Milliseconds > PasswordRetryDelaySeconds * 1000.0)
	{
		return false;
	}
	OutRemainingSeconds = Milliseconds / 1000.0;
	return true;
}

FString PDSessionAccess::SanitizeError(const FString& Error)
{
	FString Sanitized = Error;
	const FString Key = FString(PasswordOptionName) + TEXT("=");
	int32 SearchFrom = 0;
	for (int32 Start = Sanitized.Find(Key, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchFrom);
		Start != INDEX_NONE; Start = Sanitized.Find(Key, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchFrom))
	{
		const int32 ValueStart = Start + Key.Len();
		int32 End = ValueStart;
		while (End < Sanitized.Len() && !FChar::IsWhitespace(Sanitized[End])
			&& Sanitized[End] != TEXT('?') && Sanitized[End] != TEXT('&') && Sanitized[End] != TEXT('"'))
		{
			++End;
		}
		Sanitized = Sanitized.Left(ValueStart) + TEXT("[REDACTED]") + Sanitized.Mid(End);
		SearchFrom = ValueStart + FCString::Strlen(TEXT("[REDACTED]"));
	}
	return Sanitized;
}

bool PDSessionAccess::IsValidPasswordFormat(const FString& Password)
{
	if (!Password.Len() || Password.Len() < 4 || Password.Len() > 16)
	{
		return false;
	}

	for (const TCHAR Character : Password)
	{
		const bool bIsUppercase = Character >= TEXT('A') && Character <= TEXT('Z');
		const bool bIsLowercase = Character >= TEXT('a') && Character <= TEXT('z');
		const bool bIsDigit = Character >= TEXT('0') && Character <= TEXT('9');
		if (!bIsUppercase && !bIsLowercase && !bIsDigit)
		{
			return false;
		}
	}

	return true;
}
