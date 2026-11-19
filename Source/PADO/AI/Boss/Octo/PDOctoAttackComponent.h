// 포함 기능
// - 옥토 공격 공통 틀: 전조 → 목표 고정 → 실행(타격 순서) → 회복. 단계 진행과 타이머는 이 컴포넌트 한 곳에서 맡는다.
//   StateTree 태스크는 시작·완료 확인·이탈 시 취소만 한다.
// - 판정은 서버 시각(서버 타이머)으로 한다. 동작은 복제된 단계·시작 서버 시각으로 맞춰 재생하고 판정에 관여하지 않는다.
//   전조 동작은 늦춰 재생하고, 연타의 다음 동작은 원래 속도로 늦게 시작해 이전 동작의 팔로스루와 섞는다.
//   타격 FX도 같은 시각으로 각 기기가 띄운다(일반 타격: 휘두른 손, 마무리: 판정 원의 중심·테두리 바닥).
// - 타격별 피격 기록(같은 타격이 한 대상에게 두 번 적용되지 않음), 피해는 공용 UPDGE_Damage::ApplyDamage, 넉백은 공용 넉백 컴포넌트.
// - 시작한 공격은 끝까지 한다. 고정 시점에 표적이 사라졌으면 몸이 보는 방향으로 고정한다. 사망·레이드 종료·상태 이탈만 즉시 정리한다.
// - 근접(1·2타 일반 부채꼴, 마무리 옥토 앞 원형·넉백)이 첫 공격이다. 다른 패턴은 같은 단계·복제·피격 기록 위에 판정만 더한다.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UObject/ObjectKey.h"
#include "PDOctoAttackTypes.h"
#include "PDOctoAttackComponent.generated.h"

class APDOcto;
class UAnimMontage;
class UPDOctoConfigData;

UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDOctoAttackComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDOctoAttackComponent();

	/** 근접 한 번의 타격 수(일반 2 + 마무리 1). */
	static constexpr int32 MeleeStrikeCount = 3;

	bool IsAttacking() const { return State.Phase != EPDOctoAttackPhase::None; }
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	const FPDOctoAttackState& GetAttackState() const { return State; }
	/** 마지막으로 끝난 공격의 결과(서버). 태스크가 성공·실패를 고른다. */
	EPDOctoAttackResult GetLastResult() const { return LastResult; }

	/**
	 * 근접 시작 조건(서버, 가벼운 검사만): 공격 중이 아니고 재사용 대기가 끝났고,
	 * 표적이 시작 거리 안이며 세로 범위가 겹친다. 표적 자격(구역·기절)은 호출자가, 가림 검사는 타격 판정에서 한다.
	 */
	bool CanStartMelee(const AActor* Target) const;
	/** 근접을 시작한다(서버). 이동을 멈추고 몸 회전을 이 컴포넌트가 맡는다. */
	bool StartMelee(AActor* Target);
	/** 공격을 즉시 정리한다(서버: 사망·레이드 종료·귀환 초기화·StateTree 상태 이탈). 결과는 Cancelled다. */
	void CancelAttack();

	/** 공격 시작부터 StrikeIndex번째 타격 판정까지의 시간(설정 기준). */
	float GetMeleeStrikeTime(int32 StrikeIndex) const;
	/** 휘두르는 순간이 구간 끝에 오도록 하는 재생 시작 지점·속도. 구간이 짧으면 앞부분을 건너뛰고, 길면 느리게 재생한다. */
	static void GetAnimTiming(const FPDOctoMeleeAnim& Anim, float SegmentSeconds, float& OutStartSeconds, float& OutPlayRate);
	/**
	 * 연타의 다음 동작(원래 속도): 구간 시작 후 OutDelay 뒤에 OutStartSeconds부터 재생하면 휘두르는 순간이 구간 끝에 온다.
	 * 그동안 이전 동작은 팔로스루를 이어 간다. 구간이 짧으면 앞부분을 건너뛴다. ElapsedSeconds는 구간 시작 후 흐른 시간이다.
	 */
	static void GetChainedAnimTiming(const FPDOctoMeleeAnim& Anim, float SegmentSeconds, float ElapsedSeconds, float& OutDelay, float& OutStartSeconds);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDOctoMeleeTest;
