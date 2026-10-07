#include "Core/Session/PDSessionAccess.h"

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
