#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDRangedEnemyController.generated.h"

class UAIPerceptionComponent;
class UStateTreeAIComponent;
struct FAIStimulus;

DECLARE_MULTICAST_DELEGATE(FPDAIDecisionChanged);

UCLASS()
class PADO_API APDRangedEnemyController : public AAIController
{
	GENERATED_BODY()

public:
	APDRangedEnemyController();

	FPDAIDecisionChanged OnDecisionChanged;
	AActor* GetCurrentTarget() const { return CurrentTarget; }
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
	virtual void OnPossess(APawn* InPawn) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	UFUNCTION()
	void OnControlledEnemyDied(AActor* Killer);

	void SelectVisibleTarget();
	void UpdateInvestigationScan();
	// 임시 Base를 쓰는 대상은 생존 상태를 읽는다. 일반 플레이어 Pawn은 현재 활동 가능 대상으로 본다.

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UAIPerceptionComponent> Perception;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Target")
	TObjectPtr<AActor> CurrentTarget;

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
