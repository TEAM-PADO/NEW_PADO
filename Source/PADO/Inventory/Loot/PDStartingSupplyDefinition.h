#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "PDStartingSupplyDefinition.generated.h"

class UPDItemCatalog;
struct FPDItemContainer;

/** 보급 품목이 몇 명 몫으로 들어가는지. 의뢰 기준은 출격 참가자 중 그 의뢰를 완료 보고한 사람 수. */
UENUM(BlueprintType)
enum class EPDStartingSupplyQuestRule : uint8
{
	Everyone,
	QuestCompleted,
	QuestNotCompleted
};

USTRUCT(BlueprintType)
struct PADO_API FPDStartingSupplyEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply", meta = (Categories = "Item.Id"))
	FGameplayTag ItemId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply", meta = (ClampMin = "1"))
	int32 QuantityPerPlayer = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply")
	EPDStartingSupplyQuestRule QuestRule = EPDStartingSupplyQuestRule::Everyone;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply", meta = (EditCondition = "QuestRule != EPDStartingSupplyQuestRule::Everyone"))
	FName QuestId;
};

/** 확정 시작 인원에 곱할 보급 목록. 판매가·무게·스택은 기존 아이템 정의를 따른다. */
UCLASS(BlueprintType)
class PADO_API UPDStartingSupplyDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Supply")
	TArray<FPDStartingSupplyEntry> Entries;

	/** 성공 시에만 사본을 반영한다. 품목 오류나 칸 부족으로 부분 보급하지 않는다.
	 *  QuestCompletions: 의뢰 ID별 완료한 참가자 수. 없는 의뢰는 0명으로 본다. */
	bool TryPopulate(int32 StartingPlayerCount, const UPDItemCatalog& Catalog,
		FPDItemContainer& InOutContainer, FString& OutError,
		const TMap<FName, int32>& QuestCompletions = TMap<FName, int32>()) const;

	/** 참가자 진행도를 세어야 하는 의뢰 ID. */
	TSet<FName> GetReferencedQuests() const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
