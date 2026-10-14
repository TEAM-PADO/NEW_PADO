#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "Core/Raid/Struct/PDRaidParticipant.h"
#include "PDRaidGameState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDRaidStateChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDRaidParticipantsChanged);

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

	/** 플레이어의 현재 레이드 상태를 찾습니다. 명단에 없으면 null입니다. */
	const FPDRaidParticipant* FindRaidParticipant(const APlayerState* PlayerState) const;

protected:
	virtual void HandleMatchIsWaitingToStart() override;
	virtual void HandleMatchHasStarted() override;
	virtual void HandleLeavingMap() override;

private:
	friend class APDRaidGameMode;
	friend class FPDRaidExtractionStateTest;

	/** 서버 변경과 클라이언트 복제에 같은 로컬 통지를 사용합니다. */
	void PublishRaidState();
	/** 서버가 최종 참가자 명단을 한 번 구성합니다. */
	void InitializeRaidParticipants(const TArray<APlayerState*>& PlayerStates);
	/** 서버가 탈출 대기를 시작하고 완료 예정 시간을 기록합니다. */
	bool BeginExtraction(APlayerState* PlayerState, FName ExtractionId, float DurationSeconds, double EndServerTime);
	/** 같은 탈출구에서 대기 중인 플레이어만 취소합니다. */
	bool CancelExtraction(APlayerState* PlayerState, FName ExtractionId);
	/** 대기 중인 플레이어의 정상 탈출을 한 번만 확정합니다. */
	bool CompleteExtraction(APlayerState* PlayerState);
	/** 활동 중인 플레이어의 실패를 한 번만 확정합니다. */
	bool FailParticipant(APlayerState* PlayerState);
	/** 서버 변경 또는 클라이언트 OnRep에서 GMS와 로컬 Delegate를 발행합니다. */
	void PublishRaidParticipants();

	UFUNCTION()
	void OnRep_RaidParticipants();

	UPROPERTY(ReplicatedUsing = OnRep_RaidParticipants, BlueprintReadOnly, Category = "PADO|Raid", meta = (AllowPrivateAccess = "true"))
	TArray<FPDRaidParticipant> RaidParticipants;

	/** 이전 로컬 상태와 비교해 일회성 GMS 메시지의 중복 발행을 막습니다. */
	TMap<TWeakObjectPtr<APlayerState>, FPDRaidParticipant> PublishedParticipants;
};
