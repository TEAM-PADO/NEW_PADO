#include "PADO/Inventory/Loot/PDLootTable.h"

#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace PDLootTable
{
	/** 하위 테이블이 서로를 부르는 실수가 무한히 돌지 않게 하는 한계다. */
	constexpr int32 MaxDepth = 8;
}

void UPDLootTable::Roll(const UPDItemCatalog& Catalog, FRandomStream& Random, TArray<FPDItemInstance>& OutItems) const
{
	RollInto(Catalog, Random, OutItems, 0);
}

void UPDLootTable::RollInto(
	const UPDItemCatalog& Catalog,
	FRandomStream& Random,
	TArray<FPDItemInstance>& OutItems,
	const int32 Depth) const
{
	if (Depth > PDLootTable::MaxDepth)
	{
		return;
	}

	for (const FPDLootRoll& LootRoll : Rolls)
	{
		TArray<const FPDLootEntry*> Candidates;
		if (LootRoll.SharedPool)
		{
			for (const FPDLootEntry& Entry : LootRoll.SharedPool->Entries)
			{
				Candidates.Add(&Entry);
			}
		}
		for (const FPDLootEntry& Entry : LootRoll.Pool)
		{
			Candidates.Add(&Entry);
		}
		if (Candidates.IsEmpty())
		{
			continue;
		}

		// 세트: 모든 후보가 한 번씩 나온다.
		if (LootRoll.MaxPicks <= 0)
		{
			for (const FPDLootEntry* Entry : Candidates)
			{
				AddEntryResult(*Entry, Catalog, Random, OutItems, Depth);
			}
			continue;
		}

		int32 TotalWeight = 0;
		for (const FPDLootEntry* Entry : Candidates)
		{
			TotalWeight += FMath::Max(Entry->Weight, 1);
		}

		const int32 MinPicks = FMath::Clamp(LootRoll.MinPicks, 0, LootRoll.MaxPicks);
		const int32 Picks = Random.RandRange(MinPicks, LootRoll.MaxPicks);
		for (int32 Pick = 0; Pick < Picks; ++Pick)
		{
			int32 Ticket = Random.RandRange(0, TotalWeight - 1);
			for (const FPDLootEntry* Entry : Candidates)
			{
				Ticket -= FMath::Max(Entry->Weight, 1);
				if (Ticket < 0)
				{
					AddEntryResult(*Entry, Catalog, Random, OutItems, Depth);
					break;
				}
			}
		}
	}
}

void UPDLootTable::AddEntryResult(
	const FPDLootEntry& Entry,
	const UPDItemCatalog& Catalog,
	FRandomStream& Random,
	TArray<FPDItemInstance>& OutItems,
	const int32 Depth)
{
	if (Entry.SubTable)
	{
		Entry.SubTable->RollInto(Catalog, Random, OutItems, Depth + 1);
		return;
	}

	// 빈 종류/미등록 종류는 추출 난수도 소비하지 않는다.
	if (!Entry.ItemId.IsValid() || !Catalog.FindDefinition(Entry.ItemId)) return;
	const int32 MinCount = FMath::Max(Entry.MinCount, 1);
	const int32 Count = Random.RandRange(MinCount, FMath::Max(Entry.MaxCount, MinCount));
	CreateItemStacks(Entry.ItemId, Count, Catalog, OutItems);
}

void UPDLootTable::CreateItemStacks(const FGameplayTag ItemId, const int32 Quantity,
	const UPDItemCatalog& Catalog, TArray<FPDItemInstance>& OutItems)
{
	// 빈 종류는 꽝이다.
	const UPDItemDefinition* Definition = ItemId.IsValid() ? Catalog.FindDefinition(ItemId) : nullptr;
	if (!Definition)
	{
		return;
	}

	// 한 스택에 다 들어가지 않으면 최대 스택씩 나눠 만든다. 쌓지 않는 아이템은 하나씩이다.
	const int32 StackSize = FMath::Max(Definition->MaxStackSize, 1);
	for (int32 Remaining = Quantity; Remaining > 0; Remaining -= StackSize)
	{
		OutItems.Add(FPDItemInstance::MakeNew(ItemId, FMath::Min(Remaining, StackSize)));
	}
}

#if WITH_EDITOR
EDataValidationResult UPDLootTable::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	for (int32 RollIndex = 0; RollIndex < Rolls.Num(); ++RollIndex)
	{
		const FPDLootRoll& LootRoll = Rolls[RollIndex];
		if (LootRoll.MaxPicks > 0 && LootRoll.MinPicks > LootRoll.MaxPicks)
		{
			Context.AddError(FText::FromString(FString::Printf(
				TEXT("Rolls[%d]의 MinPicks가 MaxPicks보다 큽니다."), RollIndex)));
			Result = EDataValidationResult::Invalid;
		}
		for (const FPDLootEntry& Entry : LootRoll.Pool)
		{
			if (Entry.SubTable == this)
			{
				Context.AddError(FText::FromString(FString::Printf(
					TEXT("Rolls[%d]의 후보가 이 테이블 자신을 하위 테이블로 가리킵니다."), RollIndex)));
				Result = EDataValidationResult::Invalid;
			}
		}
	}
	return Result;
}
#endif
