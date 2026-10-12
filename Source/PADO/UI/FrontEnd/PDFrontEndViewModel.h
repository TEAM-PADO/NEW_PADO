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
class UPDProfileSubsystem;
struct FPDProfileSaveResult;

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

	/** 기획의 1인당 저장 슬롯 수다. */
	static constexpr int32 MaxSlots = 3;
	/** 저장 데이터가 하나라도 있어야 이어하기를 누를 수 있다. */
	UFUNCTION(BlueprintPure) bool HasSavedSlot() const;
	/** 비밀번호 방 형식: 영문 대소문자와 숫자 4~16자, 대소문자 구분. 서버도 같은 조건을 다시 검사한다. */
	static bool IsValidPasswordFormat(const FString& Password);
	/** 저장 파일의 계정 구분값이다. 코어가 계정 조회 함수를 제공하면 그 값으로 바꾼다. */
	static FString ResolveOwnerId(const ULocalPlayer* Player);
	/** 슬롯 번호(0부터)를 저장 기능의 슬롯 ID로 바꾼다. */
	static FString SlotIdOf(int32 SlotIndex);
	/** 비밀번호를 여러 번 틀려 다시 시도할 수 없는 남은 초다. 0이면 대기가 없다. */
	int32 GetPasswordRetrySeconds() const;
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
	UPROPERTY(Transient) TObjectPtr<UPDProfileSubsystem> Profile;
	int64 PendingSaveId = 0;
	double PasswordRetryAllowedAt = 0.0;
	FTimerHandle PasswordRetryHandle;
	void HandleProfileRequest(const FPDFrontEndRequest& Request);
	void RefreshSlots();
	void EnterBase();
	void StartPasswordRetryWait();
	void UpdatePasswordRetryStatus();
	UFUNCTION() void HandleProfileLoaded(bool bSuccess, const FString& Error);
	UFUNCTION() void HandleProfileSaved(const FPDProfileSaveResult& Result);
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
