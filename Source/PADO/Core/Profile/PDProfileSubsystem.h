#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Profile/Struct/PDProfileData.h"
#include "Core/Profile/Struct/PDProfileSaveResult.h"
#include "Core/Profile/Struct/PDProfileCheckpoint.h"
#include "PDProfileSubsystem.generated.h"

class UPDInventoryComponent;
class UPDProfileSaveGame;
class USaveGame;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDProfileLoadComplete, bool, bSuccess, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDProfileSaveComplete, const FPDProfileSaveResult&, Result);

/** 선택 슬롯과 로컬 프로필을 유지하며, 확정 데이터의 비동기 저장을 순서대로 처리합니다. */
UCLASS()
class PADO_API UPDProfileSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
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
	/** 미탈출 손실은 휴대품만 제거하고 스냅샷 버전과 개인 창고를 유지합니다. */
	static FPDPersonalItemSnapshot MakeFailedRaidSnapshot(const FPDPersonalItemSnapshot& CurrentSnapshot);
	/** 본인 레이드 연결 단절 시 이미 검증된 로컬 캐시의 휴대품만 제거합니다. 임의 스냅샷은 받지 않습니다. */
	bool CommitDisconnectedRaidLoss(FString& OutError);
	/** 세션 동안 선택 슬롯을 잠급니다. 맵 이동 후에도 같은 바인딩을 유지합니다. */
	bool BindSession(const FGuid& SessionId, FString& OutError);
	void ReleaseSessionBinding();
	/** 같은 서버 결과는 한 번만 반영하며, 오래된 결과와 다른 프로필 결과를 거절합니다. */
	bool CommitCheckpoint(const FPDProfileCheckpoint& Checkpoint, const UPDInventoryComponent* Validator, FString& OutError);

	/** 현재 캐시의 사본을 큐에 넣습니다. 종료 저장은 bRetryOnFailure로 맵 이동 이후 재시도를 허용합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile")
	int64 RequestSave(FString& OutError, bool bRetryOnFailure = false);

	/** 저장 실패 뒤에도 최신 캐시를 유지합니다. 슬롯 교체는 저장 완료 뒤에만 허용합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsDirty() const { return bHasProfile && Profile.ProfileRevision > LastSavedRevision; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsBusy() const { return bLoading || bDispatchingResults || PendingSaves.Num() > 0 || IsSaveRetryPending(); }
	/** 파일 저장 중인 최신 캐시는 사용할 수 있지만 슬롯 로드 중에는 이전 캐시를 복원하지 않습니다. */
	bool IsLoadingProfile() const { return bLoading; }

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

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	FPDProfileData GetProfile() const { return Profile; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	FString GetSelectedSlotName() const { return SelectedSlotName; }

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
	/** 저장 대기 중에도 GC로 사라지지 않는 요청별 데이터 사본입니다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPDProfileSaveGame>> PendingSaves;

	TArray<int64> PendingRequestIds;

	UPROPERTY(Transient)
	FPDProfileData Profile;

	FString SelectedSlotName;
	FString SelectedOwnerId;
	int64 LastSavedRevision = 0;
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

	bool CanSelectProfile(FString& OutError) const;
	void BeginNextSave();
	/** 실패한 사본 대신 다음 시도의 최신 캐시를 기존 RequestSave 경로로 저장합니다. */
	void ScheduleSaveRetry();
	bool HandleSaveRetryTick(float DeltaSeconds);
	void CancelSaveRetry();
	void HandleSaveComplete(const FString& SlotName, int32 UserIndex, bool bSuccess);
	void HandleLoadComplete(const FString& SlotName, int32 UserIndex, USaveGame* Loaded, FString ExpectedOwnerId);
};
