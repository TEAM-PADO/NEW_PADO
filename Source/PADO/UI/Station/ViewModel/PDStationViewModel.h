// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDStationPhase.h"
#include "Core/Station/Enum/PDStationExitVoteResponse.h"
#include "Core/Station/Enum/PDStationExitVoteState.h"
#include "Core/GameFlow/Enum/PDGameFlowState.h"
#include "Core/Session/Struct/PDSessionOperationResult.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/Station/PDStationSelectionTypes.h"
#include "Core/Station/Struct/PDStationRegionState.h"
#include "PDStationViewModel.generated.h"

class APDPlayerController;
class APDStationGameState;
class APlayerState;
struct FPDStationSnapshot;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDStationSelectionRequested, const FPDStationSelectionRequest&, Request);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDStationNativeSelectionRequested, const FPDStationSelectionRequest&);

/** 정거장 화면에 보여 줄 참가자 한 명의 상태다. */
USTRUCT(BlueprintType)
struct FPDStationMemberView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> PlayerState = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bHost = false;

	/** 이 화면을 보고 있는 로컬 플레이어인지 여부다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bLocal = false;

	/** 현재 종료 투표에 대한 응답이다. 투표를 새로 시작하면 서버가 대기로 되돌린다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	EPDStationExitVoteResponse ExitVoteResponse = EPDStationExitVoteResponse::Pending;

	/** 개인 거점으로 나가는 중인지다. 나가는 참가자는 종료 투표 대상에서 빠진다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bLeaving = false;
};

/**
 * 정거장 준비 화면(S03), 출격 진행 표시(S04 정거장 쪽), 세션 종료 투표(S20)의 뷰모델이다.
 * 네트워크 코어의 APDStationGameState 스냅샷을 읽고 변경 알림을 구독한다.
 * 준비·출격·종료 투표는 APDPlayerController의 요청 함수로만 보내며 결과는 서버 통지를 따른다.
 */
UCLASS()
class PADO_API UPDStationViewModel : public UPDViewModelBase
{
	GENERATED_BODY()

public:
	/** 정거장 상태, 요청 결과, 연결 상태가 바뀌면 알린다. 위젯은 이 알림에서 다시 그린다. */
	FSimpleMulticastDelegate OnStationViewChanged;
	/** 코어 어댑터는 요청을 기존 서버 API로 전달하고 결과/스냅샷을 아래 함수로 되돌린다. */
	UPROPERTY(BlueprintAssignable) FPDStationSelectionRequested OnSelectionRequested;
	FPDStationNativeSelectionRequested OnNativeSelectionRequested;
	UFUNCTION(BlueprintCallable) bool ApplySelectionSnapshot(UWorld* SourceWorld, const FPDStationSelectionSnapshot& Snapshot);
	UFUNCTION(BlueprintCallable) bool CompleteSelectionRequest(FGuid RequestId, bool bSuccess, FText Reason);
	UFUNCTION(BlueprintCallable) bool RequestSelection(EPDStationSelectionKind Kind, FName OptionId);
	bool CanSelectCharacter() const;
	bool CanSelectRegion() const;
	bool IsSelectionPending() const { return PendingSelectionId.IsValid(); }
	int64 GetSelectionRevision() const { return SelectionRevision; }
	const FPDStationSelectionSnapshot& GetSelectionSnapshot() const { return Selection; }
	const TArray<FPDStationRegionOption>& GetRegions() const { return Regions; }
	const FPDStationRegionOption* GetSelectedRegion() const;
	bool CanReviewLoadout() const;
	FName GetSelectedRegionId() const { return SelectedRegionId; }
	int64 GetRegionRevision() const { return RegionRevision; }
	static FText RegionAccessText(const FPDRegionAccessResult& Result, bool bContentAvailable);
	FName GetCharacterId(const APlayerState* Player) const;

