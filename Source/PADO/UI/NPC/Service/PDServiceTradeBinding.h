#pragma once
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UObject/Object.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "UI/NPC/Struct/PDTradeSnapshot.h"
#include "UI/NPC/Struct/PDTradeRequest.h"
#include "PDServiceTradeBinding.generated.h"
class APDServiceNPC;
class UPDServiceComponent;
class UPDInventoryComponent;
class UPDTradeViewModel;
class UPDServiceRequestSubsystem;

/** Adapts the existing local trade draft to authoritative NPC requests. No client mutations. */
UCLASS()
class PADO_API UPDServiceTradeBinding : public UObject
{
	GENERATED_BODY()
public:
	bool Initialize(APDServiceNPC* NPC, class APlayerController* Controller, UPDTradeViewModel* Model);
	void Shutdown();
	bool Refresh();
	bool WasLastRequestSuccessful() const { return bLastRequestSucceeded; }
	UPDServiceComponent* GetService() const { return Service.Get(); }
	UPDInventoryComponent* GetInventory() const;
	APDServiceNPC* GetNPC() const { return NPC.Get(); }
	void Craft(FGameplayTag ItemId, bool bCoreCraft, int32 Quantity = 1);
	void RequestProgress(EPDServiceType Type, FName DefinitionId);
	bool IsUnlocked(const struct FPDServiceItemData& Row) const;
private:
	void Submit(const FPDTradeRequest& Request);
	UFUNCTION() void HandleResult(const FPDServiceResult& Result);
	FPDTradeSnapshot MakeSnapshot();
	void CompleteIfReady();
	TWeakObjectPtr<APDServiceNPC> NPC;
	TWeakObjectPtr<UPDServiceComponent> Service;
	TWeakObjectPtr<UPDServiceRequestSubsystem> Requests;
	TWeakObjectPtr<UPDTradeViewModel> Model;
	FGuid PendingTrade;
	int64 PendingService = 0;
	FPDServiceResult PendingResult;
	bool bHasResult = false;
	bool bLastRequestSucceeded = false;
	int64 SnapshotRevision = 0;
	int64 LastProgressRevision = -1;
	int32 LastInventoryRevision = -1;
	bool bLastLocked = false;
	TOptional<EPDQuestBlockReason> LastAvailability;
	FTSTicker::FDelegateHandle RefreshTicker;
};
