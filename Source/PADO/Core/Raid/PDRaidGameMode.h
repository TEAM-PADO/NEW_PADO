#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "Core/Raid/Struct/PDRaidParticipant.h"
#include "Core/Raid/Struct/PDRaidResultPresentation.h"
#include "Core/Profile/Struct/PDProfileCheckpoint.h"
#include "PDRaidGameMode.generated.h"

class APlayerState;
class APlayerController;
class APawn;
class APDRaidExtractionPoint;
class APDBossCharacterBase;
class UPDHealthComponent;
class UPDInventoryComponent;
class UPDLootPlacementComponent;
struct FPDPersonalItemSnapshot;

/** 레이드의 전원 맵 로딩과 파티 귀환을 조율하는 서버 규칙입니다. */
UCLASS()
class PADO_API APDRaidGameMode : public AGameMode
{
	GENERATED_BODY()
	friend class FPDServiceProgressTest;
	friend class FPDQuestWorldCompletionTest;
	friend class FPDRaidAllyMarkerTest;

public:
	APDRaidGameMode();
	FName GetQuestRegionId() const { return RaidRegionId; }
	virtual void Tick(float DeltaSeconds) override;

	/** 레이드와 로딩 중에는 새 연결을 허용하지 않습니다. */
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostSeamlessTravel() override;
	/** 새 PlayerState가 구성된 뒤 서버 세션 스냅샷을 복원합니다. */
	virtual void HandleSeamlessTravelPlayer(AController*& Controller) override;
	virtual bool ReadyToStartMatch_Implementation() override;
	/** Blueprint나 개발 코드의 직접 StartMatch도 출격 기록 저장 게이트를 우회하지 못하게 합니다. */
	virtual void StartMatch() override;
	/** 소유 Controller의 준비 응답을 현재 월드·세대·대기 명단과 대조하며 중복·오래된 응답을 무시합니다. */
	void NotifyRegionAssetsPrepared(class APDPlayerController* Controller, FGuid PreparationId, bool bSuccess, const FString& Error);
	/** 이번 출격 기록과 결과를 같은 식별자로 연결합니다. */
	FGuid GetRaidId() const { return RaidId; }
	/** 시체로 옮기기 직전 물품을 개인 결과 표시용으로 기록합니다. */
	void RememberInventoryBeforeCorpseLoot(const UPDInventoryComponent& Inventory);
	/** 개발용 귀환도 미탈출자를 실패 확정하여 영속 기록을 우회하지 않습니다. */
	bool TryEndRaidWithFailure(FString& OutError);
	/** 본인 나가기는 개인 결과를, 호스트 나가기는 전원 결과를 확정합니다. 저장 완료는 기다리지 않습니다. */
	bool TryLeaveRaid(APlayerController* Requester, FString& OutError);
	/** Controller의 Super::Destroyed 전에 호출하여 Pawn의 자동 바닥 드롭을 막습니다. */
	void NotifyControllerDisconnecting(APlayerController* Controller);
	virtual void Logout(AController* Exiting) override;
	/** 엔진의 다음·이전 관전 요청도 현재 레이드에서 활동 중인 동료만 선택하게 합니다. */
	virtual bool CanSpectate_Implementation(APlayerController* Viewer, APlayerState* ViewTarget) override;
	APawn* GetSpectatingBody(APlayerState* PlayerState) const;

	/** 결과 확정 및 저장 연동 후 호출할 서버 전용 파티 귀환 진입점입니다. */
	bool TryReturnPartyToStation(FString& OutError);
	/** 현재 레이드의 확정 결과만 본인 Controller로 확인합니다. 동료가 남으면 관전을 유지합니다. */
	void AcknowledgeRaidResult(class APDPlayerController* Controller, const FGuid& ResultRaidId);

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

	/**
	 * 레이드 종료 보스(bEndsRaidOnDeath) 처치 뒤 한 번 호출되는 컷신 훅입니다.
	 * 기본 구현은 컷신 없이 바로 CompleteRaidBossClear를 호출합니다. 컷신을 넣을 때는 이 함수를 재정의해
	 * 재생을 시작하고, 재생이 끝나면 CompleteRaidBossClear를 호출하십시오.
	 */
	UFUNCTION(BlueprintNativeEvent, BlueprintAuthorityOnly, Category = "PADO|Raid|Boss")
	void BeginRaidBossClear(APDBossCharacterBase* Boss);

