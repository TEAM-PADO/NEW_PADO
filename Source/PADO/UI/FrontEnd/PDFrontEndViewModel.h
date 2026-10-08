#pragma once

#include "CoreMinimal.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/FrontEnd/Struct/PDFrontEndTypes.h"
#include "Core/GameFlow/Enum/PDGameFlowState.h"
#include "Core/GameFlow/Struct/PDPendingJoin.h"
#include "Core/Session/Struct/PDSessionEntry.h"
#include "PDFrontEndViewModel.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDFrontEndRequestDelegate, const FPDFrontEndRequest&, Request);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDFrontEndNativeRequest, const FPDFrontEndRequest&);
class UPDGameFlowSubsystem;

/** Local presentation. Uses GameFlow by default; an external request handler can replace the adapter. */
UCLASS(Blueprintable)
class PADO_API UPDFrontEndViewModel : public UPDViewModelBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bBusy = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bSlotsKnown = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bCanCreateSession = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bAwaitingPassword = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) FText StatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify) TArray<FPDFrontEndSlot> Slots;
	UPROPERTY(BlueprintReadOnly, FieldNotify) TArray<FPDFrontEndSession> Sessions;
	UPROPERTY(BlueprintAssignable) FPDFrontEndRequestDelegate OnRequest;
	FPDFrontEndNativeRequest OnNativeRequest;
	/** Explicit capability: do not equate friends/password UI with implemented access control. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bSupportsFriendsPassword = false;
	UFUNCTION(BlueprintCallable) bool Request(FPDFrontEndRequest InRequest);
	UFUNCTION(BlueprintCallable) bool CompleteRequest(FGuid RequestId, bool bSuccess, FText Message,
		const TArray<FPDFrontEndSlot>& NewSlots, const TArray<FPDFrontEndSession>& NewSessions);
	UFUNCTION(BlueprintCallable) void SetStatus(FText Message);
	UFUNCTION(BlueprintCallable) void CancelPendingJoin();
	static FText SessionErrorText(const FString& Error);
	static FText Text(const TCHAR* Key);
protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;
private:
	FGuid PendingId;
	EPDFrontEndOperation PendingOperation = EPDFrontEndOperation::QuerySlots;
	FTimerHandle TimeoutHandle;
	TWeakObjectPtr<UWorld> TimerWorld;
	UPROPERTY(Transient) TObjectPtr<UPDGameFlowSubsystem> GameFlow;
	TMap<FString, FPDSessionEntry> SessionEntries;
	FGuid BackendRequestId;
	EPDFrontEndOperation BackendOperation = EPDFrontEndOperation::QuerySessions;
	FString DeferredPassword;
	FString PendingSessionId;
	void HandleSessionRequest(const FPDFrontEndRequest& Request);
	void CompleteSessionRequest(bool bSuccess, FText Message);
	void ArmTimeout();
	UFUNCTION() void HandleSessionSearch(bool bSuccess, const TArray<FPDSessionEntry>& Entries);
	UFUNCTION() void HandleFlowState(EPDGameFlowState State);
	UFUNCTION() void HandleFlowFailed(const FString& Error);
	UFUNCTION() void HandlePasswordRequired(const FPDPendingJoin& Join);
	UFUNCTION() void HandlePasswordRejected(const FString& Error);
	void HandleTimeout();
};
