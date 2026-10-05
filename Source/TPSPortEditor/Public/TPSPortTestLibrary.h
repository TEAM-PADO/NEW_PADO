#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortTestLibrary.generated.h"

/** Editor-only observations and input for real multiplayer PIE sessions. */
UCLASS()
class TPSPORTEDITOR_API UTPSPortTestLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static FString CapturePIEState();

	/** Drives only a locally controlled pawn in an NM_Client PIE world. */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool DriveClient(int32 PIEInstance, float Seconds, FVector2D MoveInput,
		bool bAim, bool bSprint, FRotator ViewRotation);

	/** PlayerIndex is the index after sorting TPS pawn names in the authority PIE world. */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static int32 PlayServerAction(FName Action, int32 PlayerIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool CancelServerAction(int32 Revision, int32 PlayerIndex = 0);

	/** Queues a pulse on the next game-world tick, outside editor script RPC guards. True means queued. */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool QueueServerPulse(FName Action, int32 PlayerIndex = 0);
};
