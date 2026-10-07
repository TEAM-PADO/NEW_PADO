#pragma once

#include "CoreMinimal.h"
#include "FindSessionsCallbackProxy.h"
#include "Core/Session/Enum/PDSessionVisibility.h"
#include "PDSessionEntry.generated.h"

/** OSS 검색 완료 후 반환하는 광고 중인 PADO 세션입니다. */
USTRUCT(BlueprintType)
struct FPDSessionEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	FString RoomName;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	FString HostName;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	int32 CurrentPlayers = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	int32 MaxPlayers = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	int32 PingInMs = 0;

	/** 참가 전에 PADO 서버 비밀번호 검증 흐름이 필요한지 나타냅니다. */
	UPROPERTY(BlueprintReadOnly, Category = "Session")
	bool bRequiresPassword = false;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	EPDSessionVisibility Visibility = EPDSessionVisibility::Public;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	FBlueprintSessionResult SessionResult;
};
