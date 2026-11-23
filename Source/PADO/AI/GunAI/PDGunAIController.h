// 포함 기능
// - 총 AI(드론·센트리) 컨트롤러 공용. 공용 감지 컴포넌트로 시야 표적을 모으고(머리만 보이는 플레이어 포함), 적대 소음을 기억한다
// - 빙의하면 지각 범위를 맞추고 첫 상태를 시작한 뒤 StateTree를 시작한다. 사망·빙의 해제·종료 시 멈춘다
// - 상태 태스크가 부르는 판단 주기(0.1초)마다 보이는 표적 목록으로 자식의 상태 판단을 부른다. 다음 상태는 StateTree 전환 조건이 고른다
// - 표적은 플레이어 몸만이다(기절·사망·탈출·접속 종료 제외). 교전 밖에서 맞으면 공격자와 교전을 요청한다
// - 사격: 사선 확인(Weapon 채널), 조준 부위·추가 퍼짐을 GetPlayerViewPoint로 공용 사격 판정에 넘긴다
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Perception/AIPerceptionTypes.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDGunAIController.generated.h"

class APDGunAICharacter;
class UAIPerceptionComponent;
class UAISenseConfig_Hearing;
class UAISenseConfig_Sight;
class UPDAITargetSensingComponent;
class UStateTree;
class UStateTreeComponent;
struct FPDDamageEvent;

UCLASS(Abstract)
class PADO_API APDGunAIController : public AAIController
{
	GENERATED_BODY()

public:
	APDGunAIController();

	virtual void GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual FVector GetFocalPointOnActor(const AActor* Actor) const override;

	AActor* GetCurrentTarget() const { return CurrentTarget.Get(); }
	bool IsTargetVisible() const { return bTargetVisible; }
	/** 사망·빙의 해제로 멈췄다. 상태 태스크는 진입 동작을 하지 않는다. */
	bool IsBehaviorStopped() const { return bBehaviorStopped; }

	/** 현재 표적이 보이고 눈에서 쏠 수 있는 부위까지 총알 추적(Weapon 채널)이 막히지 않는다. OutBone에 고른 부위를 준다. */
	bool CanShootTarget(FName* OutBone = nullptr) const;
	/** 몸이 현재 표적을 MaxErrorDegrees 안으로 향한다. 기본은 몸 정면의 수평 각도다. */
	virtual bool IsFacingCurrentTarget(float MaxErrorDegrees) const;
	/** 다음 발들의 조준 부위와 추가 퍼짐(무기 자체 퍼짐에 더한다). 사격 묶음이 끝나면 ClearShotAim. */
	void SetShotAim(float SpreadHalfAngleDegrees, FName Bone);
	void ClearShotAim();

#if WITH_DEV_AUTOMATION_TESTS
	/** 시험 전용. 빙의할 때 StateTree를 시작하지 않는다. 판단 시험은 진입·판단 API를 직접 부른다. Possess 전에 설정한다. */
	void SetSkipStateTreeStartForTests(const bool bSkip) { bSkipStateTreeStartForTests = bSkip; }
#endif

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 빙의 직후 StateTree 시작 전에 첫 상태를 시작한다. */
	virtual void BeginInitialBehavior() {}
	/** 판단 한 번. BehaviorTime은 이미 늘었고, 목록은 표적 조건을 통과한 보이는 플레이어다. */
	virtual void UpdateBehavior(const TArray<AActor*>& EligibleVisible, float StepSeconds) {}
	/** 정지할 때 자식 상태(이동·수색 등)를 정리한다. 공용 정리(표적·신호·StateTree)보다 먼저 부른다. */
	virtual void OnBehaviorStopped() {}
	/** 교전 상태다. 교전 중 피격은 새 교전 요청 대신 표적이 없을 때만 공격자를 표적으로 삼는다. */
	virtual bool IsInCombat() const { return false; }
	/** 조준 보정 중 한 발의 사격 방향(퍼짐 전). 기본은 눈에서 조준 부위를 곧장 겨눈다. */
	virtual FRotator ComputeShotRotation(const FVector& Origin, const FRotator& EyeRotation, const AActor& Target) const;
	/** 전환 신호를 모두 지운다. 자식은 자기 신호를 더 지운다. */
	virtual void ClearTransitionSignals();

