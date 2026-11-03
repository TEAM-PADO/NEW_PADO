// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Inventory/Struct/PDInventoryCommandStruct.h"

/** Builds existing server commands; does not execute, validate authority or change inventory. */
namespace PDInventoryUICommands
{
	FPDInventoryCommand MakeCommand(EPDInventoryCommandType Type, const FPDItemInstance& Source, int32 SourceSlot);

	/** Caller handles a drop onto the same source slot as a no-op. Merge eligibility comes from the existing shared rule. */
	FPDInventoryCommand MakeSlotMoveCommand(const FPDItemInstance& Source, int32 SourceSlot,
		const FPDItemInstance* Target, int32 TargetSlot, bool bStash, bool bCanMerge, bool bForceSwap = false);

	/** Bag <-> stash placement keeps server auto-placement/merge behavior and does not expect a particular target stack. */
	FPDInventoryCommand MakeStashTransferCommand(const FPDItemInstance& Source, int32 SourceSlot, int32 TargetSlot, bool bFromStash);
}