	/** 보스 클리어를 확정합니다. 살아 있는 미확정 참가자 전원을 정상 탈출로 처리하고 기존 결과·귀환 흐름을 탑니다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PADO|Raid|Boss")
	bool CompleteRaidBossClear();

	/** 보스 처치로 클리어 흐름(컷신 대기 포함)이 시작되었는지 확인합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid|Boss")
	bool IsRaidBossClearStarted() const { return bRaidBossClearStarted; }

	/** 엔딩 화면을 끝낸(또는 건너뛴) 플레이어를 기록합니다. 전원이 끝나거나 제한 시간이 지나면 메인 메뉴 복귀를 시작합니다. */
	void NotifyRaidEndingFinished(class APDPlayerController* Controller, const FGuid& EndingRaidId);

	/** 최종 보스 클리어 뒤 엔딩(영상 → 크레딧)이 시작되었는지 확인합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid|Boss")
	bool IsRaidEndingStarted() const { return bRaidEndingStarted; }

	/**
	 * 이 보스의 처치가 게임 엔딩으로 이어지는지 서버에서 확인합니다. 체력이 0이 되는 순간 사망 연출(모션·래그돌)을
	 * 건너뛸지 정할 때 씁니다. 결정이 이미 내려졌으면 그 결정을, 아니면 지금 조건으로 계산한 값을 돌려줍니다.
	 */
	bool WillPlayRaidEndingForBoss(const APDBossCharacterBase* Boss) const;

	/** 최종 보스 체력이 0이 된 같은 프레임에 호출합니다. 엔딩 사용을 확정하고 파티 전원에게 엔딩 재생을 바로 지시합니다. */
	void HandleRaidBossLethal(APDBossCharacterBase* Boss);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void HandleMatchHasStarted() override;
	/** 프로토타입은 재참가를 지원하지 않으므로 이탈 PlayerState의 재접속 사본을 만들지 않습니다. */
	virtual void AddInactivePlayer(APlayerState* PlayerState, APlayerController* PC) override;

private:
	/** @brief 실제 레이드 시작 시 서버 전용 상자 배치를 조율합니다. */
	UPROPERTY(VisibleAnywhere, Category = "PADO|Raid")
	TObjectPtr<UPDLootPlacementComponent> LootPlacement;

