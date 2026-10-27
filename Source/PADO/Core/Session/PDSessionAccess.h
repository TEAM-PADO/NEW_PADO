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
	/** @brief 서버 제한 시간이며 UI가 임의로 새 제한을 시작하는 값은 아닙니다. */
	inline constexpr double PasswordRetryDelaySeconds = 60.0;
	/** @brief 접속 전 거절 응답에 남은 밀리초를 붙이는 프로젝트 전용 필드입니다. */
	inline constexpr TCHAR PasswordRetryMetadata[] = TEXT(" PDRetryAfterMs=");
	/** @brief 엔진 문자열 경계에서 서버 발행 문구와 코드 변환이 같은 값을 사용합니다. */
	inline constexpr TCHAR SessionFullError[] = TEXT("The session is full.");
	inline constexpr TCHAR JoinClosedError[] = TEXT("The station is no longer accepting new players.");
	inline constexpr TCHAR SessionUnavailableError[] = TEXT("The station session is unavailable.");
	inline constexpr TCHAR IdentityRequiredError[] = TEXT("A valid Steam identity is required to join this room.");

	/** 기획에서 정한 영문 대·소문자·숫자 4~16자 규칙을 검사합니다. */
	PADO_API bool IsValidPasswordFormat(const FString& Password);
	/** @brief 엔진 문자열 경계에서 프로젝트가 발행한 서버 거절만 분류합니다. 일반 단어로 추측하지 않습니다. */
	PADO_API EPDSessionResultCode ClassifyServerRejection(const FString& Error);
	/** @brief 기존 거절 문구에 0~60초의 남은 시간을 붙입니다. 비정상 값이면 시간 없이 반환합니다. */
	PADO_API FString MakePasswordCooldownError(double RemainingSeconds);
	/** @brief 정해진 서버 거절 필드의 유효한 정수만 초로 읽습니다. 누락·손상 시 -1과 false를 반환합니다. */
	PADO_API bool TryGetPasswordRetrySeconds(const FString& Error, double& OutRemainingSeconds);
	/** @brief 새 결과 API에 URL 비밀번호 원문이 포함되지 않게 가립니다. 기존 엔진 로그는 바꾸지 않습니다. */
	PADO_API FString SanitizeError(const FString& Error);
}
