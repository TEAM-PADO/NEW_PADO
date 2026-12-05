// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"

struct FPDItemInstance;
enum class EPDInventoryLocation : uint8;
class ULocalPlayer;
class UPDItemDefinition;
class UTexture2D;
class UImage;
class UUserWidget;
class UPanelWidget;
class UPDItemStatRowWidget;

/** One visual stat row. Fraction < 0 shows only label and value; Steps > 0 draws a stepped bar. */
struct FPDItemStatLine
{
	FName Key;
	FText Label;
	FText Value;
	float Fraction = -1.f;
	int32 Steps = 0;
	int32 FilledSteps = 0;
	/** Reached the top of the presentation scale (or a full stepped bar). */
	bool bHighlight = false;

	bool HasBar() const { return Steps > 0 || Fraction >= 0.f; }
};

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
	/** Weapon fire mode, caliber and similar short tags shown beside the category. */
	FText Tags;
	/** Bars for the middle "stats" zone of detail panels and tooltips. */
	TArray<FPDItemStatLine> StatLines;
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
	/** Builds the stat bar rows for an item. Bag/research modifiers apply when Player is given. */
	PADO_API TArray<FPDItemStatLine> MakeStatLines(const UObject* Context, const UPDItemDefinition* Definition, const ULocalPlayer* Player = nullptr);
	/** Fills a panel with stat rows of RowClass, reusing existing rows. Hides the panel when there are no rows. */
	PADO_API void ApplyStatLines(UUserWidget& Owner, UPanelWidget* List, TSubclassOf<UPDItemStatRowWidget> RowClass, const TArray<FPDItemStatLine>& Lines);
	PADO_API bool CanPerformAction(const FPDItemActionData& Data, EPDItemAction Action);
}
