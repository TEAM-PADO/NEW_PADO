#pragma once

#include "CoreMinimal.h"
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
	/** 세션 동안 선택 슬롯을 잠급니다. 맵 이동 후에도 같은 바인딩을 유지합니다. */
	bool BindSession(const FGuid& SessionId, FString& OutError);
	void ReleaseSessionBinding();
	/** 같은 서버 결과는 한 번만 반영하며, 오래된 결과와 다른 프로필 결과를 거절합니다. */
	bool CommitCheckpoint(const FPDProfileCheckpoint& Checkpoint, const UPDInventoryComponent* Validator, FString& OutError);

	/** 현재 캐시의 불변 사본을 큐에 넣습니다. 거절 시 0, 접수 시 요청 ID를 반환합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile")
	int64 RequestSave(FString& OutError);

	/** 저장 실패 뒤 최신 캐시를 RequestSave로 재시도합니다. 슬롯 교체는 저장 완료 뒤에만 허용합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsDirty() const { return bHasProfile && Profile.ProfileRevision > LastSavedRevision; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsBusy() const { return bLoading || bDispatchingResults || PendingSaves.Num() > 0; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool HasProfile() const { return bHasProfile; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	FPDProfileData GetProfile() const { return Profile; }

	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	FString GetSelectedSlotName() const { return SelectedSlotName; }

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
	bool bLoading = false;
	bool bDispatchingResults = false;
	FGuid BoundSessionId;
	FGuid LastCheckpointId;
	int64 LastCheckpointSequence = 0;

	bool CanSelectProfile(FString& OutError) const;
	void BeginNextSave();
	void HandleSaveComplete(const FString& SlotName, int32 UserIndex, bool bSuccess);
	void HandleLoadComplete(const FString& SlotName, int32 UserIndex, USaveGame* Loaded, FString ExpectedOwnerId);
};