	/** 상태 태스크 갱신에서 부른다. 0.1초마다 한 번 보이는 대상을 모아 판단한다. 같은 프레임의 중복 호출은 건너뛴다. */
	void RunDecisionStep(float DeltaSeconds);
	/** 보이는 대상으로 한 번 판단한다. 지각 시스템과 분리해 시험에서 직접 부른다. */
	void UpdateDecision(const TArray<AActor*>& VisibleActors, float StepSeconds);
	void StopBehavior();

	bool IsEligibleTarget(const AActor* Candidate) const;
	AActor* SelectNearestTarget(const TArray<AActor*>& Candidates) const;
	void SwitchTarget(AActor* Target);
	void ClearTarget();
	void RequestCombat(AActor* Target);
	void StopAttack();
	APDGunAICharacter* GetGunBody() const { return GunBody.Get(); }

	UPROPERTY(VisibleAnywhere, Category="PADO|AI|Gun")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|AI|Gun")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;
	UPROPERTY(VisibleAnywhere, Category="PADO|AI|Gun")
	TObjectPtr<UAISenseConfig_Hearing> HearingConfig;
	UPROPERTY(VisibleAnywhere, Category="PADO|AI|Gun")
	TObjectPtr<UPDAITargetSensingComponent> TargetSensing;
	/**
	 * 상태 태스크는 이 컨트롤러(StateTree Owner)만 쓴다. AI 스키마의 Pawn·컨트롤러 클래스 지정이 필요 없어
	 * 일반 StateTree 컴포넌트(컴포넌트 스키마)를 쓴다.
	 */
	UPROPERTY(VisibleAnywhere, Category="PADO|AI|Gun")
	TObjectPtr<UStateTreeComponent> StateTreeAI;

	/** 빙의할 때 시작하는 StateTree. 시작할 때만 불러온다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun")
	TSoftObjectPtr<UStateTree> StateTreeAsset;

	/** 평상시 발견 거리. 교전 중 시야 한계와 별개다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Target", meta=(ClampMin="0.0", Units="cm"))
	float DetectionRange = 2500.0f;
	/** 교전 중 시야 한계. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Target", meta=(ClampMin="0.0", Units="cm"))
	float CombatSightRange = 4000.0f;
	/** 시야각 반각. 시야 방향은 몸의 바라보는 방향(드론은 몸·표적, 센트리는 포탑)이다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Target", meta=(ClampMin="1.0", ClampMax="180.0", Units="deg"))
	float SightHalfAngle = 70.0f;
	/** 적대 소음을 듣는 거리. 소음마다 정한 범위가 더 짧으면 그 범위를 따른다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Target", meta=(ClampMin="0.0", Units="cm"))
	float HearingRange = 3000.0f;
	/** 평상시 같은 플레이어를 이 시간 동안 계속 보면 교전한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Target", meta=(ClampMin="0.0", Units="s"))
	float DetectionSeconds = 0.4f;
	/** 표적이 가려진 뒤 다른 표적으로 바꾸거나 표적 상실로 넘어가기까지의 유예. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Target", meta=(ClampMin="0.0", Units="s"))
	float LostSightGraceSeconds = 1.0f;

	TWeakObjectPtr<APDGunAICharacter> GunBody;
	TWeakObjectPtr<AActor> CurrentTarget;
	bool bTargetVisible = false;
	bool bBehaviorStopped = false;
	/** 판단에 쓰는 누적 시간. 판단 주기마다 같은 간격으로 늘어난다. */
	float BehaviorTime = 0.0f;
	/** 현재 표적을 마지막으로 본(또는 표적으로 삼은) 판단 시간. */
	float TargetSeenTime = 0.0f;

	// 공용 전환 신호
	bool bCombatRequested = false;
	TWeakObjectPtr<AActor> CombatRequestTarget;
	bool bTargetLostSignal = false;

	// 조준
	TWeakObjectPtr<AActor> ShotAimTarget;
	FName ShotAimBone = NAME_None;
	float ShotSpreadHalfAngle = 0.0f;

private:
	UFUNCTION()
	void HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);
	void HandleDamaged(const FPDDamageEvent& Event);
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);

	FDelegateHandle DamagedHandle;
	float StateTreeStepElapsed = 0.0f;
	uint64 LastStateTreeStepFrame = 0;
#if WITH_DEV_AUTOMATION_TESTS
	bool bSkipStateTreeStartForTests = false;
#endif
};
