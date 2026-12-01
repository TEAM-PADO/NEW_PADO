#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "NPC/Service/Enum/PDShopTab.h"
#include "NPC/Service/Struct/PDServiceIngredient.h"
#include "PDServiceItemData.generated.h"

/** Temporary NPC-owned projection of PM Items.csv until the shared item service trait is supplied. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceItemData : public FTableRowBase
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FGameplayTag ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bBuyable = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 BuyPrice = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 SellPrice = -1;
	/** Kept as imported from Items.csv; not used for sales since provenance tracking was dropped (data README 10-20). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 SupplySellPrice = -1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bInitiallyUnlocked = false;
	/** Existing permanent item unlock shared by this offer. Empty uses this row's own ItemId. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(Categories="Item.Id")) FGameplayTag SharedUnlockItemId;
	/** Another item that must also be unlocked, e.g. AP ammo also needs its caliber's basic ammo. Empty adds no condition. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(Categories="Item.Id")) FGameplayTag RequiredUnlockItemId;
	/** Availability for supplies that can only be bought while a quest's objectives are in progress. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName RequiredActiveQuest;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CraftNPC;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 CraftYield = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceIngredient> Materials;
	/** Shop tab from Items.csv Category. New rows land in the right tab without code changes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EPDShopTab ShopTab = EPDShopTab::Other;
};
