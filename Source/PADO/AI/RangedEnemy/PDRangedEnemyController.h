#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDAICoverTypes.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PDRangedEnemyController.generated.h"

class UAIPerceptionComponent;
class UPDAITargetSensingComponent;
class UStateTreeAIComponent;
class UEnvQuery;
struct FEnvQueryResult;
struct FAIStimulus;

enum class EPDAICoverSearchStatus : uint8 { Idle, Searching, Ready, Failed };

/** 후보 평가 중에만 사용하는 값이다. 런타임 엄폐 위치/StateTree 바인딩은 변경하지 않는다. */
struct FPDAICoverRouteEvaluation
{
	float Length = 0.0f;
	float ExposedLength = 0.0f;
	float NearestThreatDistance = 0.0f;
	float Score = 0.0f;
};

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
	bool CanFireFromCurrentPosition(FName* OutBone = nullptr) const;
	bool TryMoveToFirePosition();
	bool IsMovingToFirePosition() const;
	void StopFirePositionMove();
	float GetCoverMoveSpeed() const { return FMath::Max(1.0f, CoverMoveSpeed); }
	/** StateTree가 복사한 위치와 현재 선정 결과가 같은 세대인지 확인한다. */
	uint32 BeginCoverCycle();
	bool IsCoverCycleCurrent(uint32 Revision) const;
	void FinishCoverCycle(uint32 Revision);
	bool HasVisibleTarget() const { return IsValid(CurrentTarget); }
	bool HasNoiseToInvestigate() const { return TargetSensing->HasNoise(); }
	FVector GetInvestigateLocation() const { return TargetSensing->GetNoiseLocation(); }
	bool HasNewInvestigationNoise() const
	{
		return HasNoiseToInvestigate() && FVector::DistSquared(GetInvestigateLocation(), InvestigationNoiseLocation) > FMath::Square(150.0f);
	}
	void ClearInvestigateNoise();
	bool HasLastSeenLocationToInvestigate() const { return TargetSensing->HasLastSeenLocation(); }
	FVector GetLastSeenLocation() const { return TargetSensing->GetLastSeenLocation(); }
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
	void ContinueHitApproach();
	uint32 GetHitRevision() const { return HitRevision; }
	bool HasStartedHitApproach() const { return bHitApproaching; }
	bool FindHitApproachGoal(FVector& OutGoal, bool bEvade) const;
	float GetHitSearchSeconds() const { return HitSearchSeconds; }
	float GetHitAlertSeconds() const { return HitAlertSeconds; }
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
	void SetShotSpread(float HalfAngleDegrees, FName AimBone);
	/**
	 * 경고사격: 표적의 머리 위를 겨눈다. 판정마다 표적의 현재 위치로 다시 계산한다.
	 * MissAngleDegrees는 무기 퍼짐보다 커야 하고, ClearanceCm는 총구가 눈보다 낮아 생기는 차이를 덮는다.
	 */
	void SetWarningShotAim(AActor* Target, float MissAngleDegrees, float ClearanceCm);
	void ClearShotAim();
	virtual void GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual FVector GetFocalPointOnActor(const AActor* Actor) const override;

	UFUNCTION(BlueprintNativeEvent, Category="AI Test")
	bool IsHostile(AActor* Candidate) const;
	virtual bool IsHostile_Implementation(AActor* Candidate) const;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedEnemyHitCoverTest;
	friend class FPDRangedEnemyCoverLifecycleTest;
	friend class FPDRangedEnemyCoverSelectionTest;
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
		FName& OutFailureReason, float& OutScore) const;
	bool FindCoverRoute(const FVector& From, const FVector& To, TArray<FVector>& OutPoints) const;
	bool EvaluateCoverRoute(const TArray<FVector>& Points, const FVector& ThreatEye, const AActor* Threat,
		float MaxLength, bool bPeek, FPDAICoverRouteEvaluation& OutRoute, FName& OutFailureReason) const;
	bool IsRoutePointExposed(const FVector& Feet, const FVector& ThreatEye, const AActor* Threat) const;
	bool IsHiddenFromTarget(const FVector& Hide, AActor* Target, EPDAICoverPosture Posture) const;
	bool IsHiddenFromThreat(const FVector& Hide, const FVector& ThreatEye, EPDAICoverPosture Posture,
		const AActor* IgnoredThreat) const;
	void StartHitCoverSearch();
	void ResetHitCoverSearch();
	void OnHitCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result);
	bool TrySelectHitCover(const FVector& Candidate, EPDAICoverPosture Posture, FPDAICoverSelection& OutCover, float& OutScore) const;
	bool HasFireLine(const FVector& Fire, AActor* Target, bool bActualPosition = false,
		FName* OutBone = nullptr) const;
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
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UPDAITargetSensingComponent> TargetSensing;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Target")
	TObjectPtr<AActor> CurrentTarget;
	TWeakObjectPtr<AActor> ShotAimTarget;
	FName ShotAimBone;
	FAIRequestID FirePositionMoveId = FAIRequestID::InvalidRequest;
	float NextFirePositionSearchTime = 0.0f;
	/** EQS는 위치 후보만 반환한다. 최종 가림·사선·경로는 C++에서 검사한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover") TObjectPtr<UEnvQuery> CoverQuery;
	/** 직선거리순으로 검사하되 경로 점수가 가장 낮은 후보를 선택한다. 0이면 개수 제한이 없다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0")) int32 MaxCoverCandidates = 0;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="50.0", Units="cm")) float FireSideStepCm = 180.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="50.0", Units="cm")) float MaxCoverDistanceCm = 2000.0f;
	/** 기존 StateTree에 저장된 600도 이 속도로 제한한다. 장비의 이동 배율은 유지한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="1.0", Units="cm/s")) float CoverMoveSpeed = 500.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover Path", meta=(ClampMin="1.0", Units="cm")) float MaxPeekPathLengthCm = 400.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover Path", meta=(ClampMin="1.0")) float MaxPeekDetourRatio = 1.5f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover Path", meta=(ClampMin="0.0", Units="cm")) float CoverThreatClearanceCm = 300.0f;
	/** 이미 근접한 적의 이탈 경로는 허용하되, 추가로 접근하는 구간의 오차만 허용한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover Path", meta=(ClampMin="0.0", Units="cm")) float CoverApproachToleranceCm = 30.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover Path", meta=(ClampMin="0.0")) float CoverExposureWeight = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover Path", meta=(ClampMin="0.0")) float CoverProximityWeight = 1.0f;
	/** 실제 경로 전체를 균등하게 샘플링한다. 긴 경로도 최대 32개 지점만 검사한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover Path", meta=(ClampMin="25.0", Units="cm")) float CoverRouteSampleSpacingCm = 100.0f;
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
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Investigation")
	FVector HitDirectionLocation = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Investigation")
	bool bHasHitDirectionToInvestigate = false;
	/** 시야 밖 피격 대응 전용 탐색 반경. 교전용 엄폐 탐색과 별도로 제한한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Cover", meta=(ClampMin="50.0", Units="cm"))
	float HitCoverSearchRadiusCm = 800.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Cover", meta=(ClampMin="100", Units="cm"))
	float MaxHitApproachDistanceCm = 3000.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Cover", meta=(ClampMin="0.1", Units="s"))
	float HitSearchSeconds = 6.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Cover", meta=(ClampMin="0.1", Units="s"))
	float HitAlertSeconds = 8.0f;
	FVector HitApproachOrigin = FVector::ZeroVector;
	TArray<FVector> VisitedHitCover;
	uint32 HitRevision = 0;
	bool bHitApproaching = false;
	EPDAICoverSearchStatus HitCoverSearchStatus = EPDAICoverSearchStatus::Idle;
	FPDAICoverSelection SelectedHitCover;
	FVector HitThreatEyeLocation = FVector::ZeroVector;
	// 충돌 무시용 신원만 보관하며, 공격자의 위치/시야를 추적하는 용도로 사용하지 않는다.
	TWeakObjectPtr<AActor> HitThreatActor;
	int32 HitCoverQueryID = INDEX_NONE;

	/** GAS의 기절·사망 태그가 바뀌어도 표적 순위를 다시 계산한다. */
	FTimerHandle TargetRefreshTimer;
	bool bCombatFocusActive = false;
	bool bPreviousOrientRotationToMovement = false;
	bool bPreviousUseControllerDesiredRotation = false;
	FTimerHandle InvestigationScanTimer;
	float InvestigationScanStartTime = 0.0f;
	FVector InvestigationNoiseLocation = FVector::ZeroVector;
	float InvestigationScanDirection = -1.0f;

	float ShotSpreadHalfAngle = 0.0f;
	TWeakObjectPtr<AActor> WarningShotTarget;
	float WarningShotMissAngle = 0.0f;
	float WarningShotClearance = 0.0f;
};
