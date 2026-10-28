#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PADO/Item/Fragment/PDConsumeFragment.h"
#include "PDConsumeInventoryItemFragment.generated.h"

class UPDInventoryComponent;

/**
 * 사용 아이템과 같은 종류를 사용자의 인벤토리에서 꺼내 쓰는 필수 Fragment다.
 *
 * 퀵슬롯·가방 직접 사용(회복품)용이다. 퀵슬롯은 손에 든 아이템, 가방 사용은 소유 아이템 정의로 종류를 찾는다.
 * 실제 수량은 인벤토리 합산이다. 마지막 하나를 쓰면 인벤토리가 등록을 풀고 해당 회복품을 든 손을 비운다.
 * 퀵슬롯의 마지막 아이템은 손을 비우며 Ability도 회수하므로 완료 Hook(OnComplete)의 마지막에 둔다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Consume Inventory Item"))
class PADO_API UPDConsumeInventoryItemFragment : public UPDConsumeFragment
{
	GENERATED_BODY()

public:
	UPDConsumeInventoryItemFragment();

	virtual bool Validate(FString& OutError) const override;
	virtual bool CanActivateWithPredictedState(
		const FPDActionExecutionContext& Context,
		FString& OutError) const override;
	virtual bool CanExecute(
		const FPDActionExecutionContext& Context,
		FString& OutError) const override;

	/** 한 번에 쓰는 개수다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "1"))
	int32 Quantity = 1;

protected:
	virtual bool Consume(const FPDActionExecutionContext& Context) const override;

private:
	/** 사용자의 인벤토리와 쓸 종류다. 찾지 못하면 false다. */
	bool ResolveInventoryItem(
		const FPDActionExecutionContext& Context,
		UPDInventoryComponent*& OutInventory,
		FGameplayTag& OutItemId) const;
	bool HasEnough(const FPDActionExecutionContext& Context, FString& OutError) const;
};
