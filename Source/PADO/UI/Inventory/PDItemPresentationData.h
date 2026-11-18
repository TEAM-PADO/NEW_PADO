// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

struct FPDItemInstance;
enum class EPDInventoryLocation : uint8;
class ULocalPlayer;
class UPDItemDefinition;
class UTexture2D;
class UImage;

/** Display content only. Widget layout, fonts and state colors remain in existing WBP/presentation assets. */
struct FPDItemTooltipData
{
	FText Name;
	FText Category;
	FText Description;
	FText Stats;
	FText HealAmount;
	FText UseTime;
	FText Quantity;
	FText TotalWeight;
	FText EquipmentStats;
	FText ContextHint;
};

/** One set of item intents, shared by every main-inventory surface. */
enum class EPDItemAction : uint8
{
	Hold, Take, Use, Equip, Split, Drop, UnloadAmmo, RegisterQuickslot, UnregisterQuickslot
};

struct FPDItemActionData
{
	bool bHold = false;
	bool bTake = false;
	bool bUnloadAmmo = false;
	bool bSell = false;
	bool bUse = false;
	bool bEquip = false;
	bool bSplit = false;
	bool bDrop = false;
	bool bQuickslot = false;
	bool bQuickslotRemove = false;
	FText EquipLabel;
	FText HoldLabel;
	FText QuickslotLabel;
	FText QuickslotRemoveLabel;
};

namespace PDItemPresentation
{
	PADO_API UTexture2D* ResolveItemIcon(const UPDItemDefinition* Definition);
	/** One intrinsic aspect ratio and image source for inventory, equipment and service tiles. */
	PADO_API void SetItemIcon(UImage& Image, UTexture2D* Texture);
	PADO_API FText MakeCategory(const UPDItemDefinition* Definition);
	PADO_API FName GetCategoryIconKey(const UPDItemDefinition* Definition);
	PADO_API UTexture2D* ResolveCategoryIcon(const UObject* Context, const UPDItemDefinition* Definition);
	PADO_API FPDItemTooltipData MakeTooltip(const UObject* Context, const FPDItemInstance& Item,
		int32 Quickslot = INDEX_NONE, const ULocalPlayer* Player = nullptr);
	PADO_API FPDItemTooltipData MakeTooltipForLocation(const UObject* Context, const FPDItemInstance& Item,
		EPDInventoryLocation Location, int32 Quickslot = INDEX_NONE, const ULocalPlayer* Player = nullptr,
		const FText& SourceName = FText::GetEmpty());
	PADO_API FPDItemActionData MakeActions(const UObject* Context, const FPDItemInstance& Item,
		bool bEquipment, bool bHeld, bool bStash, int32 RegisteredQuickslot = INDEX_NONE, const ULocalPlayer* Player = nullptr);
	PADO_API FPDItemActionData MakeActions(const UObject* Context, const FPDItemInstance& Item,
		EPDInventoryLocation Location, bool bHeld = false, int32 RegisteredQuickslot = INDEX_NONE, const ULocalPlayer* Player = nullptr);
	PADO_API bool CanPerformAction(const FPDItemActionData& Data, EPDItemAction Action);
}
