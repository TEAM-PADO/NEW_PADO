#pragma once

#include "CoreMinimal.h"
#include "PDSessionVisibility.generated.h"

UENUM(BlueprintType)
enum class EPDSessionVisibility : uint8
{
	Public UMETA(DisplayName = "Public"),
	/** 일반 목록에 표시하지만 입장 전 PADO 비밀번호 검증이 필요합니다. */
	PasswordProtected UMETA(DisplayName = "Password Protected")
};
