#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Profile/Struct/PDProfileData.h"
#include "Core/Profile/Struct/PDProfileSaveResult.h"
#include "Core/Profile/Struct/PDProfileCheckpoint.h"
#include "Core/Profile/Struct/PDProfileOperationResult.h"
#include "Core/Profile/Struct/PDProfileNPCSaveTrack.h"
#include "PDProfileSubsystem.generated.h"

class UPDInventoryComponent;
class UPDProfileSaveGame;
class USaveGame;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDProfileLoadComplete, bool, bSuccess, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDProfileSaveComplete, const FPDProfileSaveResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDProfileOperationComplete, const FPDProfileOperationResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDProfileNPCSaveStateChanged, const FPDServiceSaveNotification&, Notification);

/** 선택 슬롯과 로컬 프로필을 유지하며, 확정 데이터의 비동기 저장을 순서대로 처리합니다. */
UCLASS()
class PADO_API UPDProfileSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** UI 슬롯은 기존 파일과 호환되는 slot1~slot3만 사용합니다. 임의 개발 슬롯은 기존 API로 유지합니다. */
	static constexpr int32 MaxProfileSlots = 3;
	/** UI의 0~2 순번을 기존 영속 슬롯 ID로 변환하며 범위를 벗어나면 빈 문자열을 반환합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile|Slots")
	static FString GetProfileSlotId(int32 SlotIndex);

	/** 현재 Steam 로그인 계정을 조회합니다. Null OSS 개발 환경만 기존 Local·Local_N 규칙을 사용합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile|Slots")
	EPDProfileResultCode GetLocalProfileOwnerId(FString& OutOwnerId) const;

	/** 소유 계정과 파일명은 내부에서 결정합니다. Pending이면 완료 이벤트를 기다립니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile|Slots")
	FPDProfileOperationResult RequestQueryProfileSlots();
	/** 빈 슬롯의 캐시를 생성하고 최초 파일 저장까지 요청합니다. 성공은 파일 저장 완료를 의미합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile|Slots")
	FPDProfileOperationResult RequestCreateProfileSlot(int32 SlotIndex);
	/** 현재 계정의 슬롯을 비동기로 읽고 기존 미완료 출격 복구 규칙을 적용합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile|Slots")
	FPDProfileOperationResult RequestLoadProfileSlot(int32 SlotIndex);
	/** 삭제 확인창을 수락한 뒤 호출합니다. 성공 시에만 해당 선택 캐시를 비웁니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile|Slots")
	FPDProfileOperationResult RequestDeleteProfileSlot(int32 SlotIndex);
	/** 선택 캐시를 기존 저장 큐로 저장합니다. 자동 재시도의 최종 상태는 기존 저장 이벤트로 확인합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile|Slots")
	FPDProfileOperationResult RequestSaveSelectedProfile(bool bRetryOnFailure = true);

	/** Pending 접수 결과와 같은 RequestId로 한 번 통지합니다. 즉시 거절에는 완료 이벤트가 없습니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Profile|Slots")
	FPDProfileOperationComplete OnProfileOperationComplete;

	/** 예약된 재시도가 종료된 서브시스템을 다시 호출하지 않도록 정리합니다. */
	virtual void Deinitialize() override;
	/** 계정별 슬롯 이름을 만듭니다. SlotId는 영문, 숫자, 밑줄, 하이픈 1~32자입니다. */
	static bool MakeSlotName(const FString& OwnerId, const FString& SlotId, FString& OutSlotName);

	/** 기존 파일이 없는 슬롯에 새 캐시만 생성합니다. 최초 디스크 저장은 RequestSave로 명시합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile")
	bool CreateProfile(const FString& OwnerId, const FString& SlotId, FString& OutError);

	/** 기존 슬롯을 비동기로 읽습니다. 로드 실패 시 기존 캐시와 파일은 유지합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile")
	bool RequestLoadProfile(const FString& OwnerId, const FString& SlotId, FString& OutError);

	/** 서버에서 확정된 물품만 호출자가 전달합니다. 기존 인벤토리 검증 API를 재사용합니다. */
	bool CommitConfirmedItems(const FPDPersonalItemSnapshot& Snapshot, const UPDInventoryComponent* Validator, FString& OutError);
	/** 미탈출 손실은 일반 휴대품만 제거하고 스냅샷 버전·개인 창고·현재 안전주머니를 유지합니다. */
	static FPDPersonalItemSnapshot MakeFailedRaidSnapshot(const FPDPersonalItemSnapshot& CurrentSnapshot);
	/** 본인 레이드 연결 단절 시 이미 검증된 로컬 캐시의 휴대품만 제거합니다. 임의 스냅샷은 받지 않습니다. */
	bool CommitDisconnectedRaidLoss(FString& OutError);
	/** 세션 동안 선택 슬롯을 잠급니다. 맵 이동 후에도 같은 바인딩을 유지합니다. */
	bool BindSession(const FGuid& SessionId, FString& OutError);
	void ReleaseSessionBinding();
	/** 같은 서버 결과는 한 번만 반영하며, 오래된 결과와 다른 프로필 결과를 거절합니다. */
	bool CommitCheckpoint(const FPDProfileCheckpoint& Checkpoint, const UPDInventoryComponent* Validator, FString& OutError);
	/** 서버 접수를 복사하거나 같은 요청 문맥의 복원 세대만 갱신합니다. 파일 저장·프로필 값 변경은 하지 않습니다. */
	bool SynchronizeNPCReceipts(const FGuid& SessionId, const TArray<FPDServiceCheckpointReceipt>& Receipts);
	/** 선택 프로필의 최근 결과 상태입니다. 메뉴 복귀 후에도 실행 중인 저장 추적을 조회할 수 있습니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile|NPC")
	TArray<FPDServiceSaveNotification> GetNPCFileSaveStates() const;
	/** NPC의 거래 성공과 별개인 실제 파일 접수·완료 이벤트입니다. 서버 전용 NPC API를 클라이언트 UI에서 대신 호출하지 않습니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Profile|NPC")
	FPDProfileNPCSaveStateChanged OnNPCFileSaveStateChanged;

	/** 현재 캐시의 사본을 큐에 넣습니다. 종료 저장은 bRetryOnFailure로 맵 이동 이후 재시도를 허용합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile")
	int64 RequestSave(FString& OutError, bool bRetryOnFailure = false);

	/** 저장 실패 뒤에도 최신 캐시를 유지합니다. 슬롯 교체는 저장 완료 뒤에만 허용합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsDirty() const { return bHasProfile && Profile.ProfileRevision > LastSavedRevision; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsBusy() const { return bLoading || bDispatchingResults || PendingSaves.Num() > 0 || IsSaveRetryPending() || ActiveSlotOperation.RequestId > 0; }
	/** 파일 저장 중인 최신 캐시는 사용할 수 있지만 슬롯 로드 중에는 이전 캐시를 복원하지 않습니다. */
	bool IsLoadingProfile() const { return bLoading; }
	/** 메뉴의 생성·참가 직전에 현재 계정의 선택 캐시와 저장·복구 완료 여부를 검사합니다. 파일을 다시 읽지 않습니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool CanUseSelectedProfileForSession(FString& OutError) const;

	/** 파일 쓰기 사이의 자동 재시도 대기 상태를 UI에 제공합니다. 종료 차단 조건은 아닙니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsSaveRetryPending() const { return SaveRetryTicker.IsValid(); }

	/** 현재 연속 실패에 대해 이미 시작한 자동 재시도 횟수입니다. 최초 저장은 포함하지 않습니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	int32 GetSaveRetryAttempt() const { return SaveRetryAttempt; }

#if !UE_BUILD_SHIPPING
	/** 개발 시험에서 다음 파일 저장 시도들을 실패 처리합니다. 실제 저장 파일은 건드리지 않습니다. */
	void SetDebugSaveFailures(int32 Count) { DebugSaveFailuresRemaining = FMath::Clamp(Count, 0, 8); }
