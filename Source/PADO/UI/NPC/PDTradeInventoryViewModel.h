// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/NPC/Enum/PDTradeDragSource.h"
#include "PDTradeInventoryViewModel.generated.h"

class APawn;
class UPDInventoryCommandComponent;
class UPDInventoryComponent;
class UPDTradeViewModel;

USTRUCT(BlueprintType)
struct PADO_API FPDTradeInventoryViewData
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) bool bReady = false;
	UPROPERTY(BlueprintReadOnly) FPDInventoryGridViewData Bag;
	UPROPERTY(BlueprintReadOnly) FPDInventoryGridViewData Stash;
	UPROPERTY(BlueprintReadOnly) FText BagTitle;
	UPROPERTY(BlueprintReadOnly) FText StashTitle;
	UPROPERTY(BlueprintReadOnly) int32 StashPage = 0;
	UPROPERTY(BlueprintReadOnly) int32 StashPageCount = 1;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FPDTradeInventorySourceChanged, const UPDInventoryComponent&);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDTradeInventoryViewChanged, bool /* StashOnly */);

/**
 * Prepared owned-item content for one NPC panel. The existing trade model owns the sale draft;
 * this model only projects that draft onto real bag/stash slots and forwards inventory intents.
 * Panel-scoped, rather than a LocalPlayer singleton: previews and explicit inventory sources
 * must not share their page or source subscriptions with the main inventory or another panel.
 * No widget references, geometry, inventory mutations, prices or trade validation live here.
 */
UCLASS(BlueprintType)
class PADO_API UPDTradeInventoryViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, FieldNotify) FPDTradeInventoryViewData ViewData;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 SelectedBagSlot = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 SelectedStashSlot = INDEX_NONE;

	/** Attach sources while visible; setters also prepare data before the view is constructed. */
	void Open(APawn* OwningPawn);
	void Close();
	void SetInventory(UPDInventoryComponent* InInventory);
	void SetCommands(UPDInventoryCommandComponent* InCommands);
	void SetTradeViewModel(UPDTradeViewModel* InModel);
	void SetDirectSelectionMode(bool bEnabled);
	bool IsDirectSelectionMode() const { return bDirectSelection; }
	UPDInventoryComponent* GetInventory() const { return Inventory.Get(); }
	const TMap<int32, int32>& GetReservedQuantities() const { return ReservedBag; }
	const TMap<int32, int32>& GetReservedStashQuantities() const { return ReservedStash; }

	UFUNCTION(BlueprintCallable) bool SetStashPage(int32 Page);
	bool FindStack(FName StackId, EPDTradeDragSource& OutArea, int32& OutSlot) const;
	bool SubmitMove(EPDTradeDragSource SourceArea, int32 SourceSlot, EPDTradeDragSource TargetArea, int32 TargetSlot);
	/** Capture real source data, including quantities hidden by sale reservations. */
	bool CaptureDrag(EPDTradeDragSource Area, int32 Slot, FPDItemInstance& OutItem, uint64& OutSession) const;
	bool IsDragCurrent(EPDTradeDragSource Area, int32 Slot, const FPDItemInstance& Expected, uint64 Session) const;
	bool SubmitDragMove(EPDTradeDragSource Area, int32 Slot, const FPDItemInstance& Expected, uint64 Session,
		EPDTradeDragSource TargetArea, int32 TargetSlot);
	virtual UWorld* GetWorld() const override;

	/** Existing service adapter must reconcile the sale draft BEFORE the grids are projected. */
	FPDTradeInventorySourceChanged OnInventoryChanged;
	FPDTradeInventoryViewChanged OnDataChanged;
	FSimpleMulticastDelegate OnSelectionChanged;

protected:
	virtual void BeginDestroy() override;

private:
	UFUNCTION() void HandleInventoryChanged();
	void HandleTradeChanged(UObject* Object, UE::FieldNotification::FFieldId Field);
	void BindInventory();
	void UnbindInventory();
	void BindTrade();
	void UnbindTrade();
	bool UpdateReserved();
	void UpdateSelection();
	void Refresh(bool bStashOnly = false);
	const FPDItemContainerEntry* FindEntry(EPDTradeDragSource Area, int32 SlotIndex) const;

	TWeakObjectPtr<APawn> Pawn;
	TWeakObjectPtr<UPDInventoryComponent> InventoryOverride;
	TWeakObjectPtr<UPDInventoryCommandComponent> CommandsOverride;
	TWeakObjectPtr<UPDInventoryComponent> Inventory;
	TWeakObjectPtr<UPDTradeViewModel> TradeModel;
	TMap<int32, int32> ReservedBag;
	TMap<int32, int32> ReservedStash;
	int32 StashPage = 0;
	bool bActive = false;
	bool bDirectSelection = false;
	bool bRefreshingInventory = false;
	uint64 DragSession = 0;
};
