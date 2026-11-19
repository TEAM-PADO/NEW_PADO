#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/NPC/Struct/PDTradeSnapshot.h"
#include "UI/NPC/Struct/PDTradeRequest.h"
#include "PDTradeViewModel.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDTradeRequestDelegate, const FPDTradeRequest&, Request);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDTradeNativeRequest, const FPDTradeRequest&);

/** Local trade draft; never modifies inventory, money or saves. */
UCLASS(Blueprintable)
class PADO_API UPDTradeViewModel : public UPDViewModelBase
{
	GENERATED_BODY()

public:
	/** 판매 칸에 올릴 수 있는 최대 묶음 수다(사실상 제한 없음: 가방+창고보다 크다). NPC 창은 18칸부터 다 차면 한 줄씩 늘린다. */
	static constexpr int32 SellSlotCount = 240;
	static constexpr float RequestTimeoutSeconds = 20.f;
	UPROPERTY(BlueprintReadOnly, FieldNotify) FPDTradeSnapshot Snapshot;
	UPROPERTY(BlueprintReadOnly, FieldNotify) EPDTradeMode Mode = EPDTradeMode::Buy;
	UPROPERTY(BlueprintReadOnly, FieldNotify) FName SelectedOfferId;
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 BuyQuantity = 1;
	UPROPERTY(BlueprintReadOnly, FieldNotify) TArray<FPDTradeLine> SellLines;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bBusy = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bSnapshotKnown = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bNeedsRefresh = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) FText StatusText;
	/** Native composition listens once after all fields have been updated. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 PresentationRevision = 0;
	UPROPERTY(BlueprintAssignable) FPDTradeRequestDelegate OnRequest;
	FPDTradeNativeRequest OnNativeRequest;

	UFUNCTION(BlueprintCallable) bool SetSnapshot(const FPDTradeSnapshot& NewSnapshot);
	UFUNCTION(BlueprintCallable) bool SetMode(EPDTradeMode NewMode);
	UFUNCTION(BlueprintCallable) bool SelectOffer(FName EntryId);
	/** 고른 구매 품목을 비운다(보이지 않는 탭의 품목을 실수로 사지 않게). */
	UFUNCTION(BlueprintCallable) void ClearSelectedOffer();
	UFUNCTION(BlueprintCallable) bool SetBuyQuantity(int32 Quantity);
	UFUNCTION(BlueprintCallable) bool AddSellItem(FName StackId, int32 Quantity = 1);
	UFUNCTION(BlueprintCallable) bool SetSellQuantity(FName StackId, int32 Quantity);
	UFUNCTION(BlueprintCallable) bool RemoveSellItem(FName StackId);
	UFUNCTION(BlueprintCallable) void ResetDraft();
	UFUNCTION(BlueprintPure) int32 GetMaxBuyQuantity() const;
	UFUNCTION(BlueprintPure) bool GetTotalPrice(int64& Total) const;
	UFUNCTION(BlueprintPure) bool CanConfirm() const;
	UFUNCTION(BlueprintCallable) bool ConfirmTrade();
	/** Success requires a fresh full snapshot; failure preserves state and the draft. */
	UFUNCTION(BlueprintCallable) bool CompleteRequest(FGuid RequestId, bool bSuccess, FText Message, const FPDTradeSnapshot& NewSnapshot);
	/** Invalidates only the UI context, not an in-flight server operation. */
	UFUNCTION(BlueprintCallable) bool ClearShop();
	const FPDTradeItem* FindOffer(FName EntryId) const;
	const FPDTradeItem* FindStack(FName EntryId) const;
	static FText Text(const TCHAR* Key);
	static bool IsValidSnapshot(const FPDTradeSnapshot& Value);
	static FText DescribeQuantity(const FPDTradeItem* Offer, int32 Quantity);
	static FText DescribeCount(const FPDTradeItem* Offer, int32 Quantity);

protected:
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;

private:
	FGuid PendingId;
	int64 PendingRevision = 0;
	FTSTicker::FDelegateHandle TimeoutHandle;
	void StopTimeout();
	void HandleTimeout();
	void ReconcileDraft();
	void NotifyState();
	bool Reject(const TCHAR* Key);
};
