#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDAICoverTypes.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PDRangedEnemyController.generated.h"

class UAIPerceptionComponent;
class UPrimitiveComponent;
class UPDAITargetSensingComponent;
class UPDAISearchSweepComponent;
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

/**
 * 이미 고른 엄폐의 유지 상태. 엄폐를 확정할 때 기준을 저장하고, 유지 중 재검사에서 가려질 때마다 갱신한다.
 * 엄폐·표적이 바뀌면 Reset으로 지워 이전 노출 시간을 넘기지 않는다.
 */
struct FPDAICoverHoldState
{
	/** 연속 노출이 시작된 월드 시각. 노출이 아니면 음수. */
	float ExposedSince = -1.0f;
	/** 마지막으로 가려졌다고 확인한(또는 확정 시점의) 위협 위치. */
	TOptional<FVector> HiddenThreatEye;
	/** 그때 6개 검사점을 실제로 가린 컴포넌트. 사라지거나 더 이상 막지 않으면 엄폐물 소실로 본다. */
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Blockers;
	void Reset() { ExposedSince = -1.0f; HiddenThreatEye.Reset(); Blockers.Reset(); }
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
	/**
	 * 목격 위치 조사 경로(StateTree LastSeen)의 입력. 직접 목격한 위치가 있으면 그것을, 없으면 동료가 알려 준 위치를 쓴다.
	 * 동료 위치는 직접 관측 기록(TargetSensing)에 넣지 않고 따로 보관한다.
	 */
	bool HasLastSeenLocationToInvestigate() const { return TargetSensing->HasLastSeenLocation() || bHasAllyAlert; }
	FVector GetLastSeenLocation() const
	{
		return !TargetSensing->HasLastSeenLocation() && bHasAllyAlert ? AllyAlertLocation : TargetSensing->GetLastSeenLocation();
	}
	/** 직접 목격 위치와 동료 알림 위치를 함께 소비한다. */
	void ClearLastSeenInvestigation();
	/** 동료가 알려 준 위치를 조사하는 중이다(직접 목격 위치가 생기면 그쪽이 우선한다). */
	bool IsInvestigatingAllyAlert() const { return bHasAllyAlert && !TargetSensing->HasLastSeenLocation(); }
	FVector GetAllyAlertLocation() const { return AllyAlertLocation; }
	AActor* GetAllyAlertTarget() const { return AllyAlertTarget.Get(); }
	/**
	 * 동료의 직접 발견 알림을 받는다(서버 전용). Target은 신원 확인에만 쓰고, 위치는 SeenLocation으로 고정한다.
	 * 이미 관측 표적·교전·피격 대응·소리/목격 단서·지원 대응이 있으면 무시한다. 받아들였으면 참이다.
	 */
	bool ReceiveAllyAlert(const APawn& Sender, AActor& Target, const FVector& SeenLocation);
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
	 * 수색 단계(목격·소리 조사 뒤 살피기, 피격 수색)의 주변 이동을 시작한다(SearchSweep 컴포넌트). 살아 있는 몸에만 시작한다.
	 * Center(보통 단서 접근을 마친 발밑)는 끝날 때까지 고정이다. 수색 시간은 호출한 상태가 따로 센다.
	 */
	void BeginSearchSweep(const FVector& Center);
	/** 수색 상태의 갱신마다 부른다. 몸이 죽었으면 수색 이동을 끝낸다. */
	void UpdateSearchSweep(float DeltaSeconds);
	/** 수색 이동을 끝낸다. 자기 이동 요청이 아직 진행 중일 때만 멈추고, 수색 전 속도로 되돌린다. */
	void EndSearchSweep();
	UPDAISearchSweepComponent* GetSearchSweep() const { return SearchSweep; }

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
	friend class FPDRangedEnemyCoverProbeTest;
	friend class FPDRangedEnemySearchSweepTest;
	friend class FPDRangedEnemyEngagementTest;
	friend class FPDRangedEnemyDownedTargetTest;
	friend class FPDRangedEnemyAllyAlertTest;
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
	void ScheduleCoverQuery(bool bHitCover);
	void ExecuteCoverQuery(bool bHitCover);
	void OnCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result);
	bool TrySelectCoverPair(const FVector& HideCandidate, AActor* Target, FPDAICoverSelection& OutCover,
		FName& OutFailureReason, float& OutScore) const;
	bool FindCoverRoute(const FVector& From, const FVector& To, TArray<FVector>& OutPoints) const;
	bool EvaluateCoverRoute(const TArray<FVector>& Points, const FVector& ThreatEye, const AActor* Threat,
		float MaxLength, bool bPeek, FPDAICoverRouteEvaluation& OutRoute, FName& OutFailureReason) const;
	bool IsRoutePointExposed(const FVector& Feet, const FVector& ThreatEye, const AActor* Threat) const;
	/** 교전 엄폐 후보 평가. 위협 위치는 유지 재검사·확정 기준과 같은 마지막 관측 눈 위치다(표적의 현재 위치를 읽지 않는다). */
	bool IsHiddenFromCombatThreat(const FVector& Hide, AActor* Target, EPDAICoverPosture Posture, FName* OutFailure = nullptr) const;
	/**
	 * Hide(발밑)에 Posture로 섰을 때 6개 검사점(머리·몸통·좌우 팔꿈치·좌우 무릎)이 모두 ThreatEye에서 가려지는지.
	 * 웅크림은 검사점마다 장애물 내부 시작이 아니고 가리는 면이 캡슐 가까이 있어야 한다. 첫 노출에서 멈춘다(디버그 3 제외).
	 * OutFailure: 처음 실패한 검사점과 사유(예: ExposedLeftKnee, LeftKneeWallTooFar).
	 * OutBlockers: 검사점을 가린 컴포넌트(중복 없음). 유지 중 엄폐물 소실 판정의 기준이다.
	 */
	bool IsHiddenFromThreat(const FVector& Hide, const FVector& ThreatEye, EPDAICoverPosture Posture,
		const AActor* IgnoredThreat, FName* OutFailure = nullptr,
		TArray<TWeakObjectPtr<UPrimitiveComponent>>* OutBlockers = nullptr) const;
	/**
	 * 유지 기준(위협 위치, 6점을 가린 컴포넌트)을 계산한다. 6점이 모두 가려질 때만 참이고 State에 저장한다.
	 * 실패하면 State는 비운 채 거짓이다(불완전한 기준을 남기지 않는다).
	 */
	bool BeginCoverHold(FPDAICoverHoldState& State, const FPDAICoverSelection& Cover, const FVector& ThreatEye, const AActor* Threat) const;
	/**
	 * 엄폐 확정의 유일한 경로. 기준 저장(6점) → 예약 순서로 모두 성공해야 선택 결과·유지 기준을 저장하고 Ready로 게시한다.
	 * 실패하면 예약·선택·상태를 바꾸지 않고 거짓이다(호출부의 기존 실패 처리를 따른다).
	 * 위협 위치: 교전 엄폐는 마지막 관측 눈 위치, 피격 엄폐는 피격 순간 기록한 위치(유지 재검사와 같다).
	 */
	bool TryConfirmCover(const FPDAICoverSelection& Cover, bool bHitCover);
	/**
	 * 유지 중 재검사. 가려지면 노출 시각을 지우고 그때의 위협 위치·가린 컴포넌트를 기억한다.
	 * 노출이어도 기준 컴포넌트가 사라졌거나 충돌을 끄거나 사격 채널을 막지 않게 되면(엄폐물 소실), 또는 위협 위치가
	 * 기준과 같으면 바로 거짓이다. 관측된 위협 위치 변화로만 생긴 노출은 CoverExposureGraceSeconds 동안 유지한다.
	 */
	bool IsHeldCoverStillHidden(const FPDAICoverSelection& Cover, const FVector& ThreatEye, const AActor* Threat,
		FPDAICoverHoldState& State, const TCHAR* Label);
	/** 기준 컴포넌트 중 하나라도 사라졌거나 더 이상 사격 채널을 막지 않는다. */
	bool IsCoverBlockerLost(const FPDAICoverHoldState& State) const;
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
	/** 수색 단계 주변 이동. 반경·속도 등 수색 이동 설정은 이 컴포넌트에서 조절한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UPDAISearchSweepComponent> SearchSweep;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Target")
	TObjectPtr<AActor> CurrentTarget;
	TWeakObjectPtr<AActor> ShotAimTarget;
	FName ShotAimBone;
	FAIRequestID FirePositionMoveId = FAIRequestID::InvalidRequest;
	float NextFirePositionSearchTime = 0.0f;
	/** EQS는 위치 후보만 반환한다. 최종 가림·사선·경로는 C++에서 검사한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover") TObjectPtr<UEnvQuery> CoverQuery;
	/** 직선거리순으로 검사하되 경로 점수가 가장 낮은 후보를 선택한다. 0이면 개수 제한이 없다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0")) int32 MaxCoverCandidates = 32;
	/** EQS 시작을 분산하는 최대 추가 지연. 0이면 분산하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0.0", Units="s"))
	float CoverQueryStartJitterSeconds = 0.25f;
	/** 동일 적의 자동 엄폐 EQS 요청 사이 최소 간격. 수동 엄폐점 검사는 지연하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0.0", Units="s"))
	float CoverQueryMinIntervalSeconds = 0.75f;
	FTimerHandle CombatCoverQueryTimer;
	FTimerHandle HitCoverQueryTimer;
	double NextCoverQueryTime = 0.0;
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
	/** 기립 엄폐의 6개 가림 검사점. 캡슐 높이 176cm 기준 머리 158·몸통 88·팔꿈치 106(좌우 35)·무릎 49(좌우 15)cm. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover") FPDAICoverProbeLayout StandingCoverProbes;
	/** 웅크림 엄폐의 6개 가림 검사점. 웅크림 캡슐 높이 80cm 기준 머리 72·몸통 40·팔꿈치 44(좌우 35)·무릎 36(좌우 25)cm. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover") FPDAICoverProbeLayout CrouchingCoverProbes;
	/**
	 * 이미 고른 엄폐가 유지 중 재검사에서 관측된 위협 위치 변화로 노출되면 이 시간 동안 연속으로 노출될 때만 무효화한다.
	 * 다시 가려지면 처음부터 센다. 표적 무효화·예약 상실·엄폐물 소실(가린 컴포넌트 소실·충돌 해제, 위협 위치 그대로 노출)은 유예하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cover", meta=(ClampMin="0.0", Units="s")) float CoverExposureGraceSeconds = 0.3f;
	/** 교전 엄폐·피격 엄폐 각각의 유지 상태. 엄폐·표적이 바뀌면 지운다. */
	FPDAICoverHoldState CombatCoverHold;
	FPDAICoverHoldState HitCoverHold;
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

	/** 직접 발견으로 새 교전을 시작할 때 이 반경 안의 원거리 적에게 알린다(발견한 적 위치 기준, 3D 거리). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Ally Alert", meta=(ClampMin="0.0", Units="cm"))
	float AllyAlertRadiusCm = 1500.0f;
	/** 이번 교전의 첫 알림만 보낸다. 서버에서 주변 원거리 적의 컨트롤러를 직접 호출한다. */
	void SendAllyAlert(AActor& Target);
	/** 지원 대응 위치·대상을 지운다(교전 단위 플래그는 적의 EndEngagement가 관리한다). */
	void ResetAllyAlertResponse();
	bool bHasAllyAlert = false;
	/** 알림 당시 동료가 직접 본 위치. 직접 재발견 전까지 바꾸지 않는다. */
	FVector AllyAlertLocation = FVector::ZeroVector;
	/** 신원 확인용. 이 참조로 현재 위치를 읽지 않는다. */
	TWeakObjectPtr<AActor> AllyAlertTarget;

	float ShotSpreadHalfAngle = 0.0f;
	TWeakObjectPtr<AActor> WarningShotTarget;
	float WarningShotMissAngle = 0.0f;
	float WarningShotClearance = 0.0f;
};
