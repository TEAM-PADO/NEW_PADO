#pragma once

#include "CoreMinimal.h"
#include "FindSessionsCallbackProxy.h"
#include "Core/Session/Enum/PDSessionVisibility.h"
#include "PDSessionEntry.generated.h"

/** A public PADO session returned by a completed OSS search. */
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

	/** Indicates that joining must be preceded by PADO's server-validated password flow. */
	UPROPERTY(BlueprintReadOnly, Category = "Session")
	bool bRequiresPassword = false;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	EPDSessionVisibility Visibility = EPDSessionVisibility::Public;

	UPROPERTY(BlueprintReadOnly, Category = "Session")
	FBlueprintSessionResult SessionResult;
};