	friend class FPDRegionLoadingGateTest;
	/** 서버와 현재 참가자 전원의 필수 자원 준비가 끝나기 전 출격 기록을 생성하지 않습니다. */
	bool EnsureRegionAssetsReady();
	/** 로딩 콜백·시작 판정 안에서 이탈시키지 않고 다음 서버 Tick에 기존 이탈 흐름으로 처리합니다. */
	void AdvanceRegionPreparationFailures();
	/** 실패한 원격 참가자는 본인만, 호스트 또는 서버 실패는 전체 종료 대상으로 등록합니다. */
	void QueueRegionPreparationFailure(class APDPlayerController* Controller, const FString& Error, bool bTimedOut);
	FGuid RegionPreparationId;
	FGuid ServerRegionAssetRequestId;
	FName PreparingRegionId;
	double RegionPreparationStartedAt = 0.0;
	/** @brief 매 프레임 같은 완료 로그를 만들지 않으며 로딩 게이트 시간과 저장 대기를 구분합니다. */
	bool bRegionPreparationMeasured = false;
	/** @brief 검증된 빈 목록은 월드 수명 동안 로더·준비 RPC·응답 타이머 없이 통과합니다. */
	bool bRegionAssetsNotRequired = false;
	TMap<TWeakObjectPtr<class APDPlayerController>, bool> RegionPreparedPlayers;
	TMap<TWeakObjectPtr<class APDPlayerController>, FString> RegionPreparationFailures;
	TSet<TWeakObjectPtr<class APDPlayerController>> RegionPreparationTimeouts;
	bool bRegionPreparationServerFailed = false;
	friend class FPDRaidExtractionRulesTest;
	friend class FPDRaidResultRulesTest;
	friend class FPDRaidWipeRulesTest;
	friend class FPDRaidDepartureTest;
	friend class FPDRaidPersistenceGateTest;
	friend class FPDRaidCorpseResultTest;
	friend class FPDRaidSpectatingTest;
	friend class FPDRaidBossLifecycleTest;
	friend class FPDRaidStartInfoTest;
	friend class FPDRaidResultConfirmationTest;
	/** 실제 시작 참가자 수로 배치된 보스를 한 번 초기화하고 종료할 인스턴스를 보관합니다. */
	void InitializeRaidBosses();
	/** 전원 결과 확정과 호스트 전체 종료가 동일한 보스 정리 경로를 사용합니다. */
	void EndRaidBosses();
	/** 모든 로딩 참가자의 출격 기록 저장 성공을 확인한 뒤에만 매치를 시작합니다. */
	bool EnsureRaidStartSaved();
	/** 결과 판정·손실을 정상 요청과 실제 연결 종료가 공유하고, 연결 종료 결과 사본도 한 번만 만듭니다. */
	void PrepareDepartingPlayer(APlayerController* Controller, EPDRaidResultEndReason EndReason = EPDRaidResultEndReason::ConnectionClosed);
	/** 스냅샷 생성 후 현재 몸과 관전자의 이전 몸을 제거합니다. */
	void RemoveDepartingBody(APlayerController* Controller);
	/** 서버 검증 스냅샷으로 기존 최종 저장 RPC에 전달할 결과를 생성합니다. */
	void QueueRaidExit(APlayerController* Controller);
	/** 정상 호스트 요청과 호스트 Controller 단절이 전체 종료 준비를 공유합니다. */
	void BeginHostRaidExit(APlayerController* Host, bool bIncludeHost);
	/** 원격 참가자에게 먼저 복귀를 알리고 실제 Logout 뒤 호스트가 복귀합니다. */
	void AdvanceRaidExits();
	/** 손에 든 물품을 먼저 제거하여 Pawn EndPlay가 바닥 드롭을 만들지 않게 합니다. */
	static void DestroyDepartingPawn(APawn* Pawn);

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
	/** 정상 탈출 저장을 요청하고 플레이어를 관전 상태로 전환합니다. 보스 클리어는 탈출구 대기 없이 활동 중인 참가자도 확정합니다. */
	void CompletePlayerExtraction(APlayerState* PlayerState, bool bRaidBossClear = false);
	/** 레이드 종료 보스의 사망을 받아 다음 Tick에 클리어 흐름을 시작합니다. 같은 Broadcast의 퀘스트 처치 기록이 먼저 끝나게 합니다. */
	UFUNCTION()
	void HandleRaidBossDied(APDBossCharacterBase* Boss);
	void StartRaidBossClear();
	/** 진행 중인 레이드에서만 보스 클리어를 시작·확정합니다. */
	bool CanRunRaidBossClear() const;
	/** 모든 참가자의 개인 결과가 정해졌으면 실패 손실을 반영하고 파티 귀환을 시작합니다. */
	void FinalizeRaidIfResolved();
	/** 실패자의 휴대 물품을 제거한 뒤 기존 체크포인트 저장을 요청합니다. */
	bool ApplyFailedParticipantResult(APlayerState* PlayerState, FString& OutError);
	/** 확정된 스냅샷만 UI용 읽기 자료로 복사해 소유 클라이언트에 전달합니다. */
	void PublishRaidResultPresentation(APlayerState* PlayerState, bool bExtracted, EPDRaidResultEndReason EndReason,
		const FPDPersonalItemSnapshot& BeforeResolutionItems);
	bool BuildRaidResultPresentation(APlayerState* PlayerState, bool bExtracted, EPDRaidResultEndReason EndReason,
		const FPDPersonalItemSnapshot& Before, const FPDPersonalItemSnapshot& Final, struct FPDRaidResultPresentation& Result) const;
	/** 플레이어 몸을 레이드 결과에 맞춰 남기거나 숨기고 관전 상태로 전환합니다. */
	void EnterSpectating(APlayerState* PlayerState, bool bHidePawn, bool bPlayExtractionCinematic = false);
	/** 숨긴 탈출 몸의 숨김·정지가 클라이언트에 복제된 뒤 충돌을 끄기까지의 시간(초)입니다. */
	static constexpr float ExtractedBodyCollisionDelay = 1.f;
	bool AreRaidResultsAcknowledged() const;
	/** 기존 대상을 유지하고 사망·탈출·이탈로 무효가 된 경우에만 다음 동료를 선택합니다. */
	void RefreshRaidSpectatingTargets();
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
	/** Seamless Travel에서 관전자 전용 표시가 정거장까지 이어지지 않게 합니다. */
	void ClearRaidSpectatorFlags();

