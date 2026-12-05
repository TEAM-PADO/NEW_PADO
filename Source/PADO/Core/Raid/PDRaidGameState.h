#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "Core/Raid/Struct/PDRaidMapPosition.h"
#include "Core/Raid/Struct/PDRaidParticipant.h"
#include "PDRaidGameState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDRaidStateChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDRaidParticipantsChanged);

USTRUCT()
struct FPDRaidDebriefGate
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APlayerState> Finisher;
	UPROPERTY()
	bool bReleased = false;
};

/** 엔진의 복제 MatchState를 재사용해 로딩, 진행, 이동 상태를 알립니다. */
UCLASS()
class PADO_API APDRaidGameState : public AGameState
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** UI는 현재 MatchState를 조회한 뒤 변경 알림을 구독합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Raid")
	FPDRaidStateChanged OnRaidStateChanged;

	/** 개인별 탈출·실패 상태가 복제된 뒤 UI에 알립니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Raid")
	FPDRaidParticipantsChanged OnRaidParticipantsChanged;

	/** 현재 복제된 레이드 참가자 상태를 반환합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid")
	const TArray<FPDRaidParticipant>& GetRaidParticipants() const { return RaidParticipants; }
	const FPDRaidDebriefGate& GetRaidDebriefGate() const { return RaidDebriefGate; }

	const TArray<FPDRaidMapPosition>& GetRaidMapPositions() const { return RaidMapPositions; }

	/** 플레이어의 현재 레이드 상태를 찾습니다. 명단에 없으면 null입니다. */
	const FPDRaidParticipant* FindRaidParticipant(const APlayerState* PlayerState) const;

	/** 실제 레이드 전체 종료 중이거나 본인 이탈 처리 중인지 조회합니다. 일반 관전 상태는 포함하지 않습니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid")
	bool IsPlayerExiting(const APlayerState* PlayerState) const;

	/** 호스트 이탈로 레이드 전체가 종료 중인지 복제된 상태를 제공합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid")
	bool IsRaidClosing() const { return bRaidClosing; }

	/** 전원 로딩 이후 출격 기록의 파일 저장·성공 ACK를 기다리는 단계인지 조회합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid")
	bool IsRaidStartPending() const { return bRaidStartPending; }

	/** 같은 파티의 이번 출격을 식별합니다. 세션·저장 파일 요청 ID와 다릅니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid")
	FGuid GetRaidId() const { return RaidId; }

	/**
	 * @brief 서버에서 실제 시작이 확정된 레이드 ID와 고정 인원을 조회합니다.
	 * @return 시작 전·클라이언트·종료 중 월드에서는 false이며 출력값도 비웁니다.
	 * @note 현재 참가자 수나 MatchState가 아니라 이번 출격의 최초 확정값입니다.
	 */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "PADO|Raid")
	bool TryGetRaidStartInfo(FGuid& OutRaidId, int32& OutStartingPlayerCount) const;

	/** @brief 실제 새 레이드가 시작될 때 서버에서 한 번만 발행하는 C++ 이벤트입니다. */
	DECLARE_EVENT_TwoParams(APDRaidGameState, FPDRaidStarted, const FGuid&, int32);
	/** @brief 구독 후 TryGetRaidStartInfo도 조회하여 늦은 연결을 보완합니다. */
	FPDRaidStarted& OnRaidStarted() { return RaidStarted; }

protected:
	virtual void HandleMatchIsWaitingToStart() override;
	virtual void HandleMatchHasStarted() override;
	virtual void HandleMatchHasEnded() override;
	virtual void HandleLeavingMap() override;

