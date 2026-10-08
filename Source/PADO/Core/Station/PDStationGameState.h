#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "Core/Station/Struct/PDStationSnapshot.h"
#include "PDStationGameState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDStationStateChanged);

/** 서버 정거장 판정 결과를 복제하고 UI에 읽기 API를 제공합니다. */
UCLASS()
class PADO_API APDStationGameState : public AGameState
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** UI는 현재 상태를 먼저 읽은 뒤 변경 알림을 구독합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	FPDStationSnapshot GetStationSnapshot() const { return Snapshot; }

	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool AreAllPlayersReady() const;

	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool CanHostStartRaid() const;

	/** 전달용 버리기 및 줍기를 연결할 때 서버에서 호출하는 준비 상태 검사입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool CanExchangeItems(APlayerState* Player) const;

	/** 클라이언트 복제 수신과 리슨 서버 상태 변경 모두에서 알립니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Station")
	FPDStationStateChanged OnStationStateChanged;

private:
	friend class APDStationGameMode;

	UPROPERTY(ReplicatedUsing = OnRep_Snapshot)
	FPDStationSnapshot Snapshot;

	UFUNCTION()
	void OnRep_Snapshot();

	void PublishSnapshot();
};
