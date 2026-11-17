#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "Core/Station/Struct/PDStationSnapshot.h"
#include "PDStationGameState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDStationStateChanged);

class UPDLootContainerComponent;
class UPDStashAccessComponent;

/** 서버 정거장 판정 결과를 복제하고 UI에 읽기 API를 제공합니다. */
UCLASS()
class PADO_API APDStationGameState : public AGameState
{
	GENERATED_BODY()

public:
	APDStationGameState();
	/** 캠프 공용 접근점입니다. 내용물은 각 참가자의 개인 인벤토리에만 있습니다. */
	UPDStashAccessComponent* GetInventoryStashAccess() const { return InventoryStashAccess; }
	UPDLootContainerComponent* GetStationTrash() const { return StationTrash; }
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** UI는 현재 상태를 먼저 읽은 뒤 변경 알림을 구독합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	FPDStationSnapshot GetStationSnapshot() const { return Snapshot; }

	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool AreAllPlayersReady() const;

	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool CanHostStartRaid() const;

	/**
	 * 현재 캠프 플레이 문맥에 속한 참가자인지 기존 복제 상태로 조회합니다.
	 * 준비 여부와 무관하며 출격·나가기 승인부터 false입니다. 물품·서비스 사용 허가를 대신하지 않습니다.
	 * 최초 연결·Pawn 교체 때 직접 조회하고, 이후 OnStationStateChanged에서 다시 조회합니다.
	 */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool IsPlayerInCamp(const APlayerState* Player) const;

	/** 전달용 버리기 및 줍기를 연결할 때 서버에서 호출하는 준비 상태 검사입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool CanExchangeItems(APlayerState* Player) const;

	/** 전체 Closing 또는 본인 나가기 동안 영구 데이터 변경을 막아야 합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool IsPlayerExiting(APlayerState* Player) const;

	/** 나가기 승인된 참가자를 제외한 현재 유효 인원이 모두 종료에 동의했는지 조회합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool AreAllExitVotesAgreed() const;

	/** UI용 남은 투표 시간입니다. 서버는 이 표시값이 아닌 서버 시각으로 판정합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	float GetExitVoteRemainingSeconds() const;

	/** 취소 후 재요청까지 남은 시간입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	float GetExitVoteRetryRemainingSeconds() const;

	/** 클라이언트 복제 수신과 리슨 서버 상태 변경 모두에서 알립니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Station")
	FPDStationStateChanged OnStationStateChanged;

private:
	/** 창고지기 NPC나 맵 배치 없이도 호스트와 참가자에 같은 기본 컴포넌트가 생깁니다. */
	UPROPERTY(VisibleAnywhere, Category = "PADO|Station")
	TObjectPtr<UPDStashAccessComponent> InventoryStashAccess;

	/** 파티 공용 휴지통은 이 정거장 월드에서만 유지됩니다. */
	UPROPERTY(VisibleAnywhere, Category = "PADO|Station")
	TObjectPtr<UPDLootContainerComponent> StationTrash;

	friend class APDStationGameMode;
	friend class FPDStationRegionsTest;
	friend class FPDStationExitVoteRulesTest;
	friend class FPDStationExitVoteBoundaryTest;

	UPROPERTY(ReplicatedUsing = OnRep_Snapshot)
	FPDStationSnapshot Snapshot;

	UFUNCTION()
	void OnRep_Snapshot();

	void PublishSnapshot();
};
