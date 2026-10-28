#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "PDStartingSupplyDefinition.generated.h"

class UPDItemCatalog;
struct FPDItemContainer;

USTRUCT(BlueprintType)
struct PADO_API FPDStartingSupplyEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply", meta = (Categories = "Item.Id"))
	FGameplayTag ItemId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply", meta = (ClampMin = "1"))
	int32 QuantityPerPlayer = 1;
};

/** 확정 시작 인원에 곱할 보급 목록. 판매가·무게·스택은 기존 아이템 정의를 따른다. */
UCLASS(BlueprintType)
class PADO_API UPDStartingSupplyDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply")
	TArray<FPDStartingSupplyEntry> Entries;

	/** 성공 시에만 사본을 반영한다. 품목 오류나 칸 부족으로 부분 보급하지 않는다. */
	bool TryPopulate(int32 StartingPlayerCount, const UPDItemCatalog& Catalog,
		FPDItemContainer& InOutContainer, FString& OutError) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
