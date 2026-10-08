#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "TPSPortTestLibrary.generated.h"

class ATPSCharacterBase;
class UPDInventoryCommandComponent;
class UPDItemDefinition;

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

	/**
	 * Calls a function on Target from its own world timer, outside editor script RPC guards, so
	 * client calls reach the server. Only object inputs are allowed and they are passed as null.
	 * A return value is discarded.
	 * Delay 0 means the next tick. True means queued.
	 */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool QueueWorldCall(UObject* Target, FName FunctionName, float DelaySeconds = 0.f);

	/**
	 * Submits an inventory command from the component's own world timer so a client request
	 * reaches the server as a real RPC. Delay 0 means the next tick. True means queued.
	 */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool QueueInventoryCommand(
		UPDInventoryCommandComponent* Commands,
		const FPDInventoryCommand& Command,
		float DelaySeconds = 0.f);

	/**
	 * Selects an equipment slot (keys 1/2) from the component's own world timer so a client
	 * request reaches the server as a real RPC. Delay 0 means the next tick. True means queued.
	 */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool QueueEquipmentSlotSelection(
		UPDInventoryCommandComponent* Commands,
		int32 EquipmentSlot,
		float DelaySeconds = 0.f);

	/**
	 * Selects a quickslot (0..3 = keys 3..6) from the component's own world timer so a client
	 * request reaches the server as a real RPC. Delay 0 means the next tick. True means queued.
	 */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool QueueQuickslotSelection(
		UPDInventoryCommandComponent* Commands,
		int32 Quickslot,
		float DelaySeconds = 0.f);

	/**
	 * Requests a reload with the given ammo definition (null = current kind, like R) from the
	 * character's own world timer so a client request reaches the server. True means queued.
	 * Takes the definition instead of a gameplay tag so this module does not link GameplayTags.
	 */
	UFUNCTION(BlueprintCallable, Category = "TPS Port|PIE Tests")
	static bool QueueReloadWithAmmo(
		ATPSCharacterBase* Character,
		UPDItemDefinition* AmmoDefinition,
		float DelaySeconds = 0.f);
};
