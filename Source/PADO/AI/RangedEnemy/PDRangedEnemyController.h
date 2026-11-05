#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDAICoverTypes.h"
#include "PDRangedEnemyController.generated.h"

class UAIPerceptionComponent;
class UStateTreeAIComponent;
class UEnvQuery;
struct FEnvQueryResult;
struct FAIStimulus;

enum class EPDAICoverSearchStatus : uint8 { Idle, Searching, Ready, Failed };

DECLARE_MULTICAST_DELEGATE(FPDAIDecisionChanged);

UCLASS()
class PADO_API APDRangedEnemyController : public AAIController
{
	GENERATED_BODY()

public:
	APDRangedEnemyController();

	FPDAIDecisionChanged OnDecisionChanged;
	AActor* GetCurrentTarget() const { return CurrentTarget; }
	EPDAICoverSearchStatus GetCoverSearchStatus() const { return CoverSearchStatus; }
	bool HasSelectedCover() const;
	FVector GetCoverHideLocation() const { return SelectedCover.HideLocation; }
	FVector GetCoverFireLocation() const { return SelectedCover.FireLocation; }
	const FPDAICoverSelection& GetSelectedCover() const { return SelectedCover; }
	bool CanFireFromCurrentPosition() const;
	/** StateTree가 복사한 위치와 현재 선정 결과가 같은 세대인지 확인한다. */
	uint32 BeginCoverCycle();
	bool IsCoverCycleCurrent(uint32 Revision) const;
	void FinishCoverCycle(uint32 Revision);
	bool HasVisibleTarget() const { return IsValid(CurrentTarget); }
	bool HasNoiseToInvestigate() const { return bHasNoiseToInvestigate; }
	FVector GetInvestigateLocation() const { return InvestigateLocation; }
	void ClearInvestigateNoise();
	bool HasLastSeenLocationToInvestigate() const { return bHasLastSeenLocationToInvestigate; }
	FVector GetLastSeenLocation() const { return LastSeenLocation; }
	void ClearLastSeenInvestigation();
	bool HasHitDirectionToInvestigate() const { return bHasHitDirectionToInvestigate; }
	FVector GetHitDirectionLocation() const { return HitDirectionLocation; }
	void RecordHitDirection(AActor* Attacker);
	bool IsHitCoverSearchPending() const { return HitCoverSearchStatus == EPDAICoverSearchStatus::Searching; }
	bool HasSelectedHitCover() const;
	bool HasHitCoverSearchFailed() const { return HitCoverSearchStatus == EPDAICoverSearchStatus::Failed; }
	const FPDAICoverSelection& GetSelectedHitCover() const { return SelectedHitCover; }
	/** EQS에는 피격 순간의 위협 눈 위치만 제공한다. 현재 공격자 위치는 다시 읽지 않는다. */
	bool GetHitCoverQueryThreat(int32 QueryID, FVector& OutLocation) const;
	void FailHitCoverResponse(bool bNotify = true);
	UFUNCTION(BlueprintCallable, Category="AI Test|Investigation") void ClearHitDirectionInvestigation();
	void BeginCombatFocus();
	void EndCombatFocus();
	UFUNCTION(BlueprintCallable, Category="AI Test|Investigation") void BeginInvestigationScan();
	UFUNCTION(BlueprintCallable, Category="AI Test|Investigation") void EndInvestigationScan();

	/**
	 * 사격 판정이 읽는 시점(GetPlayerViewPoint)의 방향만 바꾼다. AI Perception은 눈 시점을 따로 읽으므로 영향이 없다.
	 * 일반 연발: 발마다 원뿔 안에서 방향을 새로 뽑는다(0이면 퍼짐 없음).
	 */
	void SetShotSpread(float HalfAngleDegrees);
	/**
	 * 경고사격: 표적의 머리 위를 겨눈다. 판정마다 표적의 현재 위치로 다시 계산한다.
	 * MissAngleDegrees는 무기 퍼짐보다 커야 하고, ClearanceCm는 총구가 눈보다 낮아 생기는 차이를 덮는다.
	 */
	void SetWarningShotAim(AActor* Target, float MissAngleDegrees, float ClearanceCm);
	void ClearShotAim();
	virtual void GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;

	UFUNCTION(BlueprintNativeEvent, Category="AI Test")
	bool IsHostile(AActor* Candidate) const;
	virtual bool IsHostile_Implementation(AActor* Candidate) const;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedEnemyHitCoverTest;
	friend class FPDRangedEnemyCoverLifecycleTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	UFUNCTION()
	void OnControlledEnemyDied(AActor* Killer);

