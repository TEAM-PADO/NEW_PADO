#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/GameFlow/Enum/PDGameFlowState.h"
#include "Core/GameFlow/Struct/PDPendingJoin.h"
#include "Core/Session/Struct/PDSessionSettings.h"
#include "Core/Session/Struct/PDSessionOperationResult.h"
#include "PDGameFlowSubsystem.generated.h"

class APlayerController;
class UPDSessionSubsystem;
struct FPDSessionEntry;
struct FWorldContext;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowStateChanged, EPDGameFlowState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowFailed, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowPasswordRequired, const FPDPendingJoin&, PendingJoin);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowProfileSelectionRequired, const FPDPendingJoin&, PendingJoin);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDGameFlowSessionSearchComplete, bool, bSuccess, const TArray<FPDSessionEntry>&, Sessions);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowFailureDetailed, const FPDSessionOperationResult&, Result);

/**
 * 로컬 세션 흐름과 맵 이동을 조율합니다.
 *
 * 세션 입출력은 UPDSessionSubsystem이 담당하고,
 * 권한이 필요한 정거장·레이드 규칙은 GameMode가 담당합니다.
 */
UCLASS()
class PADO_API UPDGameFlowSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 현재 GameInstance의 지역 필수 자원을 비동기로 준비합니다. 같은 월드·지역의 중복 요청은 기존 ID를 반환합니다. */
	FGuid PrepareRegionAssets(UWorld* RequestWorld, FName RegionId);
	/** 알려진 요청만 조회합니다. 미완료이면 완료=false이며 성공은 모든 필수 객체를 찾았을 때만 true입니다. */
	bool GetRegionAssetPreparation(FGuid RequestId, bool& bOutComplete, bool& bOutSuccess, FString& OutError) const;
	/** 이전 콜백을 무효화하고 로딩 핸들을 해제합니다. 실제 메모리 회수 시점은 엔진이 결정합니다. */
	void CancelRegionAssetPreparation();

	/** Listen 세션을 생성한 뒤 호스트를 설정된 정거장 맵으로 이동시킵니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestCreateStationSession(const FPDSessionSettings& Settings, const FString& Password);

	/** 광고 중인 PADO 세션 목록을 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestFindSessions(const FString& ProductId, int32 MaxResults = 50);

	/** 공개방 참가를 요청합니다. 비밀번호방은 접속하지 않고 PendingJoin으로 보관합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestJoinStation(const FPDSessionEntry& Session);

	/** 참가 대상이 데이터 선택을 기다릴 때 UI가 슬롯 준비·확인 후 명시적으로 호출합니다. 자동 접속하지 않습니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void ContinuePendingJoin();
	/** 메뉴의 실제 월드·세션·작업 상태와 선택 프로필을 함께 검사하여 생성·참가 버튼에 사용합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	bool CanEnterStationSession(FString& OutError) const;
	/** 설정된 로컬 메뉴 월드인지 확인합니다. 상태 열거형만으로 참가를 허용하지 않습니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	bool IsInMainMenu() const;

	/** PendingJoin 비밀번호를 제출하고 세션 참가를 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void SubmitPendingJoinPassword(const FString& Password);

	/** 접속을 시도하지 않고 선택된 비밀번호방 PendingJoin을 제거합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void CancelPendingJoin();

	/** 실패한 참가의 OSS 정리에 실패했을 때만 명시적으로 재시도합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RetryFailedJoinCleanup();
	/** 엔진 OnlineSession 확장 지점에서 본인 PendingNetGame의 참가 실패만 처리합니다. */
	bool TryHandleStationJoinDisconnect(UWorld* FailedWorld, UNetDriver* NetDriver);
	/** 본인 캠프·레이드 서버 연결 단절만 처리하며 기존 손실·저장 정책 후 메뉴로 연결합니다. */
	bool TryHandleSessionDisconnect(UWorld* FailedWorld, UNetDriver* NetDriver);
	/** @brief 마지막 흐름 실패의 코드·요청 ID·진단 설명을 반환합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	FPDSessionOperationResult GetLastFlowFailure() const { return LastFlowFailure; }
	/** @brief 정리 실패로 덮어쓰지 않는 최초 참가 실패입니다. 새 실제 참가 시도 때 비웁니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	FPDSessionOperationResult GetLastJoinFailure() const { return LastJoinFailure; }
	/** @brief 같은 참가 요청의 현재 남은 초를 반환합니다. 불명·취소·다른 요청이면 false와 -1입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	bool GetPasswordRetryRemainingSeconds(FGuid RequestId, double& OutRemainingSeconds) const;
	/** @brief GameFlow 요청의 ID입니다. OSS·프로필·UI 자체 요청 ID와는 독립적입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	FGuid GetActiveRequestId() const { return ActiveFlowRequestId; }
	/** @brief 모든 로컬 흐름 실패를 코드로 통지합니다. 성공·정상 취소·승인 나가기는 실패로 발행하지 않습니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowFailureDetailed OnFlowFailureDetailed;

	/** UI의 정거장 나가기 요청을 소유 Controller의 서버 판정으로 전달합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestLeaveStation();

	/** UI의 맵 공통 나가기 진입점입니다. 서버가 정거장 투표 또는 레이드 결과 규칙을 선택합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestLeaveSession();
	bool CanRetryApprovedMenuReturn() const;
	/** 서버 승인 후에만 호출합니다. 실패 시 같은 승인으로 재시도할 수 있습니다. */
	void BeginApprovedMainMenuReturn();
	/** 맵 누락을 저장·세션 파기 이전에 검사합니다. */
	bool ValidateMainMenuReturn(FString& OutError) const;

	/** 서버 규칙 승인 전에 목적지 설정과 진행 중인 맵 이동을 검사합니다. */
	bool ValidatePartyTravel(bool bToRaid, FString& OutError) const;

	/** 레이드 GameMode의 귀환 승인 뒤 같은 세션의 파티 전체를 정거장으로 이동시킵니다. */
	bool TravelPartyToStation(FString& OutError);

	/** 서버 상태 변경 및 클라이언트 복제 결과에서 로컬 표시 상태를 갱신합니다. */
	void RefreshGameplayWorldState(UWorld* GameplayWorld);

	/** 귀환 도중 새 정거장이 합류를 열지 않도록 서버 전환 문맥을 제공합니다. */
	bool IsReturningParty() const { return bReturningParty; }

	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	EPDGameFlowState GetFlowState() const { return FlowState; }

	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	bool HasPendingJoin() const { return bHasPendingJoin; }

	UFUNCTION(BlueprintPure, Category = "PADO|Game Flow")
	FPDPendingJoin GetPendingJoin() const { return PendingJoin; }

