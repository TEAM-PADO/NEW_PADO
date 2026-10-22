#include "Core/Session/PDSessionAccess.h"

EPDSessionResultCode PDSessionAccess::ClassifyServerRejection(const FString& Error)
{
	/** 엔진이 Failure 또는 PreLogin failure 접두사를 붙이는 경우만 정확히 제거합니다. */
	FString Reason = Error.TrimStartAndEnd();
	Reason.RemoveFromStart(TEXT("PreLogin failure: "), ESearchCase::CaseSensitive);
	if (Reason == IncorrectPasswordError)
	{
		return EPDSessionResultCode::PasswordIncorrect;
	}
	if (Reason == PasswordCooldownError)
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
