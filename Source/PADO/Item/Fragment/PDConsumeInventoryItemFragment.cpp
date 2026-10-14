#include "PADO/Item/Fragment/PDConsumeInventoryItemFragment.h"

#include "GameFramework/Pawn.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"

UPDConsumeInventoryItemFragment::UPDConsumeInventoryItemFragment()
{
	ApplicationScope = EPDActionScope::Source;
	bRequired = true;
}

bool UPDConsumeInventoryItemFragment::Validate(FString& OutError) const
{
	if (!Super::Validate(OutError))
	{
		return false;
	}

	if (ApplicationScope != EPDActionScope::Source)
	{
		OutError = TEXT("Consume Inventory Item은 사용자 자신(Source)에게만 적용할 수 있습니다.");
		return false;
	}

	return true;
}

bool UPDConsumeInventoryItemFragment::CanActivateWithPredictedState(
	const FPDActionExecutionContext& Context,
	FString& OutError) const
{
	// 인벤토리는 소유자에게 복제되므로 서버와 소유 클라이언트가 같은 판정을 한다.
	return HasEnough(Context, OutError);
}

bool UPDConsumeInventoryItemFragment::CanExecute(
	const FPDActionExecutionContext& Context,
	FString& OutError) const
{
	return HasEnough(Context, OutError);
}

bool UPDConsumeInventoryItemFragment::Execute(const FPDActionExecutionContext& Context) const
{
	UPDInventoryComponent* Inventory = nullptr;
	FGameplayTag ItemId;
	return ResolveInventoryItem(Context, Inventory, ItemId) &&
		Inventory->ServerConsumeByItemId(ItemId, Quantity) == EPDItemContainerResult::Success;
}

bool UPDConsumeInventoryItemFragment::ResolveInventoryItem(
	const FPDActionExecutionContext& Context,
	UPDInventoryComponent*& OutInventory,
	FGameplayTag& OutItemId) const
{
	const UPDAbilitySourceComponent* AbilitySource =
		Cast<UPDAbilitySourceComponent>(Context.EffectSourceObject);
	const APDWorldItemActor* Item = AbilitySource
		? Cast<APDWorldItemActor>(AbilitySource->GetOwner())
		: nullptr;
	OutInventory = UPDInventoryComponent::FindForPawn(Cast<APawn>(Context.SourceActor));
	OutItemId = Item ? Item->GetItemInstance().ItemId : FGameplayTag();
	if (!Item)
	{
		// 가방 사용의 AbilitySource는 PlayerState 소유다. 사용 행동을 소유한 아이템 정의에서 종류를 읽는다.
		if (const UPDItemDefinition* Definition = GetTypedOuter<UPDItemDefinition>())
		{
			OutItemId = Definition->ItemId;
		}
	}
	return OutInventory && OutItemId.IsValid();
}

bool UPDConsumeInventoryItemFragment::HasEnough(
	const FPDActionExecutionContext& Context,
	FString& OutError) const
{
	OutError.Reset();
	UPDInventoryComponent* Inventory = nullptr;
	FGameplayTag ItemId;
	if (!ResolveInventoryItem(Context, Inventory, ItemId))
	{
		OutError = TEXT("사용자의 인벤토리나 쓸 아이템 종류를 찾지 못했습니다.");
		return false;
	}

	if (Inventory->CountByItemId(ItemId) < Quantity)
	{
		OutError = TEXT("인벤토리에 쓸 아이템이 모자랍니다.");
		return false;
	}

	return true;
}
