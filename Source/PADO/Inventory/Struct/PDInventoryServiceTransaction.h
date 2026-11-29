#pragma once
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Item/Struct/PDItemInstance.h"
#include "PDInventoryServiceTransaction.generated.h"

USTRUCT()
struct PADO_API FPDInventoryServiceRemoval
{
	GENERATED_BODY()
	UPROPERTY() bool bStash = false;
	UPROPERTY() int32 SlotIndex = INDEX_NONE;
	UPROPERTY() FGuid InstanceId;
	UPROPERTY() FGameplayTag ItemId;
	UPROPERTY() int32 Quantity = 0;
};

/** Server-only plan. Slot removals, pooled materials and grants commit together or not at all. */
struct PADO_API FPDInventoryServiceTransaction
{
	static constexpr int32 MaxGrantStacks = 256;

	int32 ExpectedRevision = INDEX_NONE;
	TArray<FPDInventoryServiceRemoval> Remove;
	TMap<FGameplayTag, int32> Consume;
	/** Explicit quest-only opt-in. Consume bag, then stash, then the protected pocket. */
	bool bConsumeQuestSafePocket = false;
	bool bGrantToStash = false;
	TArray<FPDItemInstance> Grant;
};