private:
	friend class APDRaidGameMode;
	friend class FPDRaidExtractionStateTest;
	friend class FPDRaidDepartureTest;
	friend class FPDRaidPersistenceGateTest;
	friend class FPDRaidSpectatingTest;
	friend class FPDRaidBossLifecycleTest;
	friend class FPDRaidBossClearTest;
	friend class FPDRaidEndingTest;
	friend class FPDRaidStartInfoTest;
	friend class FPDRaidResultConfirmationTest;
	friend class FPDAIKillCountTest;
	friend class FPDQuestWorldCompletionTest;
	friend class FPDMapPingServerTest;
	friend class FPDRaidAllyMarkerTest;

	void RefreshRaidMapPositions();
	void StopRaidMapPositions();
	FTimerHandle RaidMapPositionTimer;

	UPROPERTY(Replicated)
	TArray<FPDRaidMapPosition> RaidMapPositions;

	/** @brief 기존 시작 게이트를 통과한 GameMode만 최초 시작 정보를 확정합니다. */
	bool ConfirmRaidStart(const FGuid& InRaidId, int32 StartingPlayerCount);
	/** @brief 서버 전용 고정값이며 사망·탈출·이탈로 갱신하지 않습니다. */
	int32 RaidStartingPlayerCount = 0;
	/** @brief 외부에서는 구독·해제만 가능하고 발행은 GameState가 담당합니다. */
	FPDRaidStarted RaidStarted;

	/** 결과를 먼저 확정한 뒤 이탈 상태를 공개하여 늦은 탈출 요청을 거절합니다. */
	void MarkParticipantLeaving(APlayerState* PlayerState);
	/** Logout 이후 파괴될 PlayerState를 명단과 로컬 통지 캐시에서 제거합니다. */
	void RemoveRaidParticipant(APlayerState* PlayerState);
	/** 호스트가 서버 전체 종료를 승인했음을 복제합니다. */
	void BeginRaidClosing();
	/** 출격 기록 저장 대기 상태를 서버와 소유 UI에 알립니다. */
	void SetRaidStartPending(const FGuid& InRaidId, bool bPending);

	/** 서버 변경과 클라이언트 복제에 같은 로컬 통지를 사용합니다. */
	void PublishRaidState();
	/** 서버가 최종 참가자 명단을 한 번 구성합니다. */
	void InitializeRaidParticipants(const TArray<APlayerState*>& PlayerStates);
	/** 서버가 탈출 대기를 시작하고 완료 예정 시간을 기록합니다. */
	bool BeginExtraction(APlayerState* PlayerState, FName ExtractionId, float DurationSeconds, double EndServerTime);
	/** 같은 탈출구에서 대기 중인 플레이어만 취소합니다. */
	bool CancelExtraction(APlayerState* PlayerState, FName ExtractionId);
	/** 대기 중인 플레이어의 정상 탈출을 한 번만 확정합니다. 보스 클리어는 활동 중인 참가자도 바로 탈출시킵니다. */
	bool CompleteExtraction(APlayerState* PlayerState, bool bAllowActive = false);
	/** 활동 중인 플레이어의 실패를 한 번만 확정합니다. */
	bool FailParticipant(APlayerState* PlayerState);
	/** 서버 변경 또는 클라이언트 OnRep에서 GMS와 로컬 Delegate를 발행합니다. */
	void PublishRaidParticipants();
	void SetRaidDebriefFinisher(APlayerState* Finisher);
	void ReleaseRaidDebrief();

	UFUNCTION()
	void OnRep_RaidDebriefGate();

	UPROPERTY(ReplicatedUsing = OnRep_RaidDebriefGate)
	FPDRaidDebriefGate RaidDebriefGate;

	UFUNCTION()
	void OnRep_RaidParticipants();

	UPROPERTY(ReplicatedUsing = OnRep_RaidParticipants, BlueprintReadOnly, Category = "PADO|Raid", meta = (AllowPrivateAccess = "true"))
	TArray<FPDRaidParticipant> RaidParticipants;

	UPROPERTY(ReplicatedUsing = OnRep_RaidParticipants)
	bool bRaidClosing = false;

	UPROPERTY(ReplicatedUsing = OnRep_RaidParticipants)
	bool bRaidStartPending = false;
	UPROPERTY(ReplicatedUsing = OnRep_RaidParticipants)
	FGuid RaidId;

	/** 이전 로컬 상태와 비교해 일회성 GMS 메시지의 중복 발행을 막습니다. */
	TMap<TWeakObjectPtr<APlayerState>, FPDRaidParticipant> PublishedParticipants;
};
