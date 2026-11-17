// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "NPC/Service/Struct/PDServiceResearchLevel.h"
#include "NPC/Service/Struct/PDQuestObjective.h"
#include "PDServiceProgressData.generated.h"

/**
 * 개인 프로필에 저장하는 NPC 진행입니다(계약 v1). 복제용 `FPDServiceRuntimeState`와 따로 두어 저장 버전이 바뀌어도
 * 화면·복제 필드를 직접 바꾸지 않습니다. 해금 목록이 실제 권한의 기준이며, 복원 때 완료 기록으로 다시 계산하지 않습니다.
 * 배열은 집합으로 비교합니다(순서 무관).
 */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceProgressData
{
	GENERATED_BODY()

	static constexpr int32 CurrentSchemaVersion = 1;
	bool ValidateObjectiveState(FString& OutError) const;

	/** 1만 해석합니다. 0을 "필드 없음"으로 보지 않습니다. 필드가 없는 옛 프로필은 코어가 기본값을 명시적으로 만듭니다. */
	UPROPERTY(BlueprintReadOnly)
	int32 SchemaVersion = CurrentSchemaVersion;

	UPROPERTY(BlueprintReadOnly)
	int64 Money = 0;

	/** NPC 진행 변경 순서입니다. 코어의 ProfileRevision과 독립이며 서로 비교하지 않습니다. */
	UPROPERTY(BlueprintReadOnly)
	int64 Revision = 0;

	/** 의뢰 정의 표의 행 이름입니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FName> AcceptedQuests;

	UPROPERTY(BlueprintReadOnly)
	TArray<FName> CompletedQuests;
	/** Additive fields: older schema-1 profiles deserialize with empty progress/history. */
	UPROPERTY(BlueprintReadOnly) TArray<FName> GoalCompletedQuests;
	UPROPERTY(BlueprintReadOnly) TArray<FPDQuestObjectiveProgress> QuestObjectives;
	UPROPERTY(BlueprintReadOnly) TArray<FPDQuestEventHistory> QuestHistory;
	UPROPERTY(BlueprintReadOnly) FGuid QuestRaidId;
	UPROPERTY(BlueprintReadOnly) FGuid ResolvedQuestRaidId;
	UPROPERTY(BlueprintReadOnly) TArray<FGuid> ProcessedQuestEvents;

	/** `Item.Id.*` 태그입니다. */
	UPROPERTY(BlueprintReadOnly)
	FGameplayTagContainer UnlockedItems;

	/** 예: `Research`(연구 서비스). */
	UPROPERTY(BlueprintReadOnly)
	TArray<FName> UnlockedServices;

	/** 예: `Region_Next`. 지역 맵이 아직 없어도 보존·표시합니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FName> UnlockedRegions;

	/** 연구 정의 표의 행 이름과 단계(0 이상)입니다. 없는 연구는 0단계입니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FPDServiceResearchLevel> ResearchLevels;
};
