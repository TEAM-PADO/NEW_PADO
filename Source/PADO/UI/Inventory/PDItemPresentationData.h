// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

struct FPDItemInstance;
class ULocalPlayer;

/** Display content only. Widget layout, fonts and state colors remain in existing WBP/presentation assets. */
struct FPDItemTooltipData
{
	FText Name;
	FText Category;
	FText Description;
	FText Stats;
};

struct FPDItemActionData
{
	bool bHold = false;
	bool bUse = false;
	bool bEquip = false;
	bool bSplit = false;
	bool bDrop = false;
	bool bQuickslot = false;
	bool bQuickslotRemove = false;
	FText EquipLabel;
	FText QuickslotLabel;
	FText QuickslotRemoveLabel;
};

namespace PDItemPresentation
{
	PADO_API FPDItemTooltipData MakeTooltip(const UObject* Context, const FPDItemInstance& Item,
		int32 Quickslot = INDEX_NONE, const ULocalPlayer* Player = nullptr);
	PADO_API FPDItemActionData MakeActions(const UObject* Context, const FPDItemInstance& Item,
		bool bEquipment, bool bHeld, bool bStash, int32 RegisteredQuickslot = INDEX_NONE, const ULocalPlayer* Player = nullptr);
}
