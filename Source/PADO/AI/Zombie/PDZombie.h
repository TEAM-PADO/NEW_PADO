// 포함 기능
// - 기존 AI 공통 기반의 체력·사망·래그돌·시체 루팅 상속
// - 최대 체력·보행/추적 속도 적용과 원래 자리 기억
// - 근접 공격: 준비 시작 시 방향 고정 → 준비 종료 순간 전방 부채꼴 판정(대상별 1회 피해) → 후딜
// - 공격 상태 복제와 공격 동작·BP 이벤트
// - 목소리: 대기·추적(복제되는 추적 여부)·사망 소리를 각 기기에서 재생
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/PDAICharacterBase.h"
#include "PADO/AI/Zombie/Enum/PDZombieRole.h"
#include "PADO/AI/Zombie/Struct/PDZombieAnimTypes.h"
#include "PADO/AI/Zombie/Struct/PDZombieAttackState.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDZombie.generated.h"

class APDZombie;
class UAnimMontage;
class UAudioComponent;
class USoundBase;
class USoundConcurrency;
struct FPDDamageEvent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDZombieDiedSignature, APDZombie*, Zombie);

UCLASS()
class PADO_API APDZombie : public APDAICharacterBase
{
	GENERATED_BODY()

public:
	explicit APDZombie(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintPure, Category="PADO|Zombie")
	EPDZombieRole GetZombieRole() const { return ZombieRole; }
	/** 생성 관리자가 스폰 직후 서버에서 정한다. */
	void SetZombieRole(EPDZombieRole NewRole) { ZombieRole = NewRole; }

	UFUNCTION(BlueprintPure, Category="PADO|Zombie")
	FVector GetHomeLocation() const { return HomeLocation; }
	void SetHomeLocation(const FVector& Location) { HomeLocation = Location; }
	bool IsAtHome() const;
	float GetHomeAcceptanceRadius() const { return HomeAcceptanceRadius; }
	float GetLeashRadius() const { return LeashRadius; }
	float GetAttackStartRange() const { return AttackStartRange; }
	float GetGunshotHearingRange() const { return GunshotHearingRange; }
	float GetExplosionHearingRange() const { return ExplosionHearingRange; }
	float GetNearMissRange() const { return NearMissRange; }

	/** 추적·수색·보행 속도를 적용한다. 추적이 수색보다 우선한다. */
	void SetMovementPace(bool bChasing, bool bSearching = false);
	/** 서버에서 흥분(추적·공격·수색 중) 목소리를 낼지 정한다. 시야를 놓쳐도 수색이 끝날 때까지 유지한다. */
	void SetVoiceAgitated(bool bAgitated);
	bool IsVoiceAgitated() const { return bVoiceAgitated; }

	/** 좀비 캡슐 표면부터 대상 캡슐 표면까지의 수평 거리. */
	float GetSurfaceDistance2D(const AActor* Other) const;

	/** 서버에서 지금 이 표적에게 공격을 시작할 수 있는지. 사거리·높이·가림·활동 가능 여부를 본다. */
	bool CanStartAttack(const AActor* Target) const;
	/** 준비를 시작한다. 준비 동안 표적 쪽으로 천천히 돌고, 타격 순간 바라보는 방향으로 판정한다. 시작하지 못하면 false. */
	bool StartAttack(AActor* Target);
	/** 준비·후딜 중이다. */
	bool IsAttacking() const { return AttackState.Phase != EPDZombieAttackPhase::None; }
	/** 사망·행동 정지 때 진행 중인 공격과 예약 타격을 지운다. */
	void CancelAttack();

	UFUNCTION(BlueprintPure, Category="PADO|Zombie|Attack")
	const FPDZombieAttackState& GetAttackState() const { return AttackState; }

	/** 몸 방향에서 이 수평 방향까지의 각도(도, 0~180). */
	float GetYawDeltaTo(const FVector& Direction) const;
	/** 서버: 제자리에서 이 수평 방향으로 한 프레임만큼 돈다(TurnInPlaceDegreesPerSecond). 다 돌았으면 true. */
	bool TurnInPlaceStep(const FVector& Direction, float DeltaSeconds);
	/** 걷기 전에 먼저 돌아설 최소 각도. 이보다 작으면 걸으면서 돈다. */
	float GetTurnInPlaceMinAngle() const { return TurnInPlaceMinAngle; }

