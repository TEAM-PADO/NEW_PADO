#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDLootTable.generated.h"

class UPDItemCatalog;
class UPDLootTable;

/**
 * 한 번 뽑을 때의 후보 하나다. ItemId를 비우면 "아무것도 나오지 않음"이 되어 꽝 확률로 쓴다.
 * SubTable을 지정하면 이 후보가 뽑혔을 때 그 테이블을 굴려 결과를 넣는다(ItemId와 수량은 무시).
 */
USTRUCT(BlueprintType)
struct PADO_API FPDLootEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot", meta = (Categories = "Item.Id"))
	FGameplayTag ItemId;

	/** 상대 가중치다. 가중 추출에서만 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot", meta = (ClampMin = "1"))
	int32 Weight = 1;

	/** 나오는 수량 범위다. 최대 스택을 넘으면 여러 스택으로 나뉘어 담긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot", meta = (ClampMin = "1"))
	int32 MinCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot", meta = (ClampMin = "1"))
	int32 MaxCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot")
	TObjectPtr<UPDLootTable> SubTable;
};

/** 여러 테이블이 함께 쓰는 후보 목록이다. 몇 번 뽑을지는 이 풀을 쓰는 굴림이 정한다. */
UCLASS(BlueprintType)
class PADO_API UPDLootPool : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot")
	TArray<FPDLootEntry> Entries;
};

/**
 * 독립된 굴림 하나다. SharedPool과 Pool의 후보를 합쳐 한 후보군으로 쓴다.
 *   가중 추출(MaxPicks >= 1): [MinPicks, MaxPicks]번 가중치로 뽑는다. 같은 후보가 다시 나올 수 있다.
 *   세트(MaxPicks == 0): 모든 후보가 한 번씩 나온다. 확정 지급에 쓴다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDLootRoll
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot")
	TObjectPtr<UPDLootPool> SharedPool;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot")
	TArray<FPDLootEntry> Pool;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot", meta = (ClampMin = "0"))
	int32 MinPicks = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot", meta = (ClampMin = "0"))
	int32 MaxPicks = 1;
};

/**
 * 컨테이너(상자·시체)에 나올 수 있는 아이템 풀과 굴리는 방법이다. 여러 컨테이너가 같은 에셋을 쓴다.
 * 굴림들은 각자 독립으로 굴리고 결과를 합친다.
 */
UCLASS(BlueprintType)
class PADO_API UPDLootTable : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loot")
	TArray<FPDLootRoll> Rolls;

	/**
	 * 모든 굴림을 굴려 새 아이템 인스턴스를 만든다. 결과를 어디에 담을지는 호출자가 정한다.
	 * 카탈로그에 없는 종류는 건너뛴다. 하위 테이블이 자기를 다시 부르면 일정 깊이에서 멈춘다.
	 */
	void Roll(const UPDItemCatalog& Catalog, FRandomStream& Random, TArray<FPDItemInstance>& OutItems) const;

	/** 확정 수량을 아이템 정의의 최대 스택에 맞춰 새 인스턴스로 만든다. 루트·보급 공용이다. */
	static void CreateItemStacks(FGameplayTag ItemId, int32 Quantity,
		const UPDItemCatalog& Catalog, TArray<FPDItemInstance>& OutItems);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

private:
	void RollInto(const UPDItemCatalog& Catalog, FRandomStream& Random, TArray<FPDItemInstance>& OutItems, int32 Depth) const;
	static void AddEntryResult(
		const FPDLootEntry& Entry,
		const UPDItemCatalog& Catalog,
		FRandomStream& Random,
		TArray<FPDItemInstance>& OutItems,
		int32 Depth);
};