	bool IsInStation() const { return bInStation; }
	EPDStationPhase GetPhase() const { return Phase; }
	const TArray<FPDStationMemberView>& GetMembers() const { return Members; }
	int32 GetReadyCount() const;
	bool IsLocalReady() const { return bLocalReady; }
	bool IsLocalHost() const { return bLocalHost; }
	bool AreAllReady() const;
	bool IsRequestPending() const { return bRequestPending; }
	bool IsLocalLeaving() const { return bLocalLeaving; }

	/** 종료 투표 상태다. 끝난 투표는 다음 투표 전까지 마지막 결과(부결·만료 등)로 남는다. */
	EPDStationExitVoteState GetExitVoteState() const { return ExitVoteState; }
	const FGuid& GetExitVoteId() const { return ExitVoteId; }
	bool IsExitVoteActive() const { return bInStation && ExitVoteState == EPDStationExitVoteState::Voting; }
	EPDStationExitVoteResponse GetLocalExitVoteResponse() const { return LocalExitVoteResponse; }
	/** 투표 마감까지 남은 초다. 표시용이며 판정은 서버 시각으로 한다. */
	float GetExitVoteRemainingSeconds() const;
	/** 취소·부결·만료 뒤 방장이 다시 투표를 시작할 수 있을 때까지 남은 초다. */
	float GetExitVoteRetrySeconds() const;
	/** 나가는 중이 아닌 참가자 가운데 동의한 수와 전체 수다. */
	int32 GetExitVoteAgreeCount() const;
	int32 GetExitVoteVoterCount() const;

	/** 방장이고 정거장이 열려 있으며 진행 중인 투표와 재요청 대기가 없을 때만 참이다. 최종 판정은 서버가 한다. */
	bool CanStartExitVote() const;
	/** 방장이 아닌 참가자가 진행 중인 투표에 응답할 수 있을 때 참이다. 동의 뒤 반대로 바꾸면 즉시 부결된다. */
	bool CanRespondExitVote() const;
	/** 방장이 진행 중인 투표를 취소할 수 있을 때 참이다. */
	bool CanCancelExitVote() const;

	/** 방장이고 전원이 준비했으며 정거장이 열려 있을 때만 참이다. 최종 판정은 서버가 한다. */
	bool CanStartRaid() const;
	/** 정거장이 열려 있고 응답을 기다리는 요청이 없을 때만 참이다. */
	bool CanToggleReady() const;
	/** 일반 참가자는 정거장이 열려 있으면 바로 나갈 수 있다. 방장의 나가기는 종료 투표 시작이다. 최종 판정은 서버가 한다. */
	bool CanLeaveStation() const;

	/** 현재 단계와 준비 인원을 한 줄로 설명한다. 투표 중이면 투표 안내가 먼저다. */
	FText GetStatusText() const;
	/** 종료 투표 화면(S20)의 안내 문장이다. 남은 시간이 들어 있어 화면이 주기적으로 다시 읽는다. */
	FText GetExitVoteStatusText() const;
	/** 마지막 요청이 거절된 사유다. 비어 있으면 표시하지 않는다. */
	const FText& GetNoticeText() const { return NoticeText; }
	/** 지난 거절 사유를 지운다. 창을 새로 열 때 쓴다. */
	void ClearNotice();

	void RequestToggleReady();
	void RequestStartRaid();
	/** 방장의 명시적인 출격 의도다. 기존 준비 요청 후 전원 준비가 확인되면 기존 출격 요청을 한 번 보낸다. */
	void RequestHostDeparture();
	bool CanRequestHostDeparture() const;
	bool IsDepartureWaiting() const { return bDepartureWaiting; }
	/** 정거장 나가기를 요청한다. 방장은 종료 투표 시작이다. 보냈으면 참이다. 거절되면 Esc 메뉴에 실패를 알린다. */
	bool RequestLeaveStation();
	/** 방장의 종료 투표 시작이다. RequestLeaveStation과 같은 서버 요청을 보낸다. */
	bool RequestStartExitVote();
	void RequestRespondExitVote(bool bAgree);
	void RequestCancelExitVote();