	/** 서버에서 바라볼 대상을 정한다(컨트롤러 판단 때). 바뀔 때만 복제된다. */
	void SetLookTarget(AActor* Actor, const FVector& Location, bool bActive);
	const FPDZombieLookTarget& GetLookTarget() const { return LookTarget; }
	bool IsSweepingSearchArea() const { return bSweepingSearchArea; }
	/** 애니메이션이 머리를 돌릴 월드 위치. 바라볼 대상이 없으면 false. 표적이면 표적의 눈높이. */
	bool GetLookAtLocation(FVector& OutLocation) const;
	const FPDZombieHitReaction& GetHitReaction() const { return HitReaction; }

	UPROPERTY(BlueprintAssignable, Category="PADO|Zombie")
	FPDZombieDiedSignature OnZombieDied;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDZombieAttackTest;
	friend class FPDZombieDecisionTest;
	friend class FPDZombieAnimTest;
#endif
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 서버와 클라이언트에서 호출된다. Phase가 None이면 공격이 끝났다. */
	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Zombie|Attack")
	void BP_AttackStateChanged(const FPDZombieAttackState& NewState);

	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Zombie")
	void BP_OnDied();

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="PADO|Zombie")
	EPDZombieRole ZombieRole = EPDZombieRole::Placed;

	// 아래 수치는 카르카스 몬스터 문서 기준의 첫 플레이 시험값이다. 종류별 값은 자식 BP에서 바꾼다.

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Health", meta=(ClampMin="1.0"))
	float MaxHealth = 100.0f;

	/** 대기·배회·소리 조사·복귀 중 속도. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Movement", meta=(ClampMin="1.0", Units="cm/s"))
	float WalkSpeed = 70.0f;
	/** 마지막 목격 위치에 도착해 주변을 수색할 때의 속도. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Movement", meta=(ClampMin="1.0", Units="cm/s"))
	float SearchSpeed = 150.0f;
	/** 보이는 표적을 쫓거나 공격할 때 속도. 플레이어 달리기(350)보다 빠르고 질주(500)보다 느리다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Movement", meta=(ClampMin="1.0", Units="cm/s"))
	float ChaseSpeed = 400.0f;

	/** 서 있을 때 좀비 캡슐 표면부터 플레이어 캡슐 표면까지 이 수평 거리 안이면 공격을 시작한다. 다가오는 중이면 준비 동작 동안 걸어갈 거리만큼 늘어난다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.0", Units="cm"))
	float AttackStartRange = 80.0f;
	/** 타격 순간 판정 거리. 캡슐 표면 기준이며 시작 거리보다 약간 길게 두어 제자리 회피만으로는 피하지 못하게 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.0", Units="cm"))
	float AttackReach = 120.0f;
	/** 타격 순간 바라보는 방향 기준 전체 각도. 준비 동작을 보고 옆으로 빠지면 벗어나는 폭이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="1.0", ClampMax="360.0", Units="deg"))
	float AttackAngleDegrees = 90.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.0"))
	float AttackDamage = 15.0f;
	/** 준비 동작 시작부터 타격까지. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.05", Units="s"))
	float WindupSeconds = 0.8f;
	/** 타격 뒤 다음 행동까지. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.0", Units="s"))
	float RecoverySeconds = 1.0f;
	/** 대상과의 높이 차이가 이보다 크면 공격하지 않고 맞지도 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.0", Units="cm"))
	float MaxAttackHeightDifference = 120.0f;
	/**
	 * 이미 쫓던 표적이 이 수평 거리(캡슐 표면 기준) 안에 가려지지 않고 있으면 시야각 밖(등 뒤)이어도 놓치지 않는다.
	 * 새 표적 발견에는 쓰지 않아 몰래 지나가는 플레이는 그대로 둔다. 0이면 끈다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sense", meta=(ClampMin="0.0", Units="cm"))
	float CloseAwarenessRange = 350.0f;
	/** 플레이어 총성을 듣는 거리. 총을 쏜 곳에서 이 거리 안이면 그곳을 조사한다. 벽은 소리를 막지 않는다. 0이면 듣지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sense", meta=(ClampMin="0.0", Units="cm"))
	float GunshotHearingRange = 3500.0f;
	/** 플레이어가 일으킨 폭발을 듣는 거리. 폭발한 곳에서 이 거리 안이면 그곳을 조사한다. 0이면 듣지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sense", meta=(ClampMin="0.0", Units="cm"))
	float ExplosionHearingRange = 5000.0f;
	/** 플레이어가 쏜 탄이 이 거리 안을 지나가거나 근처에 맞으면 총에 맞았을 때처럼 쏜 쪽을 경계해 수색한다. 0이면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sense", meta=(ClampMin="0.0", Units="cm"))
	float NearMissRange = 300.0f;
	/**
	 * 준비 동작 동안 표적을 따라가는 속도 배율(지금 이동 속도 기준). 추적 400이면 0.9에서 360.
	 * 플레이어 기본 이동(350)보다 빨라 질주(500)해야만 벗어난다. 기획: 준비 동작 후 근접 단타, 후딜이 끝나면 다시 따라붙는다 — 후딜에는 멈춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.0", ClampMax="1.0"))
	float AttackMoveSpeedScale = 0.9f;
	/** 공격하는 동안의 감속(cm/s²). 준비 시작 때 공격 이동 속도로 줄이고, 후딜에 관성처럼 밀리며 멈출 때 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="1.0"))
	float AttackBrakingDeceleration = 800.0f;
	/** 준비 동작 동안 표적 쪽으로 몸을 돌리는 속도(도/초). 느릴수록 가까이에서 옆으로 빠지기 쉽다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="1.0"))
	float AttackTurnRateDegrees = 180.0f;
	/**
	 * 공격 동작 목록. 준비를 시작할 때 서버가 하나를 무작위로 고르고(2개 이상이면 직전 동작은 피함) 모든 기기에서 재생한다.
	 * 휘두르는 순간이 준비 끝(타격 판정)에 오도록 시작 지점을 뒤로 옮기고, 준비 시간이 더 길면 처음부터 느리게 재생한다. 비우면 BP 이벤트만 보낸다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack")
	TArray<FPDZombieAttackAnim> AttackAnims;

	/** 배회 출발 전 제자리에서 돌아서는 속도(도/초). 제자리 회전 애니메이션이 없어 너무 빠르면 미끄러져 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Movement", meta=(ClampMin="1.0"))
	float TurnInPlaceDegreesPerSecond = 200.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Movement", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float TurnInPlaceMinAngle = 30.0f;

	/** 사망 래그돌을 마지막 피격 방향으로 미는 속도 변화(cm/s). 이 시간 안의 피격만 쓴다(DeathImpulseWindowSeconds). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation", meta=(ClampMin="0.0", Units="cm/s"))
	float DeathImpulseSpeed = 250.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation", meta=(ClampMin="0.0", Units="s"))
	float DeathImpulseWindowSeconds = 1.0f;

	/** 대기·배회·조사·수색·복귀 중 목소리. 반복하지 않는 소리는 끝난 뒤 VoiceRepeatDelay 범위에서 다시 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound")
	TObjectPtr<USoundBase> IdleVoice;
	/** 표적을 쫓거나 공격하거나 놓친 표적을 수색하는 동안 목소리(하울링). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound")
	TObjectPtr<USoundBase> ChaseVoice;
	/** 죽을 때 한 번 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound")
	TObjectPtr<USoundBase> DeathVoice;
	/** 흥분 목소리(추적·공격·수색 중 하울링) 볼륨 배율. 팩 큐 볼륨에 곱한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0"))
	float VoiceVolume = 0.5f;
	/** 대기 목소리(숨소리·신음) 볼륨 배율. 팩 큐 볼륨에 곱한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0"))
	float IdleVoiceVolume = 1.0f;
	/** 사망 목소리 볼륨 배율. 팩 큐 볼륨에 곱한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0"))
	float DeathVoiceVolume = 0.75f;
	/** 목소리 동시 재생 제한. 좀비가 많을 때 가까운 몇 마리만 들리게 한다. 비우면 제한하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound")
	TObjectPtr<USoundConcurrency> VoiceConcurrency;
	/** 반복하지 않는 목소리가 끝난 뒤 다시 낼 때까지 기다리는 최소·최대 시간(초). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0", Units="s"))
	float VoiceRepeatDelayMin = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0", Units="s"))
	float VoiceRepeatDelayMax = 6.0f;
	/** 흥분이 가라앉을 때 하울링을 줄이는 시간(초). 끝나면 대기 목소리를 시작한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0", Units="s"))
	float VoiceCalmFadeSeconds = 1.5f;
	/** 대기 목소리를 키우며 시작하는 시간(초). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0", Units="s"))
	float VoiceIdleFadeInSeconds = 1.0f;

	/** 원래 자리에 도착한 것으로 보는 거리. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Home", meta=(ClampMin="10.0", Units="cm"))
	float HomeAcceptanceRadius = 150.0f;
	/** 대기 중 원래 자리에서 이보다 멀어지면 복귀한다. StateTree 대기 태스크의 배회 반경보다 크게 둔다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie|Home", meta=(ClampMin="10.0", Units="cm"))
	float LeashRadius = 450.0f;

private:
	void ApplyMaxHealth();
	/** 휘두르는 순간이 준비 끝에 오게 하는 몽타주 시작 지점과 재생 속도. */
	void GetAttackMontageTiming(const FPDZombieAttackAnim& Anim, float& OutStartSeconds, float& OutPlayRate) const;
	/** 서버: 이번 공격 동작 순번. 2개 이상이면 직전 동작을 빼고 무작위로 고른다. */
	int32 PickAttackAnimIndex();
	/** 지금 공격의 동작(범위를 벗어나면 첫 동작, 비어 있으면 없음). */
	const FPDZombieAttackAnim* GetCurrentAttackAnim() const;
	/** 반복 동작을 한 번 휘두른 뒤 풀어 평소 자세로 돌린다. */
	void EndAttackMontage();
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void HandleDamaged(const FPDDamageEvent& Event);
	void FinishWindup();
	void FinishRecovery();
	/** 판정 방향(LockedDirection) 부채꼴 안에서 가려지지 않은 플레이어마다 한 번 피해를 준다. 맞힌 대상 수를 돌려준다. */
	int32 ApplyStrike();
	/** 이동 단계 속도에 공격 중 배율과 상태 이상 배율을 곱해 적용한다. */
	void ApplyWalkSpeed();
	bool IsValidAttackTarget(const AActor* Target) const;

