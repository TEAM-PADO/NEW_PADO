#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NPC/Service/Struct/PDServiceQuestItem.h"
#include "NPC/Service/Struct/PDServiceQuestPrerequisite.h"
#include "NPC/Service/Struct/PDQuestObjective.h"
#include "PDServiceQuestData.generated.h"

/** Row name is the quest ID, independent of gameplay-tag registration. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceQuestData : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName NpcId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TitleKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName AcceptLineKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CompleteLineKey;
	/** Shared by NPC detail, journal cards and archived detail; empty artwork uses each WBP's saved fallback. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<class UTexture2D> Artwork;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BriefingKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName RecordTextKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName RegionId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 DisplayOrder = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDQuestObjective> Objectives;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) int64 RewardMoney = 0;
	/** Permanent unlock at goal achievement; normal UnlockRegions still grants at reward claim. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> GoalUnlockRegions;
	/** OR of `&` groups (`&` binds before `|`). Empty means no prerequisite. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestPrerequisite> Prerequisites;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestItem> Materials;
	/** Delivered to the station stash on the first manual acceptance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestItem> AcceptItems;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestItem> Rewards;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> UnlockItems;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> UnlockServices;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> UnlockRegions;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bAutoAccept = false;
};
