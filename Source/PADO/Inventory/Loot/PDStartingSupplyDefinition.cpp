#include "Inventory/Loot/PDStartingSupplyDefinition.h"

#include "Inventory/PDItemContainer.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool UPDStartingSupplyDefinition::TryPopulate(const int32 StartingPlayerCount,
	const UPDItemCatalog& Catalog, FPDItemContainer& InOutContainer, FString& OutError) const
{
	OutError.Reset();
	if (StartingPlayerCount < 1 || StartingPlayerCount > 4 || Entries.IsEmpty())
	{
		OutError = TEXT("Supply requires 1-4 confirmed participants and a nonempty item list.");
		return false;
	}
	FPDItemContainer Plan = InOutContainer;
	TSet<FGameplayTag> Seen;
	for (const FPDStartingSupplyEntry& Entry : Entries)
	{
		const UPDItemDefinition* Definition = Catalog.FindDefinition(Entry.ItemId);
		const int64 Total = static_cast<int64>(Entry.QuantityPerPlayer) * StartingPlayerCount;
		if (!Definition || Seen.Contains(Entry.ItemId) || Entry.QuantityPerPlayer <= 0 || Total > MAX_int32)
		{
			OutError = TEXT("Supply contains an unknown/duplicate item or invalid quantity.");
			return false;
		}
		Seen.Add(Entry.ItemId);
		const int32 StackSize = FMath::Max(Definition->MaxStackSize, 1);
		for (int32 Remaining = static_cast<int32>(Total); Remaining > 0;)
		{
			const int32 Quantity = FMath::Min(Remaining, StackSize);
			if (Plan.TryAddAll(FPDItemInstance::MakeNew(Entry.ItemId, Quantity), Catalog) != EPDItemContainerResult::Success)
			{
				OutError = TEXT("Supply does not fit its container or item definition.");
				return false;
			}
			Remaining -= Quantity;
		}
	}
	InOutContainer = MoveTemp(Plan);
	return true;
}

#if WITH_EDITOR
EDataValidationResult UPDStartingSupplyDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	TSet<FGameplayTag> Seen;
	if (Entries.IsEmpty())
	{
		Context.AddError(FText::FromString(TEXT("Starting supply must contain items.")));
		Result = EDataValidationResult::Invalid;
	}
	for (const FPDStartingSupplyEntry& Entry : Entries)
	{
		if (!Entry.ItemId.IsValid() || !Entry.ItemId.MatchesTag(FGameplayTag::RequestGameplayTag(TEXT("Item.Id")))
			|| Seen.Contains(Entry.ItemId) || Entry.QuantityPerPlayer <= 0 || Entry.QuantityPerPlayer > MAX_int32 / 4)
		{
			Context.AddError(FText::FromString(TEXT("Starting supply requires unique Item.Id tags and positive, bounded quantities.")));
			Result = EDataValidationResult::Invalid;
		}
		Seen.Add(Entry.ItemId);
	}
	return Result;
}
#endif
