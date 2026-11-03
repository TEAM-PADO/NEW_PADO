// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryUICommands.h"

namespace PDInventoryUICommands
{
	FPDInventoryCommand MakeCommand(const EPDInventoryCommandType Type, const FPDItemInstance& Source, const int32 SourceSlot)
	{
		FPDInventoryCommand Command;
		Command.Type = Type;
		Command.SourceSlot = SourceSlot;
		Command.ExpectedSourceId = Source.InstanceId;
		Command.ExpectedSourceQuantity = Source.Quantity;
		return Command;
	}

	FPDInventoryCommand MakeSlotMoveCommand(const FPDItemInstance& Source, const int32 SourceSlot,
		const FPDItemInstance* Target, const int32 TargetSlot, const bool bStash, const bool bCanMerge, const bool bForceSwap)
	{
		const EPDInventoryCommandType Type = !Target
			? (bStash ? EPDInventoryCommandType::MoveInStash : EPDInventoryCommandType::Move)
			: bCanMerge && !bForceSwap
				? (bStash ? EPDInventoryCommandType::MergeInStash : EPDInventoryCommandType::Merge)
				: (bStash ? EPDInventoryCommandType::SwapInStash : EPDInventoryCommandType::Swap);
		FPDInventoryCommand Command = MakeCommand(Type, Source, SourceSlot);
		Command.TargetSlot = TargetSlot;
		Command.ExpectedTargetId = Target ? Target->InstanceId : FGuid();
		return Command;
	}

	FPDInventoryCommand MakeStashTransferCommand(const FPDItemInstance& Source, const int32 SourceSlot,
		const int32 TargetSlot, const bool bFromStash)
	{
		FPDInventoryCommand Command = MakeCommand(bFromStash ? EPDInventoryCommandType::TakeFromStash
			: EPDInventoryCommandType::PutIntoStash, Source, SourceSlot);
		Command.TargetSlot = TargetSlot;
		return Command;
	}
}
