// 원거리 적 전용 엄폐: 후보·경로·가림 평가, 예약, 유지 검사, EQS 수명 관리.
// 행동 순서는 기존 StateTree에 남기고, 직렬화된 BP 설정은 컨트롤러에서 읽는다.
#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AITypes.h"
#include "PDAICoverTypes.h"
#include "PDRangedCoverComponent.generated.h"
class APDRangedEnemyController;
class APawn;
struct FEnvQueryResult;

/** EQS 이후의 무거운 후보 평가는 여러 프레임에 나누며, 취소 세대가 바뀌면 폐기한다. */
struct FPDRangedCoverEvaluation
{
	TArray<FVector> Candidates;
	TWeakObjectPtr<APawn> Pawn;
	TWeakObjectPtr<AActor> Target;
	FVector Origin = FVector::ZeroVector;
	FVector ThreatEye = FVector::ZeroVector;
	uint32 HitRevision = 0;
	int32 NextCandidate = 0;
	int32 ReturnedCount = 0;
	int32 CheckedCount = 0;
	bool bOriginMoved = false;
	float BestScore = TNumericLimits<float>::Max();
	FPDAICoverSelection BestCover;
	double CpuSeconds = 0.0;
	TMap<FName, int32> Rejections;
};

UCLASS(ClassGroup=(PD))
class PADO_API UPDRangedCoverComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPDRangedCoverComponent();
	/** 후보 하나의 내부 경로 계산은 중간에 끊지 않는다. 시간 예산은 후보 사이에서 검사한다. */
	UPROPERTY(EditDefaultsOnly, Category="Evaluation", meta=(ClampMin="1", ClampMax="32"))
	int32 CandidatesPerFrame = 2;
	UPROPERTY(EditDefaultsOnly, Category="Evaluation", meta=(ClampMin="0.1", Units="ms"))
	float EvaluationBudgetMilliseconds = 1.0f;
	EPDAICoverSearchStatus GetSearchStatus() const { return CoverSearchStatus; }
	EPDAICoverSearchStatus GetHitSearchStatus() const { return HitCoverSearchStatus; }
	const FPDAICoverSelection& GetSelectedCover() const { return SelectedCover; }
	const FPDAICoverSelection& GetSelectedHitCover() const { return SelectedHitCover; }
	bool NeedsCoverRefresh() const { return bCoverRefreshRequested && !ActiveCoverCycle.IsSet(); }
	void ResetFirePositionRetry() { NextFirePositionSearchTime = 0.0f; }
	void EndCombatCover(bool bKeepRefresh);
	/** 빙의 해제·사망·월드 종료 시 요청과 예약을 모두 정리한다. */
	void ResetCoverState();
	bool HasSelectedCover() const;
	void ResetCombatCover();
	uint32 BeginCoverCycle();
	bool IsCoverCycleCurrent(const uint32 Revision) const;
	void FinishCoverCycle(const uint32 Revision);
	void RefreshSelectedCover();
	bool CanFireFromCurrentPosition(FName* OutBone = nullptr) const;
	bool IsMovingToFirePosition() const;
	void StopFirePositionMove();
	bool TryMoveToFirePosition();
	bool HasSelectedHitCover() const;
	bool GetHitCoverQueryThreat(const int32 QueryID, FVector& OutLocation) const;
	void ResetHitCoverSearch();
	void FailHitCoverResponse(const bool bNotify = true);
	bool FindHitApproachGoal(FVector& OutGoal, const bool bEvade) const;
	void StartHitCoverSearch();
	void StartCoverSearch(AActor* Target);
protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedEnemyHitCoverTest;
	friend class FPDRangedEnemyCoverLifecycleTest;
	friend class FPDRangedEnemyCoverSelectionTest;
	friend class FPDRangedEnemyCoverProbeTest;
	friend class FPDRangedEnemySchedulingTest;
