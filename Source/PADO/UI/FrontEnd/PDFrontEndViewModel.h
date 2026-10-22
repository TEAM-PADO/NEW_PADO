#pragma once

#include "CoreMinimal.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/FrontEnd/Struct/PDFrontEndTypes.h"
#include "Core/GameFlow/Enum/PDGameFlowState.h"
#include "Core/GameFlow/Struct/PDPendingJoin.h"
#include "Core/Session/Struct/PDSessionEntry.h"
#include "Core/Session/Struct/PDSessionOperationResult.h"
#include "Core/Profile/Enum/PDProfileResultCode.h"
#include "PDFrontEndViewModel.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDFrontEndRequestDelegate, const FPDFrontEndRequest&, Request);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDFrontEndNativeRequest, const FPDFrontEndRequest&);
class UPDGameFlowSubsystem;
class UPDProfileSubsystem;
struct FPDProfileOperationResult;
struct FPDProfileSlotInfo;

/** Local presentation. Uses GameFlow by default; an external request handler can replace the adapter. */
UCLASS(Blueprintable)
class PADO_API UPDFrontEndViewModel : public UPDViewModelBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bBusy = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bSlotsKnown = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bCanCreateSession = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bProfileSelected = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bAwaitingProfile = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bPendingJoinReady = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bAwaitingPassword = false;
	/** 참가 실패 뒤 로컬 세션 정리가 실패했다. 다시 정리하거나 취소해야 새 참가가 가능하다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bJoinCleanupFailed = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) FText StatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify) TArray<FPDFrontEndSlot> Slots;
	UPROPERTY(BlueprintReadOnly, FieldNotify) TArray<FPDFrontEndSession> Sessions;
	UPROPERTY(BlueprintReadOnly) bool bSessionsKnown = false;
	/** 조회 원본과 참가 식별자를 유지한 채 방 제목만 부분 일치로 거른다. 서버 조회는 하지 않는다. */
	UFUNCTION(BlueprintPure) TArray<FPDFrontEndSession> GetFilteredSessions(const FString& SearchText) const;
	UPROPERTY(BlueprintAssignable) FPDFrontEndRequestDelegate OnRequest;
	FPDFrontEndNativeRequest OnNativeRequest;
	/** Explicit capability: do not equate friends/password UI with implemented access control. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bSupportsFriendsPassword = false;
	UFUNCTION(BlueprintCallable) bool Request(FPDFrontEndRequest InRequest);
	UFUNCTION(BlueprintCallable) bool CompleteRequest(FGuid RequestId, bool bSuccess, FText Message,
		const TArray<FPDFrontEndSlot>& NewSlots, const TArray<FPDFrontEndSession>& NewSessions);
	UFUNCTION(BlueprintCallable) void SetStatus(FText Message);
	UFUNCTION(BlueprintCallable) void CancelPendingJoin();
	UFUNCTION(BlueprintCallable) void RetryJoinCleanup();
	UFUNCTION(BlueprintCallable) void ContinueSelectedJoin();
	void RefreshCapabilities();
	void BeginProfileSelection();
	static FText SessionResultText(EPDSessionResultCode Code);
	static FText Text(const TCHAR* Key);

	/** 기획의 1인당 저장 슬롯 수다. */
	static constexpr int32 MaxSlots = 3;
	/** 비밀번호 방 형식: 영문 대소문자와 숫자 4~16자, 대소문자 구분. 서버도 같은 조건을 다시 검사한다. */
	static bool IsValidPasswordFormat(const FString& Password);
	/** 코어 슬롯 작업의 결과 코드를 화면 문구로 바꾼다. 오류 문장 대신 코드로 분기한다. */
	static FText ProfileResultText(EPDProfileResultCode Code, const TCHAR* FallbackKey);
	/** 코어 슬롯 정보를 화면 줄로 바꾼다. 읽을 수 없는 파일도 덮어쓰지 않도록 점유된 슬롯으로 둔다. */
	static FPDFrontEndSlot MakeSlotRow(const FPDProfileSlotInfo& Info);
	/** 서버 시간 수신 전 대기는 -1, 대기 없음은 0이다. UI에서 임의의 60초를 만들지 않는다. */
	int32 GetPasswordRetrySeconds() const;
	/** UI 수신 지점. 코어 시간 API가 제공되면 해당 참가 요청의 남은 초를 전달한다. 미제공은 unset이다. */
	void ApplyPasswordRetryTime(FGuid FlowRequestId, TOptional<double> RemainingSeconds);
protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;
	virtual void OnWorldChanged() override;
private:
	friend class FPDFrontEndMenuSelectionTest;
	friend class FPDFrontEndFailureCodesTest;
	friend class FPDFrontEndJoinRecoveryTest;
	friend class FPDFrontEndTimeoutTest;
	friend class FPDFrontEndMenuReturnTest;
	FGuid PendingId;
	EPDFrontEndOperation PendingOperation = EPDFrontEndOperation::QuerySlots;
	FTimerHandle TimeoutHandle;
	TWeakObjectPtr<UWorld> TimerWorld;
	struct FRequestTimeoutContext
	{
		uint64 Generation = 0;
		FGuid RequestId;
		EPDFrontEndOperation Operation = EPDFrontEndOperation::QuerySlots;
		FGuid RecoveryId;
		bool bRecovery = false;
	};
	uint64 TimeoutGeneration = 0;
	FRequestTimeoutContext ArmedTimeout;
	bool bMenuReturnPending = false;
	FGuid MenuReturnRequestId;
	bool bPreserveReturnFailure = false;
	void ClearRequestTimeout();
	void LogRequest(const TCHAR* Event, FGuid RequestId, EPDFrontEndOperation Operation) const;
	void ObserveMenuReturn(EPDGameFlowState State);
	void FinishMenuReturn();
	UPROPERTY(Transient) TObjectPtr<UPDGameFlowSubsystem> GameFlow;
	UPROPERTY(Transient) TObjectPtr<UPDProfileSubsystem> Profile;
	/** 코어 슬롯 작업의 접수 번호다. 같은 번호의 완료 통지만 이 요청의 결과로 본다. */
	int64 PendingProfileRequestId = 0;
	/** 새 데이터의 최초 저장이 실패한 슬롯이다. 같은 슬롯을 다시 누르면 만든 데이터를 다시 저장한다. */
	int32 FailedCreateSlot = INDEX_NONE;
	TOptional<double> PasswordRetryAllowedAt;
	FGuid PasswordRetryRequestId;
	TWeakObjectPtr<UWorld> PasswordRetryWorld;
	FTimerHandle PasswordRetryHandle;
	void HandleProfileRequest(const FPDFrontEndRequest& Request);
	void FinishProfileOperation(const FPDProfileOperationResult& Result);
	void SelectProfile();
	/** 미완료 출격 복구 안내를 띄우고, 닫히면 방 생성·참가를 선택한다. */
	void ShowRecoveredRaidNotice();
	void ResetPasswordRetryWait();
	void UpdatePasswordRetryStatus();
	UFUNCTION() void HandleProfileOperation(const FPDProfileOperationResult& Result);
	TMap<FString, FPDSessionEntry> SessionEntries;
	FGuid BackendRequestId;
	EPDFrontEndOperation BackendOperation = EPDFrontEndOperation::QuerySessions;
	FString DeferredPassword;
	FString PendingSessionId;
	/** GameFlow ID는 UI PendingId·프로필 ID·OSS ID와 비교하지 않는다. */
	FGuid TrackedFlowRequestId;
	EPDSessionOperation TrackedFlowOperation = EPDSessionOperation::None;
	EPDSessionOperation SubmittingFlowOperation = EPDSessionOperation::None;
	EPDSessionResultCode OriginalJoinFailureCode = EPDSessionResultCode::None;
	void SubmitFlowRequest(EPDSessionOperation Operation, TFunctionRef<void()> Submit);
	/** 코어가 참가 실패를 정리하는 동안(RecoveringJoin) 화면이 그 결과를 기다린다. */
	bool bJoinRecoveryUi = false;
	bool bJoinCancelRequested = false;
	void BeginJoinRecoveryUi();
	void ShowJoinCleanupFailed();
	void EndJoinRecoveryUi(FText Message);
	void HandleSessionRequest(const FPDFrontEndRequest& Request);
	void CompleteSessionRequest(bool bSuccess, FText Message);
	void ArmTimeout();
	UFUNCTION() void HandleSessionSearch(bool bSuccess, const TArray<FPDSessionEntry>& Entries);
	UFUNCTION() void HandleFlowState(EPDGameFlowState State);
	UFUNCTION() void HandleFlowFailureDetailed(const FPDSessionOperationResult& Result);
	UFUNCTION() void HandlePasswordRequired(const FPDPendingJoin& Join);
	UFUNCTION() void HandleProfileSelectionRequired(const FPDPendingJoin& Join);
	void HandleTimeout(const FRequestTimeoutContext& Context);
};
