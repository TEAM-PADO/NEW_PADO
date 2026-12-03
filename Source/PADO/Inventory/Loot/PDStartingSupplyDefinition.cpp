#include "Inventory/Loot/PDStartingSupplyDefinition.h"

#include "Inventory/PDItemContainer.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	FString EntryKey(const FPDStartingSupplyEntry& Entry)
	{
		const FName Quest = Entry.QuestRule == EPDStartingSupplyQuestRule::Everyone ? NAME_None : Entry.QuestId;
		return FString::Printf(TEXT("%s|%d|%s"), *Entry.ItemId.ToString(), static_cast<int32>(Entry.QuestRule), *Quest.ToString());
	}
}

TSet<FName> UPDStartingSupplyDefinition::GetReferencedQuests() const
{
	TSet<FName> Quests;
	for (const FPDStartingSupplyEntry& Entry : Entries)
		if (Entry.QuestRule != EPDStartingSupplyQuestRule::Everyone && !Entry.QuestId.IsNone()) Quests.Add(Entry.QuestId);
	return Quests;
}

bool UPDStartingSupplyDefinition::TryPopulate(const int32 StartingPlayerCount,
	const UPDItemCatalog& Catalog, FPDItemContainer& InOutContainer, FString& OutError,
	const TMap<FName, int32>& QuestCompletions) const
{
	OutError.Reset();
	if (StartingPlayerCount < 1 || StartingPlayerCount > 4 || Entries.IsEmpty())
	{
		OutError = TEXT("Supply requires 1-4 confirmed participants and a nonempty item list.");
		return false;
	}
	FPDItemContainer Plan = InOutContainer;
	TSet<FString> Seen;
	for (const FPDStartingSupplyEntry& Entry : Entries)
	{
		const UPDItemDefinition* Definition = Catalog.FindDefinition(Entry.ItemId);
		const FString Key = EntryKey(Entry);
		const bool bQuestRule = Entry.QuestRule != EPDStartingSupplyQuestRule::Everyone;
		if (!Definition || Seen.Contains(Key) || Entry.QuantityPerPlayer <= 0 || (bQuestRule && Entry.QuestId.IsNone()))
		{
			OutError = TEXT("Supply contains an unknown/duplicate item or invalid quantity.");
			return false;
		}
		Seen.Add(Key);
		const int32* Found = bQuestRule ? QuestCompletions.Find(Entry.QuestId) : nullptr;
		const int32 Completed = FMath::Clamp(Found ? *Found : 0, 0, StartingPlayerCount);
		const int32 Players = Entry.QuestRule == EPDStartingSupplyQuestRule::QuestCompleted ? Completed
			: Entry.QuestRule == EPDStartingSupplyQuestRule::QuestNotCompleted ? StartingPlayerCount - Completed : StartingPlayerCount;
		const int64 Total = static_cast<int64>(Entry.QuantityPerPlayer) * Players;
		if (Total > MAX_int32)
		{
			OutError = TEXT("Supply contains an unknown/duplicate item or invalid quantity.");
			return false;
		}
		if (Total == 0) continue;
		// 칸 제한 상자에 절대 들어갈 수 없는 수량은 아이템을 생성하기 전에 거절한다.
		if (!Plan.HasUnlimitedSlots() && Total > static_cast<int64>(Plan.GetSlotCapacity()) * FMath::Max(Definition->MaxStackSize, 1))
		{
			OutError = TEXT("Supply exceeds its container's total stack capacity.");
			return false;
		}
		// AddUpTo는 일부만 넣을 수 있으므로 사본에서 전량 지급을 확인한 뒤 반영한다.
		if (Plan.AddUpTo(Entry.ItemId, static_cast<int32>(Total), Catalog) != Total)
		{
			OutError = TEXT("Supply does not fit its container or item definition.");
			return false;
		}
	}
	InOutContainer = MoveTemp(Plan);
	return true;
}

#if WITH_EDITOR
EDataValidationResult UPDStartingSupplyDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	TSet<FString> Seen;
	if (Entries.IsEmpty())
	{
		Context.AddError(FText::FromString(TEXT("Starting supply must contain items.")));
		Result = EDataValidationResult::Invalid;
	}
	for (const FPDStartingSupplyEntry& Entry : Entries)
	{
		const FString Key = EntryKey(Entry);
		if (!Entry.ItemId.IsValid() || !Entry.ItemId.MatchesTag(FGameplayTag::RequestGameplayTag(TEXT("Item.Id")))
			|| Seen.Contains(Key) || Entry.QuantityPerPlayer <= 0 || Entry.QuantityPerPlayer > MAX_int32 / 4
			|| (Entry.QuestRule != EPDStartingSupplyQuestRule::Everyone && Entry.QuestId.IsNone()))
		{
			Context.AddError(FText::FromString(TEXT("Starting supply requires unique item/quest rules, quest IDs for quest rules and positive, bounded quantities.")));
			Result = EDataValidationResult::Invalid;
		}
		Seen.Add(Key);
	}
	return Result;
}
#endif
