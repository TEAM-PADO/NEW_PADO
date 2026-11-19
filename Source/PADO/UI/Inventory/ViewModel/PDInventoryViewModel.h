// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SlateWrapperTypes.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "PDInventoryViewModel.generated.h"

class UPDInventoryCommandComponent;
class UPDInventoryComponent;
class UPDLootContainerComponent;
enum class EPDItemAction : uint8;

DECLARE_MULTICAST_DELEGATE_OneParam(FPDInventoryDataChanged, bool /*ExternalOnly*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FPDInventoryRevealed, const FPDItemInstance&, bool /*Highlight*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDInventoryQuantityRequested, const FPDInventoryQuantityRequest&);

/** Local main-inventory presentation and input intents. Actual item changes remain in the existing server systems. */
UCLASS(BlueprintType)
class PADO_API UPDInventoryViewModel : public UPDViewModelBase
{
	GENERATED_BODY()
public:
	virtual UWorld* GetWorld() const override;

	UPROPERTY(BlueprintReadOnly, FieldNotify) FPDInventoryScreenViewData ViewData;
	UPROPERTY(BlueprintReadOnly, FieldNotify) FText StatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bRequestPending = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 SelectedSlotIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, FieldNotify) FPDInventoryQuantityRequest QuantityRequest;
	UFUNCTION(BlueprintPure, FieldNotify) ESlateVisibility GetStatusVisibility() const;

	/** Returns a token so an older widget cannot close or operate a newer screen session. */
	int32 BeginView(float InStatusDuration, float InPendingTimeout);
	void EndView(int32 Session);
	bool IsCurrentSession(int32 Session) const { return Session != 0 && Session == ActiveSession; }
	void Advance(float DeltaTime);
	void Refresh(bool bExternalOnly = false);
	/** Presentation continuation after a station service temporarily owns the external endpoint. */
	void ShowServiceStatus(const FText& Message, bool bReopenStash);

	UPDInventoryComponent* GetInventory() const { return Inventory; }
	UPDLootContainerComponent* GetOpenedContainer() const { return BoundContainer; }
	bool IsRequestPending() const { return bSubmitting || PendingRequestId != INDEX_NONE; }
	bool IsStashOpen() const;
	bool HasExternal() const { return BoundContainer || IsStashOpen(); }
	int32 GetStashPage() const { return StashPage; }
	UFUNCTION(BlueprintCallable) void SetStashPage(int32 Page);
	UFUNCTION(BlueprintCallable) bool MoveStashPage(int32 Step);
	UFUNCTION(BlueprintCallable) void SetStashSearch(const FText& Text);
	UFUNCTION(BlueprintCallable) void SortStash();
	UFUNCTION(BlueprintCallable) void StoreAllInStash();

	bool CanDropOnInventorySlot(const FPDInventoryDragData& Operation, int32 TargetSlot, bool bForceSwap) const;
	bool DropOnInventorySlot(const FPDInventoryDragData& Operation, int32 TargetSlot, bool bForceSwap);
	bool CanDropOnSafePocket(const FPDInventoryDragData& Operation) const;
	bool DropOnSafePocket(const FPDInventoryDragData& Operation, bool bForceSwap);
	bool CanDropOnEquipmentSlot(const FPDInventoryDragData& Operation, int32 EquipmentSlot) const;
	bool DropOnEquipmentSlot(const FPDInventoryDragData& Operation, int32 EquipmentSlot);
	bool CanDropOnContainerSlot(const FPDInventoryDragData& Operation, int32 ContainerSlot, bool bForceSwap) const;
	bool DropOnContainerSlot(const FPDInventoryDragData& Operation, int32 ContainerSlot, bool bForceSwap);
	bool DropOnFilteredStash(const FPDInventoryDragData& Operation);
	UFUNCTION(BlueprintCallable) void WithdrawSafePocket(const FPDItemInstance& Item, bool bChooseQuantity = false);
	UFUNCTION(BlueprintCallable) void QuickMove(const FPDItemInstance& Item, int32 SlotIndex, bool bFromContainer);
	void RequestQuickTransfer(const FPDItemInstance& Item, int32 SlotIndex, EPDInventoryLocation Source);
	FText GetQuickTransferHint(const FPDItemInstance& Item, EPDInventoryLocation Source) const;
	UFUNCTION(BlueprintCallable) void RequestHold(int32 EquipmentSlot);
	UFUNCTION(BlueprintCallable) void RequestEquip(const FPDItemInstance& Item, int32 InventorySlot);
	UFUNCTION(BlueprintCallable) void RequestUnequip(const FPDItemInstance& Item, int32 EquipmentSlot);
	UFUNCTION(BlueprintCallable) void RequestSplit(const FPDItemInstance& Item, int32 InventorySlot);
	UFUNCTION(BlueprintCallable) void RequestStashSplit(const FPDItemInstance& Item, int32 StashSlot);
	UFUNCTION(BlueprintCallable) void RequestDrop(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment);
	UFUNCTION(BlueprintCallable) void RequestStashDrop(const FPDItemInstance& Item, int32 StashSlot);
	void RequestUnloadAmmo(const FPDItemInstance& Item,int32 Slot,bool bStash);
	/** Shared context-menu entry point. The location always describes the real source slot. */
	void RequestItemAction(EPDItemAction Action, const FPDItemInstance& Item, int32 Slot, EPDInventoryLocation Location, int32 Quickslot = INDEX_NONE);
	UFUNCTION(BlueprintCallable) void RequestRegisterQuickslot(const FPDItemInstance& Item, int32 InventorySlot, int32 Quickslot);
	UFUNCTION(BlueprintCallable) void RequestUnregisterQuickslot(int32 Quickslot);
	UFUNCTION(BlueprintCallable) void RequestUse(const FPDItemInstance& Item, int32 InventorySlot);
	UFUNCTION(BlueprintCallable) void SelectItem(const FPDItemInstance& Item, int32 SlotIndex, EPDInventoryLocation Location = EPDInventoryLocation::Inventory);
	EPDInventoryLocation GetSelectedLocation() const { return SelectedLocation; }
	UFUNCTION(BlueprintCallable) void ClearItemSelection();
	bool IsItemSelected(const FPDItemInstance& Item, int32 SlotIndex) const;
	const FPDItemInstance* FindSelectedItem() const;
	const FPDItemInstance* FindBagItem(int32 SlotIndex) const;
	int32 FindQuickslot(const FPDItemInstance& Item) const;
	bool IsHeldEquipment(int32 SlotIndex) const;

	UFUNCTION(BlueprintCallable) bool ConfirmQuantity(int64 RequestId, int32 Quantity);
	UFUNCTION(BlueprintCallable) void CancelQuantity(int64 RequestId);
	void SubmitDrop(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment, int32 Quantity);

	FPDInventoryDataChanged OnDataChanged;
	FSimpleMulticastDelegate OnSelectionChanged;
	FSimpleMulticastDelegate OnInteractionInvalidated;
	FPDInventoryRevealed OnContainerItemRevealed;
	FPDInventoryQuantityRequested OnQuantityRequested;
	FSimpleMulticastDelegate OnQuantityDismissed;

protected:
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;
	virtual void OnWorldChanged() override;

private:
	bool TryBindInventory();
	void BindSources(UPDInventoryComponent* InInventory, UPDInventoryCommandComponent* InCommands);
	void UnbindInventory();
	void BindContainer(UPDLootContainerComponent* Container);
	UFUNCTION() void HandleInventoryChanged();
	UFUNCTION() void HandleCommandCompleted(const FPDInventoryCommandResult& Result);
	UFUNCTION() void HandleOpenedContainerChanged();
	UFUNCTION() void HandleContainerChanged();
	void RefreshExternalData();
	void TryOpenInventoryStash();
	void ResetContext();
	bool Submit(const FPDInventoryCommand& Command);
	void ClearPending();
	void PublishPending();
	void ShowStatus(const FText& Message);
	void SetStatusText(const FText& Message);
	void RefreshUseProgress();
	int32 FindEquipmentSlotForAction(const FPDItemInstance& Item) const;
	/** Set for incoming weapons; INDEX_NONE means both weapon slots are occupied. */
	TOptional<int32> GetQuickTransferEquipmentSlot(const FPDItemInstance& Item, EPDInventoryLocation Source) const;
	EPDInventoryLocation GetDragSourceLocation(const FPDInventoryDragData& Operation) const;
	bool IsDragSourceCurrent(const FPDInventoryDragData& Operation) const;
	/** Preview, menus, drag/drop and quick move all use these same command builders. */
	bool BuildEquipmentCommand(const FPDItemInstance& Item, int32 SourceSlot, EPDInventoryLocation Source,
		int32 EquipmentSlot, FPDInventoryCommand& OutCommand) const;
	bool EquipFromLocation(const FPDItemInstance& Item, int32 SourceSlot, EPDInventoryLocation Source, int32 EquipmentSlot = INDEX_NONE);
	bool UnequipToInventory(const FPDItemInstance& Item, int32 EquipmentSlot, int32 TargetSlot = INDEX_NONE);
	bool BuildTransferCommand(const FPDItemInstance& Item, int32 SourceSlot, EPDInventoryLocation Source,
		EPDInventoryLocation Target, int32 TargetSlot, FPDInventoryCommand& OutCommand) const;
	bool TransferFromLocation(const FPDItemInstance& Item, int32 SourceSlot, EPDInventoryLocation Source,
		EPDInventoryLocation Target, int32 TargetSlot = INDEX_NONE);
	bool TransferSafePocket(const FPDInventoryDragData& Operation, EPDInventoryLocation Target, int32 TargetSlot, bool bForceSwap);
	void AskQuantity(const FText& Title, const FPDItemInstance& Item, int32 Min, int32 Max, int32 Default,
		const FPDInventoryCommand& Command);

	UPROPERTY(Transient) TObjectPtr<UPDInventoryComponent> Inventory;
	UPROPERTY(Transient) TObjectPtr<UPDInventoryCommandComponent> Commands;
	UPROPERTY(Transient) TObjectPtr<UPDLootContainerComponent> BoundContainer;
	TSet<FGuid> KnownRevealedIds;
	FGuid SelectedItemId;
	EPDInventoryLocation SelectedLocation = EPDInventoryLocation::Inventory;
	int32 StashPage = 0;
	FString StashFilter;
	int32 SessionSerial = 0;
	int32 ActiveSession = 0;
	bool bInventoryStashPending = false;
	float StatusDuration = 4.0f;
	float PendingTimeout = 3.0f;
	float StatusRemaining = 0.0f;
	FText UsingItemName;
	bool bShowingUseProgress = false;
	int32 PendingRequestId = INDEX_NONE;
	EPDInventoryCommandType PendingCommandType = EPDInventoryCommandType::Move;
	int32 PendingRevision = INDEX_NONE;
	float PendingElapsed = 0.0f;
	bool bSubmitting = false;
	TArray<FPDInventoryCommandResult> SynchronousResults;
	int64 QuantitySerial = 0;
	FPDInventoryCommand QuantityCommand;

#if WITH_DEV_AUTOMATION_TESTS
	friend struct FPDInventoryViewModelTestAccess;
	TFunction<int32(const FPDInventoryCommand&)> CommandSenderOverride;
#endif
};