	void SelectVisibleTarget();
	void StartCoverSearch(AActor* Target);
	void OnCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result);
	bool TrySelectCoverPair(const FVector& HideCandidate, AActor* Target, FPDAICoverSelection& OutCover,
		FName& OutFailureReason) const;
	bool IsReachable(const FVector& From, const FVector& To) const;
	bool IsHiddenFromTarget(const FVector& Hide, AActor* Target, EPDAICoverPosture Posture) const;
	bool IsHiddenFromThreat(const FVector& Hide, const FVector& ThreatEye, EPDAICoverPosture Posture,
		const AActor* IgnoredThreat) const;
	void StartHitCoverSearch();
	void ResetHitCoverSearch();
	void OnHitCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result);
	bool TrySelectHitCover(const FVector& Candidate, EPDAICoverPosture Posture, FPDAICoverSelection& OutCover) const;
	bool HasFireLine(const FVector& Fire, AActor* Target, bool bActualPosition = false) const;
	void UpdateInvestigationScan();
	void ResetCombatCover();
	void RefreshSelectedCover();
	bool IsCoverAvailable(const FPDAICoverSelection& Cover) const;
	bool TryReserveCover(const FPDAICoverSelection& Cover, bool bHitCover);
	float GetCoverReservationRadius() const;
	// 임시 Base를 쓰는 대상은 생존 상태를 읽는다. 일반 플레이어 Pawn은 현재 활동 가능 대상으로 본다.

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UAIPerceptionComponent> Perception;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Target")
	TObjectPtr<AActor> CurrentTarget;
	/** EQS는 위치 후보만 반환한다. 최종 가림·사선·경로는 C++에서 검사한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover") TObjectPtr<UEnvQuery> CoverQuery;
	/** 가까운 후보부터 검사한다. 0이면 EQS가 반환한 모든 후보를 유효한 엄폐를 찾을 때까지 검사한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0")) int32 MaxCoverCandidates = 0;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="50.0", Units="cm")) float FireSideStepCm = 180.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="50.0", Units="cm")) float MaxCoverDistanceCm = 2000.0f;
	/** 웅크림 엄폐에서 캡슐 가장자리부터 표적 방향의 가림 벽까지 허용하는 수평 간격. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0.0", Units="cm")) float MaxCrouchCoverWallGapCm = 50.0f;
	/** 후보 검사 전용 기립 조준 총구. 캡슐 중심 기준 액터 로컬 좌표(cm), 현재 애니메이션과 무관하다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(Units="cm"))
	FVector CoverStandingMuzzleOffset = FVector(85.0f, 0.0f, 56.0f);
	EPDAICoverSearchStatus CoverSearchStatus = EPDAICoverSearchStatus::Idle;
	FPDAICoverSelection SelectedCover;
	TWeakObjectPtr<AActor> CoverQueryTarget;
	int32 CoverQueryID = INDEX_NONE;
	/** 각 자리의 캡슐 반경 외 여유. 숨는 자리와 사격 자리 모두 예약한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0.0", Units="cm"))
	float CoverReservationPaddingCm = 40.0f;
	TOptional<FPDAICoverSelection> CombatReservation;
	TOptional<FPDAICoverSelection> HitReservation;
	uint32 CoverRevision = 0;
	TOptional<uint32> ActiveCoverCycle;
	bool bCoverRefreshRequested = false;
	/** 실제 관측 때만 갱신한다. 숨은 동안 표적의 현재 위치를 몰래 추적하지 않는다. */
	FVector LastSeenEyeLocation = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Noise")
	FVector InvestigateLocation = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Noise")
	bool bHasNoiseToInvestigate = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Sight")
	FVector LastSeenLocation = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Sight")
	bool bHasLastSeenLocationToInvestigate = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Investigation")
	FVector HitDirectionLocation = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Investigation")
	bool bHasHitDirectionToInvestigate = false;
	/** 시야 밖 피격 대응 전용 탐색 반경. 교전용 엄폐 탐색과 별도로 제한한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Cover", meta=(ClampMin="50.0", Units="cm"))
	float HitCoverSearchRadiusCm = 800.0f;
	EPDAICoverSearchStatus HitCoverSearchStatus = EPDAICoverSearchStatus::Idle;
	FPDAICoverSelection SelectedHitCover;
	FVector HitThreatEyeLocation = FVector::ZeroVector;
	// 충돌 무시용 신원만 보관하며, 공격자의 위치/시야를 추적하는 용도로 사용하지 않는다.
	TWeakObjectPtr<AActor> HitThreatActor;
	int32 HitCoverQueryID = INDEX_NONE;

	// 이전 교전에서 남은 소리만 조사 완료 시 소비한다. 교전 후 새로 들린 소리는 유지한다.
	uint32 NoiseRevision = 0;
	uint32 NoiseRevisionAtSightLoss = 0;

	/** GAS의 기절·사망 태그가 바뀌어도 표적 순위를 다시 계산한다. */
	FTimerHandle TargetRefreshTimer;
	bool bCombatFocusActive = false;
	bool bPreviousOrientRotationToMovement = false;
	bool bPreviousUseControllerDesiredRotation = false;
	FTimerHandle InvestigationScanTimer;
	float InvestigationScanStartTime = 0.0f;

	float ShotSpreadHalfAngle = 0.0f;
	TWeakObjectPtr<AActor> WarningShotTarget;
	float WarningShotMissAngle = 0.0f;
	float WarningShotClearance = 0.0f;
};
