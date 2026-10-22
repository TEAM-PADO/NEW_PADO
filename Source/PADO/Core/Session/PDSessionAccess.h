#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Enum/PDSessionResultCode.h"

/** 비밀번호방 입장에 공통으로 사용하는 URL 옵션과 입력 규칙입니다. */
namespace PDSessionAccess
{
	inline constexpr TCHAR PasswordOptionName[] = TEXT("PDPassword");
	/** 서버 거절과 재입력 판정이 같은 문자열을 사용합니다. 비밀번호 값은 포함하지 않습니다. */
	inline constexpr TCHAR IncorrectPasswordError[] = TEXT("The room password is incorrect.");
	inline constexpr TCHAR PasswordCooldownError[] = TEXT("Too many incorrect password attempts. Please try again later.");
	/** @brief 엔진 문자열 경계에서 서버 발행 문구와 코드 변환이 같은 값을 사용합니다. */
	inline constexpr TCHAR SessionFullError[] = TEXT("The session is full.");
	inline constexpr TCHAR JoinClosedError[] = TEXT("The station is no longer accepting new players.");
	inline constexpr TCHAR SessionUnavailableError[] = TEXT("The station session is unavailable.");
	inline constexpr TCHAR IdentityRequiredError[] = TEXT("A valid Steam identity is required to join this room.");

	/** 기획에서 정한 영문 대·소문자·숫자 4~16자 규칙을 검사합니다. */
	PADO_API bool IsValidPasswordFormat(const FString& Password);
	/** @brief 엔진 문자열 경계에서 프로젝트가 발행한 서버 거절만 분류합니다. 일반 단어로 추측하지 않습니다. */
	PADO_API EPDSessionResultCode ClassifyServerRejection(const FString& Error);
	/** @brief 새 결과 API에 URL 비밀번호 원문이 포함되지 않게 가립니다. 기존 엔진 로그는 바꾸지 않습니다. */
	PADO_API FString SanitizeError(const FString& Error);
}
