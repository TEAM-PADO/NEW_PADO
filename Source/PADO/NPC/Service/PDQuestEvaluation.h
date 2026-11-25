// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Enum/PDServiceResultCode.h"
#include "NPC/Service/Struct/PDServiceMissing.h"
#include "Inventory/Struct/PDInventoryServiceTransaction.h"

class UPDInventoryComponent;
class UPDItemCatalog;
struct FPDServiceQuestData;
struct FPDServiceQuestItem;
struct FPDServiceRuntimeState;

/** Native value snapshots only. No UI, save writes, RPCs or mutable inventory pointers. */
struct FPDQuestGoalProgress
{
	FName Id;
	bool bMaterial = false;
	int32 DefinitionIndex = INDEX_NONE;
	int32 Current = 0;
	int32 Required = 0;
	bool bKnown = false;
	bool bMet = false;
	int32 DisplayCount() const { return FMath::Clamp(Current, 0, FMath::Max(Required, 0)); }
};

struct FPDQuestEvaluation
{
	FName QuestId;
	FName NpcId;
	bool bExists = false;
	bool bAccepted = false;
	bool bCompleted = false;
	/** Durable achievement used for prerequisite unlocks; never a substitute for current submission checks. */
	bool bGoalReached = false;
	bool bGoalsMet = false;
	/** Quest conditions and reward delivery fit, independently of which screen/NPC is open. */
	bool bReadyToSubmit = false;
	/** Includes the service context when obtained from UPDServiceComponent. */
	bool bCanSubmit = false;
	EPDQuestBlockReason Reason = EPDQuestBlockReason::UnknownQuest;
	EPDServiceResultCode ResultCode = EPDServiceResultCode::InvalidRequest;
	TArray<FPDQuestGoalProgress> Goals;
	TArray<FPDServiceMissing> Missing;
	FPDInventoryServiceTransaction Submission;
};

namespace PDQuestEvaluation
{
	bool AppendItemGrants(const UPDItemCatalog& Catalog, const TArray<FPDServiceQuestItem>& Items,
		FPDInventoryServiceTransaction& Transaction);
	PADO_API FPDQuestEvaluation Evaluate(FName Id, const FPDServiceQuestData* Quest,
		const FPDServiceRuntimeState& State, const UPDInventoryComponent* Inventory);
	PADO_API EPDServiceResultCode ResultCode(EPDQuestBlockReason Reason);
	PADO_API const TCHAR* Diagnostic(EPDQuestBlockReason Reason);
	PADO_API void Block(FPDQuestEvaluation& Evaluation, EPDQuestBlockReason Reason);
}
