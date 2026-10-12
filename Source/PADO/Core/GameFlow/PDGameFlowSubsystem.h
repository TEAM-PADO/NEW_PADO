#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/GameFlow/Enum/PDGameFlowState.h"
#include "Core/GameFlow/Struct/PDPendingJoin.h"
#include "Core/Session/Struct/PDSessionSettings.h"
#include "PDGameFlowSubsystem.generated.h"

class APlayerController;
class UPDSessionSubsystem;
struct FPDSessionEntry;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowStateChanged, EPDGameFlowState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowFailed, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowPasswordRequired, const FPDPendingJoin&, PendingJoin);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameFlowPasswordRejected, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDGameFlowSessionSearchComplete, bool, bSuccess, const TArray<FPDSessionEntry>&, Sessions);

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

	/** Listen 세션을 생성한 뒤 호스트를 설정된 정거장 맵으로 이동시킵니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestCreateStationSession(const FPDSessionSettings& Settings, const FString& Password);

	/** 광고 중인 PADO 세션 목록을 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestFindSessions(const FString& ProductId, int32 MaxResults = 50);

	/** 공개방 참가를 요청합니다. 비밀번호방은 접속하지 않고 PendingJoin으로 보관합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestJoinStation(const FPDSessionEntry& Session);

	/** PendingJoin 비밀번호를 제출하고 세션 참가를 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void SubmitPendingJoinPassword(const FString& Password);

	/** 접속을 시도하지 않고 선택된 비밀번호방 PendingJoin을 제거합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void CancelPendingJoin();

	/** UI의 정거장 나가기 요청을 소유 Controller의 서버 판정으로 전달합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Game Flow")
	void RequestLeaveStation();
	/** 서버 승인 후에만 호출합니다. 실패 시 같은 승인으로 재시도할 수 있습니다. */
	void BeginApprovedPersonalBaseReturn();
	/** 맵 누락을 저장·세션 파기 이전에 검사합니다. */
	bool ValidatePersonalBaseReturn(FString& OutError) const;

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
	/** 개발 전용 콘솔 명령에서 최근 세션 검색 결과를 번호로 참가할 수 있게 반환합니다. */
	const TArray<FPDSessionEntry>& GetDebugLastFoundSessions() const { return DebugLastFoundSessions; }
#endif

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowStateChanged OnFlowStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowFailed OnFlowFailed;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowPasswordRequired OnPasswordRequired;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowPasswordRejected OnPasswordRejected;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Game Flow")
	FPDGameFlowSessionSearchComplete OnSessionSearchComplete;

private:
	friend class APDStationGameMode;

	UPROPERTY(Transient)
	TObjectPtr<UPDSessionSubsystem> SessionSubsystem;

	UPROPERTY(Transient)
	FPDPendingJoin PendingJoin;
	FString PendingJoinPassword;

	EPDGameFlowState FlowState = EPDGameFlowState::PersonalBase;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle TravelFailureHandle;
	FDelegateHandle NetworkFailureHandle;
	bool bHasPendingJoin = false;
	bool bReturningParty = false;
	bool bApprovedBaseReturn = false;
	bool bDestroyForBaseInProgress = false;
	bool bSessionDestroyedForBase = false;

#if !UE_BUILD_SHIPPING
	TArray<FPDSessionEntry> DebugLastFoundSessions;
#endif

	UFUNCTION()
	void HandleCreateSessionComplete(bool bSuccess, const FString& Error);

	UFUNCTION()
	void HandleJoinSessionComplete(bool bSuccess, const FString& ConnectString);

	UFUNCTION()
	void HandleFindSessionsComplete(bool bSuccess, const TArray<FPDSessionEntry>& Sessions);

	UFUNCTION()
	void HandleBaseReturnDestroyComplete(bool bSuccess, const FString& Error);
	void OpenPersonalBase();

	UFUNCTION()
	void HandleRaidStartApproved();

	void HandlePostLoadMap(UWorld* LoadedWorld);
	void HandleTravelFailure(UWorld* FailedWorld, ETravelFailure::Type FailureType, const FString& Error);
	void HandleNetworkFailure(UWorld* FailedWorld, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& Error);
	bool CanBeginSessionOperation() const;
	APlayerController* GetLocalPlayerController() const;
	FString GetConfiguredMapPackageName(bool bStation) const;
	void FailFlow(const FString& Error);
	void ClearPendingJoin();
	void SetFlowState(EPDGameFlowState NewState);
	void TravelHostToStation();
	void TravelClientToStation(const FString& ConnectString, const FString& Password);
	/** 왕복 이동의 중복 검사와 ServerTravel 호출을 공통 처리합니다. */
	bool TravelParty(bool bToRaid, FString& OutError);
};