#endif

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool HasProfile() const { return bHasProfile; }
	FGuid GetSelectedProfileId() const { return bHasProfile ? Profile.ProfileId : FGuid(); }
	FGuid GetBoundSessionId() const { return BoundSessionId; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	FPDProfileData GetProfile() const { return Profile; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	FString GetSelectedSlotName() const { return SelectedSlotName; }

	/** 마지막으로 파일 저장에 성공한 사본의 UTC 시각입니다. 새 프로필은 기본값입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	FDateTime GetLastSavedAtUtc() const { return LastSavedAtUtc; }

	/** 마지막 슬롯 로드에서 미완료 출격을 감지해 휴대품을 제거했는지 UI가 조회합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool DidRecoverUnfinishedRaid() const { return bRecoveredUnfinishedRaid; }

	/** 서버가 승인한 레이드 시작 전 정상 이탈에서 보유 물품은 유지하고 출격 기록만 해제합니다. */
	bool CancelRaidBeforeStart(FString& OutError);

	UPROPERTY(BlueprintAssignable, Category = "PADO|Profile")
	FPDProfileLoadComplete OnLoadComplete;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Profile")
	FPDProfileSaveComplete OnSaveComplete;

private:
	/** 파일에 넣지 않는 최근 결과만 보관하며 Controller가 없어도 저장 큐와 함께 유지합니다. */
	UPROPERTY(Transient)
	TArray<FPDProfileNPCSaveTrack> NPCSaveTracks;
	bool ValidateNPCReceipts(const FGuid& SessionId, const TArray<FPDServiceCheckpointReceipt>& Receipts, int64 MaxNPCRevision) const;
	void IncludeNPCReceipts(const FPDProfileCheckpoint& Checkpoint);
	void NotifyNPCSaveQueued(int64 RequestId, const FPDProfileData& Snapshot);
	void NotifyNPCSaveCompleted(const FPDProfileSaveResult& Result);
	friend class FPDProfileSlotRoundTrip;
	friend class FPDProfileAccountRulesTest;
	friend class FPDProfilePersistenceFormatTest;
	friend class FPDMainMenuFlowTest;
	friend class FPDStationAdmissionRoundTripTest;
#if WITH_DEV_AUTOMATION_TESTS
	/** 독립 시험 계정만 주입하며 Shipping에는 존재하지 않습니다. 실제 Steam·사용자 파일을 시험하지 않습니다. */
	FString AutomationOwnerId;
	bool bAutomationFailNextDelete = false;
#endif
	FPDProfileOperationResult ActiveSlotOperation;
	FString SlotOperationOwnerId;
	FString SlotOperationFile;
	int32 QuerySlotCursor = 0;
	int64 SlotOperationSaveId = 0;
	FTSTicker::FDelegateHandle SlotOperationTicker;
	EPDProfileResultCode LastResultCode = EPDProfileResultCode::Success;
	/** 슬롯 파일 검증을 실제 로드와 읽기 전용 목록 조회가 공유합니다. */
	static EPDProfileResultCode ValidateProfileFile(const USaveGame* Loaded, const FString& ExpectedOwnerId);
	static EPDProfileResultCode ResolveAccountRules(FName Provider, bool bLoggedIn, const FString& UniqueId,
		int32 PIEInstance, FString& OutOwnerId);
	static FString DescribeResult(EPDProfileResultCode Code);
	FPDProfileOperationResult MakeSlotResult(EPDProfileOperation Operation, int32 SlotIndex, EPDProfileResultCode Code) const;
	EPDProfileResultCode ValidateSlotRequest(EPDProfileOperation Operation, int32 SlotIndex, FString& OutOwnerId) const;
	FPDProfileOperationResult BeginSlotOperation(EPDProfileOperation Operation, int32 SlotIndex, const FString& OwnerId);
	void CompleteSlotOperation(EPDProfileResultCode Code, const FString& Error = FString());
	bool IsSlotOperationAccountCurrent() const;
	bool ExecuteSlotOperation(float DeltaSeconds);
	void AdvanceSlotQuery();
	void HandleSlotQueryLoaded(const FString& SlotName, int32 UserIndex, USaveGame* Loaded,
		int64 RequestId, int32 SlotIndex);
	void ExecuteSlotDelete();
	void CompleteSlotLoad(EPDProfileResultCode Code, const FString& Error);
	void CompleteSlotSave(const FPDProfileSaveResult& Result);
	/** UI 슬롯 작업의 내부 호출을 제외한 기존 API가 같은 캐시·파일을 변경하지 않게 합니다. */
	bool IsSlotOperationBlockingLegacyRequests() const;
	bool bExecutingSlotOperation = false;
	bool bSlotSaveRetryOnFailure = false;
	/** 저장 대기 중에도 GC로 사라지지 않는 요청별 데이터 사본입니다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPDProfileSaveGame>> PendingSaves;

	TArray<int64> PendingRequestIds;

	UPROPERTY(Transient)
	FPDProfileData Profile;

	FString SelectedSlotName;
	FString SelectedOwnerId;
	int64 LastSavedRevision = 0;
	FDateTime LastSavedAtUtc;
	int64 NextRequestId = 0;
	bool bHasProfile = false;
	bool bRecoveredUnfinishedRaid = false;
	bool bLoading = false;
	bool bDispatchingResults = false;
	/** 종료 저장에서만 활성화되며 일반 체크포인트의 완료 응답 흐름은 유지합니다. */
	bool bRetryFailedSaves = false;
	bool bExecutingSaveRetry = false;
	bool bDeinitializing = false;
	int32 SaveRetryAttempt = 0;
	FTSTicker::FDelegateHandle SaveRetryTicker;
#if !UE_BUILD_SHIPPING
	int32 DebugSaveFailuresRemaining = 0;
#endif
	FGuid BoundSessionId;
	FGuid LastCheckpointId;
	int64 LastCheckpointSequence = 0;

	bool CanSelectProfile(FString& OutError, EPDProfileResultCode& OutCode, bool bAllowDirty = false) const;
	void BeginNextSave();
	/** 실패한 사본 대신 다음 시도의 최신 캐시를 기존 RequestSave 경로로 저장합니다. */
	void ScheduleSaveRetry();
	bool HandleSaveRetryTick(float DeltaSeconds);
	void CancelSaveRetry();
	void HandleSaveComplete(const FString& SlotName, int32 UserIndex, bool bSuccess);
	void HandleLoadComplete(const FString& SlotName, int32 UserIndex, USaveGame* Loaded, FString ExpectedOwnerId);
};