	/** ST_Station String Table 문구다. */
	static FText Text(const TCHAR* Key);
	/** 네트워크 코어의 거절 사유 문장을 화면 문구로 바꾼다. 모르는 사유는 일반 안내로 바꾼다. 종료 저장 실패(ExitSave)는 따로 안내한다. */
	static FText ReasonText(const FString& Reason, FName Request = NAME_None);
	static FText LeaveFailureText(EPDSessionResultCode Code);
	/** 스냅샷 참가자를 화면용 목록으로 바꾼다. 방장이 맨 앞에 온다. */
	static TArray<FPDStationMemberView> BuildMembers(const FPDStationSnapshot& Snapshot, const APlayerState* LocalPlayerState);

protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;
	virtual void OnWorldChanged() override;

private:
	friend class FPDStationFlowFailureTest;
	friend class FPDStationExitVoteTest;
	friend class FPDStationPrepTest;
	friend class FPDStationRegionUITest;
	UPROPERTY(Transient) TArray<FPDStationRegionOption> Regions;
	UPROPERTY(Transient) TArray<FPDStationRegionState> LastRegions;
	FName SelectedRegionId;
	FName PendingRegionId;
	int64 RegionRevision = 0;
	void RefreshRegions(const FPDStationSnapshot& Snapshot);
	bool RequestRegion(FName RegionId);
	UFUNCTION() void HandleRegionResult(const FPDRegionAccessResult& Result);
	UPROPERTY(Transient) FPDStationSelectionSnapshot Selection;
	FGuid PendingSelectionId;
	int64 SelectionRevision = -1;
	FTimerHandle SelectionTimeout;
	void ResetSelection();
	void HandleSelectionTimeout();
	UFUNCTION()
	void HandleFlowStateChanged(EPDGameFlowState NewState);
	UFUNCTION()
	void HandleFlowFailureDetailed(const FPDSessionOperationResult& Result);
	TWeakObjectPtr<class UPDGameFlowSubsystem> BoundFlow;
	/** 일반 참가자가 개인 나가기를 보낸 뒤 이동이 끝나기 전까지 참이다. 방장의 투표 시작은 해당하지 않는다. */
	bool bExitRequested = false;
	EPDGameFlowState FlowState = EPDGameFlowState::MainMenu;
	/** 복제가 늦을 수 있어 정거장 GameState가 보일 때까지 잠시 다시 찾는다. */
	void BindToWorld();
	void Unbind();
	void Refresh();
	void RefreshDeparture();
	void AdvanceDeparture();
	void ResetDeparture();
	void HandleDepartureReadyTimeout();
	bool bDepartureWaiting = false;
	bool bDepartureReadyConfirmed = false;
	bool bDepartureStartPending = false;
	FName DepartureRegionId;
	TArray<TWeakObjectPtr<APlayerState>> DeparturePlayers;
	FTimerHandle DepartureAdvanceHandle;
	FTimerHandle DepartureReadyTimeout;

	UFUNCTION()
	void HandleStationStateChanged();

	UFUNCTION()
	void HandleRequestResult(FName Request, bool bSuccess, const FString& Reason);

	TWeakObjectPtr<APDStationGameState> StationState;
	TWeakObjectPtr<APDPlayerController> BoundController;
	FTimerHandle RetryHandle;
	int32 RetryCount = 0;

	bool bInStation = false;
	EPDStationPhase Phase = EPDStationPhase::StationOpen;
	TArray<FPDStationMemberView> Members;
	bool bLocalReady = false;
	bool bLocalHost = false;
	bool bLocalLeaving = false;
	FGuid ExitVoteId;
	EPDStationExitVoteState ExitVoteState = EPDStationExitVoteState::Idle;
	EPDStationExitVoteResponse LocalExitVoteResponse = EPDStationExitVoteResponse::Pending;
	bool bRequestPending = false;
	FText NoticeText;
};
