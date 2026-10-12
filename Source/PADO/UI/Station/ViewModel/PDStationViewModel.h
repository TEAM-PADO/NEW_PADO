// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDStationPhase.h"
#include "Core/GameFlow/Enum/PDGameFlowState.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "PDStationViewModel.generated.h"

class APDPlayerController;
class APDStationGameState;
class APlayerState;
struct FPDStationSnapshot;

/** 정거장 화면에 보여 줄 참가자 한 명의 상태다. */
USTRUCT(BlueprintType)
struct FPDStationMemberView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	FText Name;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bHost = false;

	/** 이 화면을 보고 있는 로컬 플레이어인지 여부다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bLocal = false;

	/** 정거장 교환을 마쳤다고 확인했는지다. 방장은 전원이 확인해야 정거장을 닫을 수 있다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bExchangeComplete = false;

	/** 저장 후 개인 거점으로 나가는 중인지다. */
	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bLeaving = false;
};

/**
 * 정거장 준비 화면(S03)과 출격 진행 표시(S04 정거장 쪽)의 뷰모델이다.
 * 네트워크 코어의 APDStationGameState 스냅샷을 읽고 변경 알림을 구독한다.
 * 준비·출격은 APDPlayerController의 요청 함수로만 보내며 결과는 서버 통지를 따른다.
 */
UCLASS()
class PADO_API UPDStationViewModel : public UPDViewModelBase
{
	GENERATED_BODY()

public:
	/** 정거장 상태, 요청 결과, 연결 상태가 바뀌면 알린다. 위젯은 이 알림에서 다시 그린다. */
	FSimpleMulticastDelegate OnStationViewChanged;

	bool IsInStation() const { return bInStation; }
	EPDStationPhase GetPhase() const { return Phase; }
	const TArray<FPDStationMemberView>& GetMembers() const { return Members; }
	int32 GetReadyCount() const;
	bool IsLocalReady() const { return bLocalReady; }
	bool IsLocalHost() const { return bLocalHost; }
	bool AreAllReady() const;
	bool IsRequestPending() const { return bRequestPending; }

	bool IsLocalExchangeComplete() const { return bLocalExchangeComplete; }
	bool IsLocalLeaving() const { return bLocalLeaving; }
	bool IsPostRaidExchange() const { return bPostRaidExchange; }
	FText GetSettlementStatusText() const;
	bool CanFinishSession() const { return bPostRaidExchange && bLocalHost && CanLeaveStation(); }
	/** 나가는 중이 아닌 참가자가 모두 교환 완료를 확인했는지다. */
	bool AreAllExchangesComplete() const;

	/** 방장이고 전원이 준비했으며 정거장이 열려 있을 때만 참이다. 최종 판정은 서버가 한다. */
	bool CanStartRaid() const;
	/** 정거장이 열려 있고 응답을 기다리는 요청이 없을 때만 참이다. */
	bool CanToggleReady() const;
	/** 레이드 귀환 후 정거장이 열려 있고 아직 교환 완료를 확인하지 않았을 때만 참이다. 확인은 취소할 수 없다. */
	bool CanConfirmExchange() const;
	/** 정거장이 열려 있고 나가는 중이 아닐 때 참이다. 방장은 전원이 교환 완료를 확인해야 한다. 최종 판정은 서버가 한다. */
	bool CanLeaveStation() const;

	/** 현재 단계와 준비 인원을 한 줄로 설명한다. */
	FText GetStatusText() const;
	/** 마지막 요청이 거절된 사유다. 비어 있으면 표시하지 않는다. */
	const FText& GetNoticeText() const { return NoticeText; }
	/** 지난 거절 사유를 지운다. 창을 새로 열 때 쓴다. */
	void ClearNotice();

	void RequestToggleReady();
	void RequestStartRaid();
	void RequestConfirmExchange();
	/** 정거장 나가기를 요청한다. 보냈으면 참이다. 거절되면 Esc 메뉴에 실패를 알린다. */
	bool RequestLeaveStation();

	/** ST_Station String Table 문구다. */
	static FText Text(const TCHAR* Key);
	/** 네트워크 코어의 거절 사유 문장을 화면 문구로 바꾼다. 모르는 사유는 일반 안내로 바꾼다. 종료 저장 실패(ExitSave)는 따로 안내한다. */
	static FText ReasonText(const FString& Reason, FName Request = NAME_None);
	/** 스냅샷 참가자를 화면용 목록으로 바꾼다. 방장이 맨 앞에 온다. */
	static TArray<FPDStationMemberView> BuildMembers(const FPDStationSnapshot& Snapshot, const APlayerState* LocalPlayerState);

protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;
	virtual void OnWorldChanged() override;

private:
	friend class FPDStationSettlementTest;
	UFUNCTION()
	void HandleFlowStateChanged(EPDGameFlowState NewState);
	UFUNCTION()
	void HandleFlowFailed(const FString& Error);
	TWeakObjectPtr<class UPDGameFlowSubsystem> BoundFlow;
	bool bVisitedRaid = false;
	bool bPostRaidExchange = false;
	bool bExitRequested = false;
	EPDGameFlowState FlowState = EPDGameFlowState::PersonalBase;
	/** 복제가 늦을 수 있어 정거장 GameState가 보일 때까지 잠시 다시 찾는다. */
	void BindToWorld();
	void Unbind();
	void Refresh();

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
	bool bLocalExchangeComplete = false;
	bool bLocalLeaving = false;
	/** 나가기 승인 뒤 마지막 저장이 실패해 다시 나가기를 눌러야 하는 상태다. */
	bool bExitSaveFailed = false;
	bool bRequestPending = false;
	FText NoticeText;
};