#endif
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	APDOcto* GetOcto() const;
	const UPDOctoConfigData& GetConfig() const;
	float GetServerTime() const;

	/** 단계를 바꾸고 이 기기의 동작을 맞춘다(서버 자신의 화면 포함). */
	void SetPhase(EPDOctoAttackPhase Phase, uint8 Step);
	/** 고정 시점: 표적이 유효하면 그 방향으로, 사라졌으면 몸이 보는 방향으로 굳힌다. 취소하지 않는다. */
	void LockTarget();
	/** 현재 단계가 끝났다. 전조·실행은 해당 타격을 판정하고 다음 단계로, 회복은 공격을 끝낸다. */
	void AdvancePhase();
	void Finish(EPDOctoAttackResult Result);

	/** StrikeIndex번째 타격을 판정해 피해·넉백을 적용한다. 이번 타격에 이미 맞은 대상은 건너뛴다. 적용한 대상 수를 돌려준다. */
	int32 ApplyMeleeStrike(int32 StrikeIndex);
	/** 고정한 수평 방향(없으면 몸 정면). 판정·넉백·FX가 같은 값을 쓴다. */
	FVector GetStrikeDirection() const;
	/** 마무리 원 중심(옥토 캡슐 중심 높이). 옥토와 중심 사이에 벽이 있으면 벽 앞까지 당긴다. 판정과 FX가 같은 값을 쓴다. */
	FVector GetFinisherCenter() const;
	/** 1·2타: 고정 방향 기준 부채꼴·표면 거리·세로 겹침·옥토에서의 가림. */
	bool IsInNormalStrikeArea(const AActor& Candidate) const;
	/** 마무리: 대상 캡슐이 원에 닿음·세로 겹침·원 중심에서의 가림. */
	bool IsInFinisherArea(const AActor& Candidate, const FVector& Center) const;
	/** 표적 자격(옥토 컨트롤러 기준: 조작 가능·기절 아님·구역 안). */
	bool IsEligibleTarget(const AActor* Target) const;
	bool OverlapsVertically(const AActor& Other, float Tolerance) const;
	bool HasClearLine(const FVector& Start, const AActor& Other) const;

	void BeginRotationControl();
	void EndRotationControl();
	void TurnToward(const FVector& Direction, float DeltaTime);

	UFUNCTION()
	void OnRep_State(const FPDOctoAttackState& PreviousState);
	/** 단계에 맞춰 동작을 재생·정지한다. 데디케이티드 서버는 하지 않는다. */
	void PresentState(const FPDOctoAttackState& PreviousState);
	const FPDOctoMeleeAnim* GetMeleeAnimForStep(int32 Step) const;
	float GetMeleeSegmentSeconds(int32 Step) const;
	/** 같은 공격·같은 단계일 때만 그 단계의 동작을 재생한다(늦은 시작 예약에서도 부른다). */
	void PlayStepAnim(uint8 AttackId, uint8 Step, float StartSeconds, float PlayRate, float BlendInSeconds);
	void StopAttackAnim(float BlendOutSeconds);
	/**
	 * 타격 FX(연출 전용). 일반 타격은 휘두른 손 본 위치, 마무리는 판정 원의 중심(균열)과 테두리(흙먼지) 바닥에 띄운다.
	 * 각 기기가 서버 판정 시각에 맞춰 예약해 띄운다(통신 없음). 같은 공격이 진행 중일 때만 띄운다.
	 */
	void SpawnStrikeFX(uint8 AttackId, uint8 Step);
	/** 늦은 동작 시작·타격 FX 예약을 지운다(공격 종료·정리·EndPlay). */
	void ClearPresentationTimers();
	int32 PickNormalAnim(int32 Exclude) const;

	UPROPERTY(ReplicatedUsing=OnRep_State)
	FPDOctoAttackState State;

	TWeakObjectPtr<AActor> AttackTarget;
	EPDOctoAttackResult LastResult = EPDOctoAttackResult::None;
	/** 이 월드 시각 전에는 근접을 시작하지 않는다(재사용·재시도 대기). */
	float NextMeleeTime = 0.0f;
	FTimerHandle PhaseTimer;
	FTimerHandle LockTimer;
	/** 현재 타격에 이미 맞은 대상. 타격이 바뀔 때 비운다. */
	TSet<TObjectKey<AActor>> StrikeHits;
	/** 직전 공격의 2타 동작. 다음 공격의 1타가 같은 동작을 피한다. */
	int32 LastNormalAnim = INDEX_NONE;

	bool bRotationControlled = false;
	bool bSavedUseControllerRotationYaw = false;
	bool bSavedOrientRotationToMovement = false;
	bool bSavedUseControllerDesiredRotation = false;

	TWeakObjectPtr<UAnimMontage> ActiveMontage;
	/** 연타의 다음 동작을 늦게 시작하는 연출 타이머(모든 기기). 단계가 바뀌면 지운다. */
	FTimerHandle AnimStartTimer;
	/** 타격별 FX 예약(연출, 모든 기기). 단계가 바뀌어도 지우지 않아 판정 순간과 단계 복제가 겹쳐도 빠지지 않는다. */
	FTimerHandle StrikeFXTimers[MeleeStrikeCount];
};