#if !UE_BUILD_SHIPPING
	/** @brief 마지막 지역 준비의 실제 실행 여부·완료 결과·경과 시간을 개발 콘솔에 출력합니다. */
	void LogRegionAssetPreparation() const;
	/** 개발 전용 콘솔 명령에서 최근 세션 검색 결과를 번호로 참가할 수 있게 반환합니다. */
	const TArray<FPDSessionEntry>& GetDebugLastFoundSessions() const { return DebugLastFoundSessions; }
#endif

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowStateChanged OnFlowStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowFailed OnFlowFailed;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowPasswordRequired OnPasswordRequired;

	/** 참가 후보는 유지하되 선택 프로필이 준비되지 않았을 때 데이터 선택 UI를 요청합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowProfileSelectionRequired OnProfileSelectionRequired;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowSessionSearchComplete OnSessionSearchComplete;

private:
	friend class APDStationGameMode;
	friend class APDRaidGameMode;
	friend class APDPlayerController;
	friend class FPDRegionLoadingTest;
	friend class FPDRegionMeasurementTest;
	/** 월드와 요청 세대가 같은 완료만 반영하고 실패를 성공으로 대체하지 않습니다. */
	void CompleteRegionAssetPreparation(FGuid RequestId);
	/** @brief 비동기 대기를 포함한 요청 시간을 한 번 확정하고 Insights 구간을 닫습니다. 취소는 성공으로 기록하지 않습니다. */
	void FinishRegionAssetMeasurement(const TCHAR* Outcome);
	/** 다른 PIE·GameInstance의 월드 정리가 현재 로딩을 취소하지 않도록 소유 월드를 대조합니다. */
	void HandleRegionWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
	FGuid RegionAssetRequestId;
	FName LoadingRegionId;
	TWeakObjectPtr<UWorld> RegionAssetWorld;
	TSharedPtr<FStreamableHandle> RegionAssetHandle;
	TArray<FSoftObjectPath> RegionAssetPaths;
	bool bRegionAssetsPending = false;
	bool bRegionAssetsReady = false;
	FString RegionAssetError;
	/** @brief 시간은 단조 시계의 요청 시작~완료이며 맵 이동·저장·GPU 준비 시간은 포함하지 않습니다. */
	double RegionAssetStartedAt = 0.0;
	double RegionAssetElapsedMs = 0.0;
	uint64 RegionAssetTraceId = 0;
	int32 RegionAssetsAlreadyLoaded = 0;
	bool bRegionAssetMeasurementOpen = false;
	bool bRegionAsyncLoadRequested = false;
	/** @brief 마지막 요청의 실제 완료·실패·취소 결과이며 개발용 생략 성공은 제공하지 않습니다. */
	FString RegionAssetOutcome;
	FDelegateHandle RegionWorldCleanupHandle;
	friend class FPDStationJoinFailureTest;
	friend class FPDRaidPersistenceGateTest;
	friend class FPDMainMenuFlowTest;
	friend class FPDSessionFailureCodeTest;
	friend class FPDFrontEndFailureCodesTest;
	/** @brief OSS의 원본 코드를 받아 기존 완료·복구 함수를 호출합니다. UI 문자열에서 역추론하지 않습니다. */
	UFUNCTION()
	void HandleSessionOperationResult(const FPDSessionOperationResult& Result);
	void BeginFlowRequest(EPDSessionOperation Operation);
	/** @brief 최초 수신 이후 단조 시계로 감소시키며 중복 실패가 같은 대기를 연장하지 않게 합니다. */
	void CapturePasswordRetryTime(const FString& Error);
	FGuid PasswordRetryRequestId;
	double PasswordRetryDeadlineSeconds = -1.0;
	/** @brief 코드형 실패를 발행하고 필요한 경로에만 기존 OnFlowFailed도 통지합니다. */
	void PublishFailure(EPDSessionResultCode Code, const FString& Error, EPDSessionOperation Operation = EPDSessionOperation::None,
		bool bRejectedRequest = false, bool bNotifyLegacy = true, const FGuid& RequestId = FGuid());
	static EPDSessionResultCode ClassifyNetworkFailure(ENetworkFailure::Type Type, const FString& Error);
	static EPDSessionResultCode ClassifyTravelFailure(ETravelFailure::Type Type, const FString& Error);
	FGuid ActiveFlowRequestId;
	EPDSessionOperation ActiveFlowOperation = EPDSessionOperation::None;
	/** @brief OSS 콜백의 동기 처리 범위에서만 유효하며 다른 요청의 코드가 섞이지 않게 복원합니다. */
	EPDSessionResultCode SessionCallbackCode = EPDSessionResultCode::None;
	/** @brief 이 호출 스택에서 GameFlow가 직접 제출한 OSS 요청의 즉시 거절을 구분합니다. */
	EPDSessionOperation SubmittingSessionOperation = EPDSessionOperation::None;
	UPROPERTY(Transient)
	FPDSessionOperationResult LastFlowFailure;
	UPROPERTY(Transient)
	FPDSessionOperationResult LastJoinFailure;
	/** @brief 본인 Pending 연결의 엔진 실패 코드를 정리 시작까지 보관합니다. */
	EPDSessionResultCode PendingJoinFailureCode = EPDSessionResultCode::None;
	/** PIE 접두사·서버 연결·게임 모드를 함께 검사하는 메뉴 경계입니다. */
	static bool IsMainMenuWorld(const UWorld* World);
	void BeginPendingJoin();
	/** 시작 상태의 복제가 늦어도 미완료 기록이 있으면 손실을 적용하며 확정된 탈출 성공은 보존합니다. */
	static bool ShouldApplyRaidDisconnectLoss(bool bMatchStarted, bool bHasRaidRecord, bool bExtractionConfirmed);

	UPROPERTY(Transient)
	TObjectPtr<UPDSessionSubsystem> SessionSubsystem;

	UPROPERTY(Transient)
	FPDPendingJoin PendingJoin;
	FString PendingJoinPassword;

	EPDGameFlowState FlowState = EPDGameFlowState::MainMenu;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle TravelFailureHandle;
	FDelegateHandle NetworkFailureHandle;
	bool bHasPendingJoin = false;
	bool bReturningParty = false;
	/** 같은 파티의 캠프 귀환에서 선택을 복구하는 서버 문맥입니다. 메뉴·새 세션에서 제거합니다. */
	FName PartyRegionId;
	bool bApprovedMenuReturn = false;
	bool bDestroyForMenuInProgress = false;
	bool bSessionDestroyedForMenu = false;
	/** 같은 호스트 단절이 여러 경로에서 통지되어도 손실·저장을 한 번만 반영합니다. */
	bool bRaidDisconnectHandled = false;
	bool bClientStationJoin = false;
	bool bJoinRecoveryActive = false;
	bool bJoinCleanupInProgress = false;
	bool bPasswordReentryAfterCleanup = false;
	bool bCancelJoinAfterCleanup = false;
	FString LastJoinError;