#endif
	bool IsHitCoverSearchPending() const { return HitCoverSearchStatus == EPDAICoverSearchStatus::Searching; }
	float GetCoverReservationRadius() const;
	bool IsCoverAvailable(const FPDAICoverSelection& Cover) const;
	bool TryReserveCover(const FPDAICoverSelection& Cover, const bool bHitCover);
	bool FindCoverRoute(const FVector& From, const FVector& To, TArray<FVector>& OutPoints) const;
	bool EvaluateCoverRoute(const TArray<FVector>& Points, const FVector& ThreatEye,
		const AActor* Threat, const float MaxLength, const bool bPeek, FPDAICoverRouteEvaluation& OutRoute, FName& OutFailureReason) const;
	bool IsHiddenFromCombatThreat(const FVector& Hide, AActor* Target, const EPDAICoverPosture Posture,
		FName* OutFailure = nullptr) const;
	bool IsHiddenFromThreat(const FVector& Hide, const FVector& ThreatEye,
		const EPDAICoverPosture Posture, const AActor* IgnoredThreat, FName* OutFailure = nullptr,
		TArray<TWeakObjectPtr<UPrimitiveComponent>>* OutBlockers = nullptr) const;
	bool BeginCoverHold(FPDAICoverHoldState& State, const FPDAICoverSelection& Cover,
		const FVector& ThreatEye, const AActor* Threat) const;
	bool TryConfirmCover(const FPDAICoverSelection& Cover, const bool bHitCover);
	bool IsCoverBlockerLost(const FPDAICoverHoldState& State) const;
	bool IsHeldCoverStillHidden(const FPDAICoverSelection& Cover, const FVector& ThreatEye,
		const AActor* Threat, FPDAICoverHoldState& State, const TCHAR* Label);
	bool HasFireLine(const FVector& Fire, AActor* Target, const bool bActualPosition = false,
		FName* OutBone = nullptr) const;
	bool TrySelectCoverPair(const FVector& HideCandidate, AActor* Target,
		FPDAICoverSelection& OutCover, FName& OutFailureReason, float& OutScore) const;
	bool TrySelectHitCover(const FVector& Candidate, const EPDAICoverPosture Posture,
		FPDAICoverSelection& OutCover, float& OutScore) const;
	void ScheduleCoverQuery(const bool bHitCover);
	void ExecuteCoverQuery(const bool bHitCover);
	void OnCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result);
	void OnHitCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result);
	APDRangedEnemyController& Controller() const;
	void BeginEvaluation(TSharedPtr<FEnvQueryResult> Result, bool bHitCover);
	void ProcessEvaluation(bool bHitCover, uint32 Generation);
	void CancelEvaluation(bool bHitCover);
	FVector CombatThreatEye() const;
	TOptional<FPDRangedCoverEvaluation> CombatEvaluation;
	TOptional<FPDRangedCoverEvaluation> HitEvaluation;
	FTimerHandle CombatEvaluationTimer;
	FTimerHandle HitEvaluationTimer;
	uint32 CombatEvaluationGeneration = 0;
	uint32 HitEvaluationGeneration = 0;
	TOptional<uint32> ActiveCoverCycle;
	FPDAICoverHoldState CombatCoverHold;
	FTimerHandle CombatCoverQueryTimer;
	TOptional<FPDAICoverSelection> CombatReservation;
	int32 CoverQueryID = INDEX_NONE;
	TWeakObjectPtr<AActor> CoverQueryTarget;
	uint32 CoverRevision = 0;
	EPDAICoverSearchStatus CoverSearchStatus = EPDAICoverSearchStatus::Idle;
	FAIRequestID FirePositionMoveId = FAIRequestID::InvalidRequest;
	FPDAICoverHoldState HitCoverHold;
	int32 HitCoverQueryID = INDEX_NONE;
	FTimerHandle HitCoverQueryTimer;
	EPDAICoverSearchStatus HitCoverSearchStatus = EPDAICoverSearchStatus::Idle;
	TOptional<FPDAICoverSelection> HitReservation;
	double NextCoverQueryTime = 0.0;
	float NextFirePositionSearchTime = 0.0f;
	FPDAICoverSelection SelectedCover;
	FPDAICoverSelection SelectedHitCover;
	bool bCoverRefreshRequested = false;
};
