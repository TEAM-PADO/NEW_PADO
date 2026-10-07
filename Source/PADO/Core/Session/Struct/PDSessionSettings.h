#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Enum/PDSessionVisibility.h"
#include "PDSessionSettings.generated.h"

/** Settings used when the local player creates a PADO listen-server session. */
USTRUCT(BlueprintType)
struct FPDSessionSettings
{
	GENERATED_BODY()

	/** Prevents unrelated sessions from appearing while Steam App ID 480 is used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	FString ProductId = TEXT("com.team-pado.pado");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	FString RoomName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session", meta = (ClampMin = "1", ClampMax = "4"))
	int32 MaxConnections = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	bool bIsLANMatch = false;

	/** Both access types are advertised in session search results. Password data is never stored here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	EPDSessionVisibility Visibility = EPDSessionVisibility::Public;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	bool bAllowJoinInProgress = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session")
	bool bUseLobbiesIfAvailable = true;
};