#if !UE_BUILD_SHIPPING
	TArray<FPDSessionEntry> DebugLastFoundSessions;
#endif

	void HandleCreateSessionComplete(bool bSuccess, const FString& Error);

	void HandleJoinSessionComplete(bool bSuccess, const FString& ConnectString);

	void HandleFindSessionsComplete(bool bSuccess, const TArray<FPDSessionEntry>& Sessions);

	void HandleMenuReturnDestroyComplete(bool bSuccess, const FString& Error);
	void OpenMainMenu();
	void HandleFailedJoinDestroyComplete(bool bSuccess, const FString& Error);
	/** 정리는 한 번에 한 요청만 수행하고 성공 후에만 다음 참가를 허용합니다. */
	void BeginJoinRecovery(const FString& Error, EPDSessionResultCode Code = EPDSessionResultCode::UnknownFailure);
	void BeginFailedJoinCleanup();
	bool IsOwnPendingJoinFailure(UWorld* FailedWorld, UNetDriver* NetDriver) const;
	/** null World에서도 소유 GameInstance와 Pending Driver를 함께 대조합니다. */
	static bool MatchesPendingJoinContext(const FWorldContext* Context, const UGameInstance* Instance,
		UWorld* FailedWorld, UNetDriver* NetDriver);

	UFUNCTION()
	void HandleRaidStartApproved();

	void HandlePostLoadMap(UWorld* LoadedWorld);
	void HandleTravelFailure(UWorld* FailedWorld, ETravelFailure::Type FailureType, const FString& Error);
	void HandleNetworkFailure(UWorld* FailedWorld, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& Error);
	bool CanBeginSessionOperation(EPDGameFlowState ExpectedState = EPDGameFlowState::MainMenu) const;
	APlayerController* GetLocalPlayerController() const;
	FString GetConfiguredMapPackageName(bool bStation) const;
	void FailFlow(const FString& Error, EPDSessionResultCode Code = EPDSessionResultCode::UnknownFailure);
	void ClearPendingJoin();
	void SetFlowState(EPDGameFlowState NewState);
	void TravelHostToStation();
	void TravelClientToStation(const FString& ConnectString, const FString& Password);
	/** 왕복 이동의 중복 검사와 ServerTravel 호출을 공통 처리합니다. */
	bool TravelParty(bool bToRaid, FString& OutError);
	/** 출격은 서버 정거장의 선택 지역, 귀환은 기존 캠프 설정으로 해석합니다. */
	bool ResolvePartyDestination(bool bToRaid, FString& OutMap, FString& OutError) const;
};
