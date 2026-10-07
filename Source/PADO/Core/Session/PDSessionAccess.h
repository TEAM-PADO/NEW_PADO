#pragma once

#include "CoreMinimal.h"

/** 비밀번호방 입장에 공통으로 사용하는 URL 옵션과 입력 규칙입니다. */
namespace PDSessionAccess
{
	inline constexpr TCHAR PasswordOptionName[] = TEXT("PDPassword");

	/** 기획에서 정한 영문 대·소문자·숫자 4~16자 규칙을 검사합니다. */
	PADO_API bool IsValidPasswordFormat(const FString& Password);
}
