#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Struct/PDSessionEntry.h"
#include "PDPendingJoin.generated.h"

/**
 * 비밀번호 입력부터 실제 정거장 입장까지 보관하며 서버 거절 후 같은 방 재입력에 재사용합니다.
 */
USTRUCT(BlueprintType)
struct FPDPendingJoin
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Game Flow")
	FPDSessionEntry Session;
};
