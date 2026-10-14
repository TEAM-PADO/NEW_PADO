#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "Core/Raid/Struct/PDRaidParticipant.h"
#include "PDRaidGameMode.generated.h"

class APlayerState;
class APlayerController;
class APawn;
class APDRaidExtractionPoint;
class UPDHealthComponent;
struct FPDPersonalItemSnapshot;

/** 레이드의 전원 맵 로딩과 파티 귀환을 조율하는 서버 규칙입니다. */
UCLASS()
class PADO_API APDRaidGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	APDRaidGameMode();
	virtual void Tick(float DeltaSeconds) override;

	/** 레이드와 로딩 중에는 새 연결을 허용하지 않습니다. */
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostSeamlessTravel() override;
	/** 새 PlayerState가 구성된 뒤 서버 세션 스냅샷을 복원합니다. */
	virtual void HandleSeamlessTravelPlayer(AController*& Controller) override;
	virtual bool ReadyToStartMatch_Implementation() override;

	/** 결과 확정 및 저장 연동 후 호출할 서버 전용 파티 귀환 진입점입니다. */
	bool TryReturnPartyToStation(FString& OutError);

	/** 원래 레이드 월드가 남은 이동 실패에서 재시도를 허용합니다. */
	void RestoreAfterTravelFailure();

	/** 서버 탈출구가 검증한 체류 시작 시간 정보를 결과 상태에 연결합니다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PADO|Raid|Extraction")
	bool NotifyExtractionEntered(APlayerState* PlayerState, FName ExtractionId,
		float DurationSeconds, double EndServerTime);

	/** 서버 탈출구가 미완료 체류 취소를 전달하는 진입점입니다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PADO|Raid|Extraction")
	bool NotifyExtractionExited(APlayerState* PlayerState, FName ExtractionId);

	/** 서버 탈출구가 연속 체류 완료를 전달하는 진입점입니다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PADO|Raid|Extraction")
	bool NotifyExtractionStayCompleted(APlayerState* PlayerState, FName ExtractionId);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void HandleMatchHasStarted() override;

private:
	friend class FPDRaidExtractionRulesTest;
	friend class FPDRaidResultRulesTest;
	friend class FPDRaidWipeRulesTest;

	/** 월드에 배치된 서버 탈출구의 세 Delegate를 코어 판정에 연결합니다. */
	void BindExtractionPoints();
	/** GameMode 종료 전에 연결했던 탈출구 Delegate를 정리합니다. */
	void UnbindExtractionPoints();
	/** 탈출구 시작 이벤트의 Controller/Pawn 소유 관계를 확인한 뒤 상태를 시작합니다. */
	UFUNCTION()
	void HandleExtractionStartRequested(APlayerController* PlayerController, APawn* Pawn, FName ExtractionId,
		float DurationSeconds, double EndServerTime);
	/** 미완료 탈출구 이탈을 현재 개인 상태의 취소로 연결합니다. */
	UFUNCTION()
	void HandleExtractionCancelRequested(APlayerController* PlayerController, APawn* Pawn, FName ExtractionId);
	/** 체류 완료 요청을 다음 서버 판정까지 보류하여 사망을 먼저 반영합니다. */
	UFUNCTION()
	void HandleExtractionStayCompleted(APlayerController* PlayerController, APawn* Pawn, FName ExtractionId);
	/** 시작·완료 요청의 Controller, Pawn, PlayerState가 같은 참가자인지 확인합니다. */
	APlayerState* ResolveExtractionPlayerState(APlayerController* PlayerController, const APawn* Pawn) const;
	/** 최종 로딩 참가자를 활동 상태로 등록합니다. */
	void InitializeRaidParticipants();
	/** 사망·전멸을 먼저 반영한 뒤 탈출구가 보고한 체류 완료를 확정합니다. */
	void EvaluateRaidParticipants();
	/** 정상 탈출 저장을 요청하고 플레이어를 관전 상태로 전환합니다. */
	void CompletePlayerExtraction(APlayerState* PlayerState);
	/** 모든 참가자의 개인 결과가 정해졌으면 실패 손실을 반영하고 파티 귀환을 시작합니다. */
	void FinalizeRaidIfResolved();
	/** 실패자의 휴대 물품을 제거한 뒤 기존 체크포인트 저장을 요청합니다. */
	bool ApplyFailedParticipantResult(APlayerState* PlayerState, FString& OutError);
	/** 플레이어 몸을 레이드 결과에 맞춰 남기거나 숨기고 관전 상태로 전환합니다. */
	void EnterSpectating(APlayerState* PlayerState, bool bHidePawn);
	/** 현재 몸의 서버 생명 상태에서 사망 여부를 확인합니다. */
	static bool IsParticipantDead(const APlayerState* PlayerState);
	/** 기존 Pawn의 생명 컴포넌트만 조회하며 플레이어 전투 상태를 직접 변경하지 않습니다. */
	static const UPDHealthComponent* GetParticipantHealth(const APlayerState* PlayerState);
	/** 미탈출 참가자가 모두 기절·사망했고 활동 가능한 참가자가 없으면 전멸입니다. */
	static bool IsRemainingPartyWiped(const TArray<FPDRaidParticipant>& Participants);
	/** 탈출구 완료 요청과 현재 상태가 일치하며 살아 있을 때만 확정하는 순수 판정입니다. */
	static bool CanApplyStayCompletion(const FPDRaidParticipant& Participant, FName ExtractionId, bool bDead);
	/** 활동 중이거나 탈출 대기 중인 참가자가 남았는지 확인합니다. */
	static bool HasUnresolvedParticipant(const TArray<FPDRaidParticipant>& Participants);
	/** 미탈출 손실 규칙에 따라 휴대품만 비우고 개인 창고는 보존합니다. */
	static FPDPersonalItemSnapshot MakeFailedRaidSnapshot(const FPDPersonalItemSnapshot& CurrentSnapshot);
	/** Seamless Travel에서 관전자 전용 표시가 정거장까지 이어지지 않게 합니다. */
	void ClearRaidSpectatorFlags();

	/** PostSeamlessTravel 전체 순회가 끝나기 전의 일시적인 0명 집계를 제외합니다. */
	bool bSeamlessPlayersInitialized = false;
	bool bReturnRequested = false;
	/** 전원 결과와 실패 손실을 같은 레이드에서 두 번 반영하지 않게 합니다. */
	bool bRaidResultFinalized = false;
	/** 결과는 유지한 채 실패한 귀환만 재시도할 수 있는 다음 서버 시각입니다. */
	double NextReturnRetryServerTime = 0.0;
	/** 다음 Tick에서 사망 판정 후 처리할 플레이어별 탈출구 완료 요청입니다. */
	TMap<TWeakObjectPtr<APlayerState>, FName> PendingExtractionCompletions;
	/** 종료 시 Delegate를 해제할 수 있도록 현재 연결된 탈출구를 보관합니다. */
	TArray<TWeakObjectPtr<APDRaidExtractionPoint>> BoundExtractionPoints;
};
