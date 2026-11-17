#include "Core/Profile/Struct/PDProfileData.h"

namespace PDProfileProgress
{
	/** 현재 콘텐츠보다 여유 있는 저장·전송 한도입니다. 콘텐츠의 해금 조건·연구 최대 단계를 대신하지 않습니다. */
	constexpr int32 MaxEntries = 512;
	constexpr int32 MaxIdentifierLength = 128;

	/** 집합 의미의 배열에서 빈 ID·중복·과도한 이름을 거절하며 원본 순서를 변경하지 않습니다. */
	bool ValidateNames(const TArray<FName>& Names)
	{
		TSet<FName> Seen;
		for (FName Id : Names)
		{
			bool bAlreadyPresent = false;
			Seen.Add(Id, &bAlreadyPresent);
			if (Id.IsNone() || bAlreadyPresent || Id.GetStringLength() > MaxIdentifierLength)
			{
				return false;
			}
		}
		return true;
	}
}

bool FPDProfileData::ValidatePersistentProgress(const FPDServiceProgressData& Progress, const FName AbilityId, FString& OutError)
{
	OutError.Reset();
	if(!Progress.ValidateObjectiveState(OutError)) return false;
	const int64 EntryCount = int64(Progress.AcceptedQuests.Num()) + Progress.CompletedQuests.Num()
		+ Progress.UnlockedItems.Num() + Progress.UnlockedServices.Num() + Progress.UnlockedRegions.Num() + Progress.ResearchLevels.Num()
		+ Progress.GoalCompletedQuests.Num()+Progress.QuestObjectives.Num()+Progress.QuestHistory.Num()+Progress.ProcessedQuestEvents.Num();
	if (Progress.SchemaVersion != FPDServiceProgressData::CurrentSchemaVersion || Progress.Money < 0
		|| Progress.Revision < 0 || EntryCount > PDProfileProgress::MaxEntries
		|| AbilityId.GetStringLength() > PDProfileProgress::MaxIdentifierLength)
	{
		OutError = TEXT("개인 진행 형식·재화·개정 번호 또는 전송 한도가 올바르지 않습니다.");
		return false;
	}
	if (!PDProfileProgress::ValidateNames(Progress.AcceptedQuests) || !PDProfileProgress::ValidateNames(Progress.CompletedQuests)
		|| !PDProfileProgress::ValidateNames(Progress.UnlockedServices) || !PDProfileProgress::ValidateNames(Progress.UnlockedRegions)
		|| Progress.AcceptedQuests.ContainsByPredicate([&Progress](FName Id) { return Progress.CompletedQuests.Contains(Id); }))
	{
		OutError = TEXT("개인 진행에 빈 ID·중복 또는 수락·완료 의뢰 충돌이 있습니다.");
		return false;
	}
	TSet<FName> ResearchIds;
	for (const FPDServiceResearchLevel& Entry : Progress.ResearchLevels)
	{
		bool bAlreadyPresent = false;
		ResearchIds.Add(Entry.ResearchId, &bAlreadyPresent);
		if (Entry.ResearchId.IsNone() || bAlreadyPresent || Entry.Level < 0
			|| Entry.ResearchId.GetStringLength() > PDProfileProgress::MaxIdentifierLength)
		{
			OutError = TEXT("연구 진행의 ID·단계가 올바르지 않습니다.");
			return false;
		}
	}
	for (const FGameplayTag& ItemId : Progress.UnlockedItems)
	{
		if (!ItemId.IsValid() || !ItemId.ToString().StartsWith(TEXT("Item.Id."))
			|| ItemId.GetTagName().GetStringLength() > PDProfileProgress::MaxIdentifierLength)
		{
			OutError = TEXT("추가 아이템 해금에는 Item.Id 하위 태그가 필요합니다.");
			return false;
		}
	}
	return true;
}
