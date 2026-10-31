// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Inventory/Struct/PDInventoryCommandStruct.h"
#include "PDInventoryViewData.generated.h"

class APlayerState;
class UPDInventoryComponent;
class UPDLootContainerComponent;

/** One displayed stack. SourceItem and SlotIndex always describe the real source, including in search/sale views. */
USTRUCT(BlueprintType)
struct PADO_API FPDInventoryItemViewData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FPDItemInstance SourceItem;
	UPROPERTY(BlueprintReadOnly) EPDInventoryLocation Location = EPDInventoryLocation::Inventory;
	UPROPERTY(BlueprintReadOnly) int32 SlotIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 DisplayIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 VisibleQuantity = 0;
	UPROPERTY(BlueprintReadOnly) int32 Quickslot = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) bool bHeld = false;
	UPROPERTY(BlueprintReadOnly) bool bUnrevealed = false;
	UPROPERTY(BlueprintReadOnly) bool bRevealing = false;
	UPROPERTY(BlueprintReadOnly) bool bHighlight = false;

	/** A display-only copy; never use its reduced quantity as a server command expectation. */
	FPDItemInstance GetDisplayItem() const;
};

/** Data for an existing grid WBP. Pixel sizes, colors and widget references belong to the view. */
USTRUCT(BlueprintType)
struct PADO_API FPDInventoryGridViewData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) TArray<FPDInventoryItemViewData> Items;
	UPROPERTY(BlueprintReadOnly) EPDInventoryLocation Location = EPDInventoryLocation::Inventory;
	UPROPERTY(BlueprintReadOnly) int32 FirstSlot = 0;
	/** Zero means unlimited capacity; the view adds an empty row after the last occupied slot. */
	UPROPERTY(BlueprintReadOnly) int32 SlotCount = 0;
	UPROPERTY(BlueprintReadOnly) bool bFiltered = false;
	/** Includes stacks hidden by a sale reservation, so hiding a stack does not shrink an unlimited grid. */
	UPROPERTY(BlueprintReadOnly) int32 LastOccupiedDisplayIndex = INDEX_NONE;

	int32 GetDisplaySlotCount(int32 Columns) const;
};

/** Client-only projections. These read source state and never mutate inventory or submit requests. */
namespace PDInventoryViewData
{
	FPDInventoryGridViewData MakeEntries(const TArray<FPDItemContainerEntry>& Entries, EPDInventoryLocation Location,
		int32 FirstSlot, int32 Count, const TMap<int32, int32>* ReservedQuantities = nullptr);

	FPDInventoryGridViewData MakeRange(const FPDItemContainer& Container, EPDInventoryLocation Location,
		int32 FirstSlot = 0, int32 Count = INDEX_NONE, const TMap<int32, int32>* ReservedQuantities = nullptr);
	FPDInventoryGridViewData MakeCarriedRange(const UPDInventoryComponent& Inventory, int32 FirstSlot, int32 Count,
		const TMap<int32, int32>* ReservedQuantities = nullptr);

	FPDInventoryGridViewData MakeStash(const FPDItemContainer& Stash, const UObject* WorldContext, const FString& Filter);
	FPDInventoryGridViewData MakeLoot(const UPDLootContainerComponent& Container, const APlayerState* Viewer, const UObject* WorldContext);

	int32 GetPageCount(int32 Capacity, int32 PageSize);
	void GetPageRange(int32 Capacity, int32 PageSize, int32 Page, int32& OutFirstSlot, int32& OutCount);

	/** Stable trade identity, also available to trade adapters that do not own a widget. */
	FName MakeStackId(const FPDItemInstance& Item, int32 SlotIndex, bool bStash = false);
}
