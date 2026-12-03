#include "Inventory/Loot/PDRaidLootDefinition.h"

#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool UPDRaidLootDefinition::GetQuantity(const FPDRaidLootGoal& Goal, int32 StartingPlayers, int32& OutQuantity,
	const UPDItemCatalog* Catalog) const
{
	OutQuantity = 0;
	const double Total = static_cast<double>(Goal.GoalPerPlayer) * StartingPlayers * SupplyMultiplier;
	if (StartingPlayers < 1 || StartingPlayers > 4 || Goal.GoalPerPlayer < 1
		|| !FMath::IsFinite(SupplyMultiplier) || SupplyMultiplier <= 0.f
		|| !FMath::IsFinite(Total) || Total <= 0.0 || Total > MAX_int32) return false;
	const int32 Bundle = Catalog ? Catalog->FindBundleSize(Goal.ItemId) : 1;
	if (Bundle < 1) return false;
	const int64 Rounded = static_cast<int64>(FMath::CeilToInt32(Total / Bundle)) * Bundle;
	if (Rounded > MAX_int32) return false;
	OutQuantity = static_cast<int32>(Rounded);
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
		if (!Zone.BoxCountByPlayers.IsEmpty())
		{
			bool bValid = Zone.BoxCountByPlayers.Num() == 4;
			for (int32 I = 0; bValid && I < 4; ++I)
				bValid = Zone.BoxCountByPlayers[I] >= 1 && (I == 0 || Zone.BoxCountByPlayers[I] >= Zone.BoxCountByPlayers[I - 1]);
			if (!bValid)
			{
				OutError = FString::Printf(TEXT("Zone %s box counts need four non-decreasing positive entries"), *Zone.ZoneId.ToString());
				return false;
			}
		}
		TSet<FGameplayTag> SeenItems;
		for (const FPDRaidLootGoal& Goal : Zone.Items)
		{
			int32 Quantity = 0;
			if (!Goal.ItemId.IsValid() || SeenItems.Contains(Goal.ItemId) || !GetQuantity(Goal, 4, Quantity, Catalog)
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
	FRandomStream& Random, TArray<FPDItemContainer>& Containers, FString& OutError,
	TConstArrayView<FName> ContainerKinds) const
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
	TArray<int32> GoalOrder;
	for (int32 I = 0; I < Zone->Items.Num(); ++I) GoalOrder.Add(I);
	for (int32 I = GoalOrder.Num() - 1; I > 0; --I) GoalOrder.Swap(I, Random.RandRange(0, I));
	// Adding a whole magazine must not merge into a partial stack (e.g. rifle 60 + 12).
	const auto TryAddBundle = [&](FPDItemContainer& Box, FGameplayTag ItemId, int32 Count, int32 Bundle)
	{
		FPDItemContainer Candidate = Box;
		if (Candidate.TryAddAll(FPDItemInstance::MakeNew(ItemId, Count), Catalog) != EPDItemContainerResult::Success) return false;
		for (const auto& Entry : Candidate.GetEntries())
			if (Entry.Item.ItemId == ItemId && Entry.Item.Quantity % Bundle != 0) return false;
		Box = MoveTemp(Candidate);
		return true;
	};
	const auto TryPlan = [&](bool bRandomBundles)
	{
		Plan = Containers;
		int32 Offset = 0;
		for (const int32 GoalIndex : GoalOrder)
		{
			const FPDRaidLootGoal& Goal = Zone->Items[GoalIndex];
			int32 Remaining = 0;
			if (!GetQuantity(Goal, StartingPlayers, Remaining, &Catalog)) return false;
			const int32 Bundle = Catalog.FindBundleSize(Goal.ItemId);
			const int32 Stack = FMath::Max(1, Catalog.FindDefinition(Goal.ItemId)->MaxStackSize);
			const bool bHasPreference = !Goal.PreferredKinds.IsEmpty() && ContainerKinds.Num() == Containers.Num();
			TArray<int32> Sequence;
			Sequence.Reserve(Order.Num());
			while (Remaining > 0)
			{
				if (bRandomBundles)
					for (int32 I = Order.Num() - 1; I > 0; --I) Order.Swap(I, Random.RandRange(0, I));
				// Matching boxes are tried first; the rest keep their order so overflow still lands somewhere.
				Sequence.Reset();
				for (int32 I = 0; I < Order.Num(); ++I) Sequence.Add(Order[(I + Offset) % Order.Num()]);
				if (bHasPreference && Random.FRand() < PreferredKindChance)
				{
					Sequence.StableSort([&](const int32 A, const int32 B)
					{
						return Goal.PreferredKinds.Contains(ContainerKinds[A]) && !Goal.PreferredKinds.Contains(ContainerKinds[B]);
					});
				}
				const int32 MaxUnits = FMath::Min(Remaining / Bundle, FMath::Max(1, Stack / Bundle));
				int32 Units = bRandomBundles ? Random.RandRange(1, FMath::Min(Bundle > 1 ? 1 : 4, MaxUnits)) : MaxUnits;
				bool bAdded = false;
				for (; Units > 0 && !bAdded; --Units)
				{
					for (int32 I = 0; I < Order.Num(); ++I)
					{
						if (TryAddBundle(Plan[Sequence[I]], Goal.ItemId, Units * Bundle, Bundle))
						{
							Remaining -= Units * Bundle;
							bAdded = true;
							break;
						}
					}
				}
				if (!bAdded)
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
	// Retry packed if random partial stacks crowd out another required kind.
	if (!TryPlan(true) && !TryPlan(false)) return false;
	// Fill empty boxes from existing bundles without creating extra materials or splitting magazines.
	for (const int32 EmptyIndex : Order)
	{
		if (!Plan[EmptyIndex].IsEmpty()) continue;
		for (const int32 DonorIndex : Order)
		{
			if (DonorIndex == EmptyIndex) continue;
			const TArray<FPDItemContainerEntry> Entries = Plan[DonorIndex].GetEntries();
			for (const auto& Entry : Entries)
			{
				const int32 Bundle = Catalog.FindBundleSize(Entry.Item.ItemId);
				if (Bundle < 1 || Entry.Item.Quantity < Bundle
					|| (Entries.Num() == 1 && Entry.Item.Quantity <= Bundle)) continue;
				FPDItemContainer Donor = Plan[DonorIndex], Receiver = Plan[EmptyIndex];
				FPDItemInstance Moved;
				if (Donor.TryRemove(Entry.SlotIndex, Bundle, Moved) != EPDItemContainerResult::Success
					|| Receiver.TryAddAll(Moved, Catalog) != EPDItemContainerResult::Success) continue;
				Plan[DonorIndex] = MoveTemp(Donor);
				Plan[EmptyIndex] = MoveTemp(Receiver);
				break;
			}
			if (!Plan[EmptyIndex].IsEmpty()) break;
		}
	}
	// Redistribution can remove a donor's first stack. Compact once before initial publication;
	// player transfers deliberately keep their chosen slots afterwards.
	for (auto& Box : Plan) Box.CompactSlots();
	OutError.Reset();
	Containers = MoveTemp(Plan);
	return true;
}

void UPDRaidLootDefinition::SelectBoxPoints(TConstArrayView<FVector> Locations, TConstArrayView<bool> Guaranteed, const int32 Count,
	const double MinSpacingCm, FRandomStream& Random, TArray<int32>& OutIndices)
{
	OutIndices.Reset();
	if (Count <= 0) return;
	TArray<int32> Rest;
	for (int32 I = 0; I < Locations.Num(); ++I)
	{
		if (Guaranteed.IsValidIndex(I) && Guaranteed[I]) { if (OutIndices.Num() < Count) OutIndices.Add(I); }
		else Rest.Add(I);
	}
	for (int32 I = Rest.Num() - 1; I > 0; --I) Rest.Swap(I, Random.RandRange(0, I));
	const double MinSq = FMath::Square(FMath::Max(0.0, MinSpacingCm));
	TArray<int32> Skipped;
	for (const int32 Index : Rest)
	{
		if (OutIndices.Num() >= Count) break;
		const bool bCrowded = MinSq > 0.0 && OutIndices.ContainsByPredicate([&](const int32 Taken)
		{
			return FVector::DistSquared(Locations[Taken], Locations[Index]) < MinSq;
		});
		if (bCrowded) Skipped.Add(Index); else OutIndices.Add(Index);
	}
	for (const int32 Index : Skipped)
	{
		if (OutIndices.Num() >= Count) break;
		OutIndices.Add(Index);
	}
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