	/** PostSeamlessTravel 전체 순회가 끝나기 전의 일시적인 0명 집계를 제외합니다. */
	bool bSeamlessPlayersInitialized = false;
	/** Super의 참가자 교체 도중 호출되는 시작 판정은 NPC/물품 복원이 끝날 때까지 보류합니다. */
	bool bInitializingSeamlessPlayer = false;
	FGuid RaidId;
	/** 실제 출격이 시작된 뒤의 지역·서버 시각입니다. 결과 화면용이며 맵 설정·저장 상태의 원본은 아닙니다. */
	FName RaidRegionId;
	double RaidStartedServerTime = 0.0;
	/** 최초 저장 요청만 발행하며 실패·무응답 결과는 기존 Retry 요청으로 다시 전송합니다. */
	bool bRaidStartSaveRequested = false;
	bool bReturnRequested = false;
	/** 전원 결과와 실패 손실을 같은 레이드에서 두 번 반영하지 않게 합니다. */
	bool bRaidResultFinalized = false;
	/** 시작 정보는 GameState가 보관하고 보스 호출 중복 여부만 따로 관리합니다. */
	bool bRaidBossesInitialized = false;
	/** 초기화 실패 보스도 종료 대상에 포함하며 파괴된 인스턴스는 건너뜁니다. */
	TArray<TWeakObjectPtr<APDBossCharacterBase>> RaidBosses;
	/** 결과 확정 뒤 귀환 실패가 매치를 재개해도 보스를 다시 시작하지 않습니다. */
	bool bRaidBossesEnded = false;
	/** 레이드 종료 보스 처치는 한 번만 클리어 흐름을 시작·확정합니다. */
	bool bRaidBossClearStarted = false;
	bool bRaidBossClearCompleted = false;
	TWeakObjectPtr<APDBossCharacterBase> RaidClearBoss;
	FTimerHandle RaidBossClearTimer;

	friend class FPDRaidEndingTest;
	/** 최종 보스 클리어이고 엔딩 설정이 켜져 있으면 정거장 귀환 대신 엔딩 → 메인 메뉴로 갑니다. */
	bool ShouldPlayRaidEnding() const;
	/** 결과 저장·확인이 끝난 파티 전원에게 같은 시점에 엔딩 재생을 지시합니다. */
	void StartRaidEnding();
	/** 남아 있는 모든 참가자가 엔딩 종료를 알렸는지 확인합니다. 나간 참가자는 기다리지 않습니다. */
	bool AreRaidEndingsFinished() const;
	/** 기존 호스트 전체 종료 경로로 파티 전원을 메인 메뉴로 보냅니다. 저장된 결과로 다음 접속은 정거장에서 이어집니다. */
	void FinishRaidEnding();
	/** 엔딩 사용 조건(설정·보스·메인 메뉴 복귀 가능)을 확인합니다. 실패 사유는 OutReason에 담습니다. */
	bool CanUseRaidEndingForBoss(const APDBossCharacterBase* Boss, FString& OutReason) const;
	/** 엔딩 사용 여부를 한 번만 정하고, 켜졌으면 바로 엔딩을 시작합니다. */
	void DecideAndStartRaidEnding(const APDBossCharacterBase* Boss);
	/** 보스 처치 시점에 엔딩 사용 여부를 한 번 정합니다. 켜지면 결과창·결과 확인 대기 없이 엔딩으로 갑니다. */
	bool bRaidEndingActive = false;
	bool bRaidEndingDecided = false;
	bool bRaidEndingStarted = false;
	bool bRaidEndingFinished = false;
	/** 메인 메뉴 설정이 잘못되었을 때 기존 정거장 귀환으로 되돌립니다. */
	bool bRaidEndingFallbackToStation = false;
	double RaidEndingStartedServerTime = 0.0;
	TSet<TWeakObjectPtr<APlayerState>> RaidEndingFinishedPlayers;
	/** 결과는 유지한 채 실패한 귀환만 재시도할 수 있는 다음 서버 시각입니다. */
	double NextReturnRetryServerTime = 0.0;
	TSet<TWeakObjectPtr<APlayerState>> AcknowledgedRaidResults;
	/** 다음 Tick에서 사망 판정 후 처리할 플레이어별 탈출구 완료 요청입니다. */
	TMap<TWeakObjectPtr<APlayerState>, FName> PendingExtractionCompletions;
	TMap<TWeakObjectPtr<APlayerState>, FPDPersonalItemSnapshot> InventoryBeforeCorpseLoot;
	/** 종료 시 Delegate를 해제할 수 있도록 현재 연결된 탈출구를 보관합니다. */
	TArray<TWeakObjectPtr<APDRaidExtractionPoint>> BoundExtractionPoints;
	/** 서버 전체 종료가 시작되면 자동 정거장 귀환·탈출 판정을 중단합니다. */
	bool bHostClosing = false;
	TWeakObjectPtr<APlayerController> ClosingHost;
	TMap<TWeakObjectPtr<APlayerController>, FPDProfileCheckpoint> ExitCheckpoints;
	TSet<TWeakObjectPtr<APlayerController>> ReturnIssued;
	/** 관전으로 빙의가 해제된 원래 몸도 개인 이탈 시 제거합니다. */
	TMap<TWeakObjectPtr<APlayerState>, TWeakObjectPtr<APawn>> SpectatingBodies;
};
