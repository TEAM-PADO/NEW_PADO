#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NPC/Service/Struct/PDServiceQuestItem.h"
#include "NPC/Service/Struct/PDServiceQuestPrerequisite.h"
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
	/** OR of `&` groups (`&` binds before `|`). Empty means no prerequisite. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestPrerequisite> Prerequisites;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestItem> Materials;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestItem> Rewards;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> UnlockItems;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> UnlockServices;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> UnlockRegions;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bAutoAccept = false;
};