public:
	/** 이미 쫓던 표적이 근접 감각 거리 안에 가려지지 않고 있으면 시야 방향과 관계없이 안다(등 뒤로 돌아가도 어그로 유지). */
	bool CanSenseCloseTarget(const AActor* Target) const;

private:
	/** 공격 시작 거리. 준비 동작 동안 표적과의 거리가 줄어들 만큼(좀비 공격 이동 속도 - 표적이 멀어지는 속도) 더한다. */
	float GetAttackStartDistance(const AActor* Target) const;
	bool HasClearLine(const AActor* Target) const;
	void SetAttackState(EPDZombieAttackPhase Phase, const FVector& LockedDirection);
	float GetServerTime() const;
	UFUNCTION()
	void OnRep_AttackState(const FPDZombieAttackState& PreviousState);
	void PresentAttackState(const FPDZombieAttackState& PreviousState);

	UPROPERTY(ReplicatedUsing=OnRep_AttackState)
	FPDZombieAttackState AttackState;

	UPROPERTY(Replicated)
	FPDZombieLookTarget LookTarget;
	UPROPERTY(Replicated)
	FPDZombieHitReaction HitReaction;
	UPROPERTY(Replicated)
	bool bSweepingSearchArea = false;
	/** 서버에서 피격 반응을 기록한다(밀리는 방향 = 공격 출처에서 멀어지는 쪽). */
	void RecordHitReaction(const AActor* Source);
	/** 사망 래그돌이 시작되면 최근 피격 방향으로 밀어 쓰러뜨린다(모든 기기). */
	void HandleRagdollStarted();

	/** 대기·추적 목소리. 각 기기에서 재생한다(전용 서버 제외). */
	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Sound", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UAudioComponent> VoiceAudio;
	/** 흥분 목소리를 낼지. 판단은 서버만 하므로 복제한다. */
	UPROPERTY(ReplicatedUsing=OnRep_VoiceAgitated)
	bool bVoiceAgitated = false;
	UFUNCTION()
	void OnRep_VoiceAgitated();
	/**
	 * 지금 상태에 맞는 목소리를 낸다. 같은 소리가 나오는 중이면 그대로 둔다.
	 * 흥분하면 하울링으로 바로 바꾸고, 가라앉으면 하울링을 줄인 뒤 대기 목소리를 키우며 시작한다.
	 */
	void UpdateVoice();
	/** 하울링을 줄이는 중이다. 끝나면(OnAudioFinished) 대기 목소리를 시작한다. */
	bool bVoiceFadingOut = false;
	UFUNCTION()
	void HandleVoiceFinished();
	void PlayDeathVoice();
	FTimerHandle VoiceTimer;

	FVector HomeLocation = FVector::ZeroVector;
	FTimerHandle AttackTimer;
	FTimerHandle AttackMontageEndTimer;
	int32 LastAttackAnimIndex = INDEX_NONE;
	FDelegateHandle DamagedHandle;
	/** 공격 전 이동 감속·이동 방향 회전 여부. 공격이 끝나면 되돌린다. 공격 중에는 Tick이 몸 방향을 정한다. */
	float MoveBrakingDeceleration = 0.0f;
	bool bMoveOrientsToMovement = true;
	/** 추적·수색·보행 중 고른 속도(배율 적용 전). */
	float PaceSpeed = 0.0f;
	/** 준비 동작 동안 몸을 돌려 바라볼 표적. 서버에서만 쓴다. */
	TWeakObjectPtr<AActor> AttackTarget;
	bool bHealthApplied = false;
	bool bDeathProcessed = false;
};
