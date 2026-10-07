#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Struct/PDSessionEntry.h"
#include "PDPendingJoin.generated.h"

/**
 * 로컬 비밀번호 UI의 입력 결정을 기다리는 동안 보관하는 선택 세션입니다.
 */
USTRUCT(BlueprintType)
struct FPDPendingJoin
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Game Flow")
	FPDSessionEntry Session;
};
