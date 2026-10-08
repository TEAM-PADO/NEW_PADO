// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDStationPhase.h"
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

	/** 방장이고 전원이 준비했으며 정거장이 열려 있을 때만 참이다. 최종 판정은 서버가 한다. */
	bool CanStartRaid() const;
	/** 정거장이 열려 있고 응답을 기다리는 요청이 없을 때만 참이다. */
	bool CanToggleReady() const;

	/** 현재 단계와 준비 인원을 한 줄로 설명한다. */
	FText GetStatusText() const;
	/** 마지막 요청이 거절된 사유다. 비어 있으면 표시하지 않는다. */
	const FText& GetNoticeText() const { return NoticeText; }
	/** 지난 거절 사유를 지운다. 창을 새로 열 때 쓴다. */
	void ClearNotice();

	void RequestToggleReady();
	void RequestStartRaid();

	/** ST_Station String Table 문구다. */
	static FText Text(const TCHAR* Key);
	/** 네트워크 코어의 거절 사유 문장을 화면 문구로 바꾼다. 모르는 사유는 일반 안내로 바꾼다. */
	static FText ReasonText(const FString& Reason);
	/** 스냅샷 참가자를 화면용 목록으로 바꾼다. 방장이 맨 앞에 온다. */
	static TArray<FPDStationMemberView> BuildMembers(const FPDStationSnapshot& Snapshot, const APlayerState* LocalPlayerState);

protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;
	virtual void OnWorldChanged() override;

private:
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
	bool bRequestPending = false;
	FText NoticeText;
};
