#pragma once

#include "CoreMinimal.h"
#include "PDSessionVisibility.generated.h"

UENUM(BlueprintType)
enum class EPDSessionVisibility : uint8
{
	Public UMETA(DisplayName = "Public"),
	/** Listed normally, but requires a PADO password check before admission. */
	PasswordProtected UMETA(DisplayName = "Password Protected")
};
