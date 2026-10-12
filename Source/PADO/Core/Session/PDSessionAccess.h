#pragma once

#include "CoreMinimal.h"

/** 비밀번호방 입장에 공통으로 사용하는 URL 옵션과 입력 규칙입니다. */
namespace PDSessionAccess
{
	inline constexpr TCHAR PasswordOptionName[] = TEXT("PDPassword");
	/** 서버 거절과 재입력 판정이 같은 문자열을 사용합니다. 비밀번호 값은 포함하지 않습니다. */
	inline constexpr TCHAR IncorrectPasswordError[] = TEXT("The room password is incorrect.");
	inline constexpr TCHAR PasswordCooldownError[] = TEXT("Too many incorrect password attempts. Please try again later.");

	/** 기획에서 정한 영문 대·소문자·숫자 4~16자 규칙을 검사합니다. */
	PADO_API bool IsValidPasswordFormat(const FString& Password);
}
