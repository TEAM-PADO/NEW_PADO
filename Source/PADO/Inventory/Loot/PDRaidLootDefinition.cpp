#include "Inventory/Loot/PDRaidLootDefinition.h"

#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool UPDRaidLootDefinition::GetQuantity(const FPDRaidLootGoal& Goal, int32 StartingPlayers, int32& OutQuantity) const
{
	OutQuantity = 0;
	const double Total = static_cast<double>(Goal.GoalPerPlayer) * StartingPlayers * SupplyMultiplier;
	if (StartingPlayers < 1 || StartingPlayers > 4 || Goal.GoalPerPlayer < 1
		|| !FMath::IsFinite(SupplyMultiplier) || SupplyMultiplier <= 0.f
		|| !FMath::IsFinite(Total) || Total <= 0.0 || Total > MAX_int32) return false;
	OutQuantity = FMath::CeilToInt32(Total);
	return OutQuantity > 0;
}

bool UPDRaidLootDefinition::ValidateBudget(const UPDItemCatalog* Catalog, FString& OutError) const
{
	OutError.Reset();
	if (Zones.IsEmpty() || !FMath::IsFinite(SupplyMultiplier) || SupplyMultiplier <= 0.f)
	{
		OutError = TEXT("Loot budget needs zones and a positive finite multiplier.");
		return false;
	}
	TSet<FName> SeenZones;
	for (const FPDRaidLootZone& Zone : Zones)
	{
		if (Zone.ZoneId.IsNone() || SeenZones.Contains(Zone.ZoneId) || Zone.Items.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Empty or duplicate loot zone: %s"), *Zone.ZoneId.ToString());
			return false;
		}
		SeenZones.Add(Zone.ZoneId);
		TSet<FGameplayTag> SeenItems;
		for (const FPDRaidLootGoal& Goal : Zone.Items)
		{
			int32 Quantity = 0;
			if (!Goal.ItemId.IsValid() || SeenItems.Contains(Goal.ItemId) || !GetQuantity(Goal, 4, Quantity)
				|| (Catalog && !Catalog->FindDefinition(Goal.ItemId)))
			{
				OutError = FString::Printf(TEXT("Invalid loot goal: %s / %s"), *Zone.ZoneId.ToString(), *Goal.ItemId.ToString());
				return false;
			}
			SeenItems.Add(Goal.ItemId);
		}
	}
	return true;
}

bool UPDRaidLootDefinition::PopulateZone(FName ZoneId, int32 StartingPlayers, const UPDItemCatalog& Catalog,
	FRandomStream& Random, TArray<FPDItemContainer>& Containers, FString& OutError) const
{
	if (!ValidateBudget(&Catalog, OutError)) return false;
	const FPDRaidLootZone* Zone = Zones.FindByPredicate([ZoneId](const FPDRaidLootZone& Z) { return Z.ZoneId == ZoneId; });
	if (!Zone || Containers.IsEmpty() || StartingPlayers < 1 || StartingPlayers > 4)
	{
		OutError = FString::Printf(TEXT("Missing containers or invalid start for zone %s"), *ZoneId.ToString());
		return false;
	}
	TArray<FPDItemContainer> Plan;
	TArray<int32> Order;
	Order.Reserve(Containers.Num());
	for (int32 I = 0; I < Containers.Num(); ++I) Order.Add(I);
	for (int32 I = Order.Num() - 1; I > 0; --I) Order.Swap(I, Random.RandRange(0, I));
	const auto TryPlan = [&](bool bSpread)
	{
		Plan = Containers;
		int32 Offset = 0;
		for (const FPDRaidLootGoal& Goal : Zone->Items)
		{
			int32 Remaining = 0;
			if (!GetQuantity(Goal, StartingPlayers, Remaining)) return false;
			if (bSpread)
			{
				for (int32 I = 0; I < Order.Num() && Remaining > 0; ++I)
				{
					const int32 Divisor = Order.Num() - I;
					const int32 Share = Remaining / Divisor + (Remaining % Divisor != 0 ? 1 : 0);
					Remaining -= Plan[Order[(I + Offset) % Order.Num()]].AddUpTo(Goal.ItemId, Share, Catalog);
				}
			}
			const int32 Stack = FMath::Max(1, Catalog.FindDefinition(Goal.ItemId)->MaxStackSize);
			while (Remaining > 0)
			{
				const int32 Before = Remaining;
				for (int32 I = 0; I < Order.Num() && Remaining > 0; ++I)
					Remaining -= Plan[Order[(I + Offset) % Order.Num()]].AddUpTo(Goal.ItemId, FMath::Min(Stack, Remaining), Catalog);
				if (Before == Remaining)
				{
					OutError = FString::Printf(TEXT("Zone %s has insufficient capacity for %s: %d remaining"),
						*ZoneId.ToString(), *Goal.ItemId.ToString(), Remaining);
					return false;
				}
			}
			Offset = (Offset + 1) % Order.Num();
		}
		return true;
	};
	// A spread-out partial stack must not crowd out a later required kind. Retry packed if necessary.
	if (!TryPlan(true) && !TryPlan(false)) return false;
	OutError.Reset();
	Containers = MoveTemp(Plan);
	return true;
}

#if WITH_EDITOR
EDataValidationResult UPDRaidLootDefinition::IsDataValid(FDataValidationContext& Context) const
{
	FString Error;
	if (!ValidateBudget(nullptr, Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}
	return Super::IsDataValid(Context) == EDataValidationResult::Invalid
		? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
