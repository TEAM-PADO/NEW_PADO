// 포함 기능
// - 기존 AI 공통 기반의 체력·사망·래그돌·시체 루팅 상속
// - 종류별 밸런스 수치는 수치 에셋(Stats)에서 읽고, 에디터에서 고치면 PIE 중에도 바로 다시 적용
// - 최대 체력·보행/추적 속도 적용과 원래 자리 기억
// - 성능: 공격 중에만 액터 틱, 화면 밖 먼 좀비는 몽타주만 갱신, URO 보간 프레임에는 물리 뼈 갱신 생략
// - 근접 공격: 준비 시작 시 방향 고정 → 준비 종료 순간 전방 부채꼴 판정(대상별 1회 피해) → 후딜
// - 돌 던지기(투척 좀비): 못 닿는 높이나 먼 표적에게 서서 준비 → 준비 종료 순간의 표적 위치로 포물선 투사체 → 후딜·재사용 대기
// - 공격 상태 복제와 공격 동작·BP 이벤트
// - 목소리: 대기·추적(복제되는 추적 여부)·사망 소리를 각 기기에서 재생
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/PDAICharacterBase.h"
#include "PADO/AI/Zombie/PDZombieStatsData.h"
#include "PADO/AI/Zombie/Enum/PDZombieRole.h"
#include "PADO/AI/Zombie/Struct/PDZombieAnimTypes.h"
#include "PADO/AI/Zombie/Struct/PDZombieAttackState.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDZombie.generated.h"

class APDZombie;
class APDZombieProjectile;
class UAnimMontage;
class UAnimSequence;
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
	/**
	 * 이 개체만 수치 에셋 최대 체력에 곱할 배율(서버). BeginPlay에서 체력을 채우므로 지연 스폰(SpawnActorDeferred) 뒤 FinishSpawning 전에 정한다.
	 * 같은 BP를 쓰는 다른 좀비는 바꾸지 않고 한 출처(옥토 천장 낙하 등)만 약하게 할 때 쓴다. 기본 1.
	 */
	void SetSpawnHealthScale(float Scale) { SpawnHealthScale = FMath::Max(Scale, 0.01f); }
	float GetSpawnHealthScale() const { return SpawnHealthScale; }
	/** 착지 속도에 따른 공통 낙하 피해. 천장에서 떨어지는 좀비(UPDZombieThrownComponent::StartFall)가 착지해 일어날 때까지 끈다. */
	bool IsFallDamageEnabled() const { return bEnableFallDamage; }
	void SetFallDamageEnabled(const bool bEnabled) { bEnableFallDamage = bEnabled; }
	bool IsAtHome() const;

	/** 이 좀비의 종류별 수치. BP에 에셋이 없으면 코드 기본값(일반 좀비)을 쓴다. 값은 쓸 때마다 읽어 에디터 수정이 바로 반영된다. */
	const UPDZombieStatsData& GetStats() const;
	float GetHomeAcceptanceRadius() const { return GetStats().HomeAcceptanceRadius; }
	float GetLeashRadius() const { return GetStats().LeashRadius; }
	float GetAttackStartRange() const { return GetStats().AttackStartRange; }
	float GetGunshotHearingRange() const { return GetStats().GunshotHearingRange; }
	float GetExplosionHearingRange() const { return GetStats().ExplosionHearingRange; }
	float GetNearMissRange() const { return GetStats().NearMissRange; }
	float GetSightRadius() const { return GetStats().SightRadius; }
	float GetLoseSightRadius() const { return GetStats().GetLoseSightRadius(); }
	float GetPeripheralVisionAngleDegrees() const { return GetStats().PeripheralVisionAngleDegrees; }
	float GetHearingRange() const { return GetStats().HearingRange; }
	float GetSprintFootstepHearingRange() const { return GetStats().SprintFootstepHearingRange; }
	float GetRunFootstepHearingRange() const { return GetStats().RunFootstepHearingRange; }
	float GetWalkFootstepHearingRange() const { return GetStats().WalkFootstepHearingRange; }
	float GetCrouchFootstepHearingRange() const { return GetStats().CrouchFootstepHearingRange; }
	float GetFootstepRehearSeconds() const { return GetStats().FootstepRehearSeconds; }
	float GetFootstepOccludedRangeScale() const { return GetStats().FootstepOccludedRangeScale; }
	float GetUnreachableTauntSeconds() const { return GetStats().UnreachableTauntSeconds; }
	float GetUnreachableIgnoreSeconds() const { return GetStats().UnreachableIgnoreSeconds; }
	float GetUnreachableResumeDistance() const { return GetStats().UnreachableResumeDistance; }

	/** 추적·수색·소리 조사·보행 속도를 적용한다. 추적 > 수색 > 소리 조사 > 보행 순으로 우선한다. */
	void SetMovementPace(bool bChasing, bool bSearching = false, bool bInvestigating = false);
	/** 서버에서 흥분(추적·공격·수색 중) 목소리를 낼지 정한다. 시야를 놓쳐도 수색이 끝날 때까지 유지한다. */
	void SetVoiceAgitated(bool bAgitated);
	bool IsVoiceAgitated() const { return bVoiceAgitated; }

	/** 좀비 캡슐 표면부터 대상 캡슐 표면까지의 수평 거리. */
	float GetSurfaceDistance2D(const AActor* Other) const;

	/** 서버에서 지금 이 표적에게 공격을 시작할 수 있는지. 사거리·높이·가림·활동 가능 여부를 본다. */
	bool CanStartAttack(const AActor* Target) const;
	/** 준비를 시작한다. 준비 동안 표적 쪽으로 천천히 돌고, 타격 순간 바라보는 방향으로 판정한다. 시작하지 못하면 false. */
	bool StartAttack(AActor* Target);
	/** 투척 좀비: 이 표적이 던질 수 있는 곳에 있다(최대 거리 안, 손에서 표적까지 열림, 못 닿는 높이거나 최소 거리 밖). 재사용 대기는 보지 않는다. */
	bool CanThrowAt(const AActor* Target) const;
	/** 현재/예상 위치에서 투척 사거리에 드는지와 예상 위치에서 조준선이 열리는지 검사한다. */
	bool IsInThrowRange(const AActor* Target, const FVector& Position) const;
	bool CanThrowFrom(const AActor* Target, const FVector& Position) const;
	/** 투척 좀비: 근접 공격이 닿지 않는 높이의 표적을 지금 자리에서 던질 수 있다. 쫓아가면 시야를 잃으므로 그 자리를 지키며 던진다. */
	bool ShouldHoldToThrow(const AActor* Target) const;
	/** 서버에서 지금 이 표적에게 돌 던지기를 시작할 수 있는지(CanThrowAt + 재사용 대기·활동 가능). */
	bool CanStartThrow(const AActor* Target) const;
	/**
	 * 던지기 준비를 시작한다. 준비 동안 서서 표적 쪽으로 돌고, 끝나는 순간의 표적 위치로 돌을 던진다.
	 * bAllowWhileMoving(추적 태스크)이고 걷는 중이면(ShouldThrowWhileMoving) 멈추지 않고 걸으며 던진다.
	 */
	bool StartThrow(AActor* Target, bool bAllowWhileMoving = false);
	/** 투척 좀비가 지금 걷고 있어 던지기를 시작하면 멈추지 않고 걸으며 던진다(스탯 '걸으며 던지기'). */
	bool ShouldThrowWhileMoving() const;
	/** 걸으며 던지는 중이다. 이동은 추적 태스크가 이어 가고 공격 상태로 넘어가지 않는다. */
	bool IsThrowingWhileMoving() const { return IsAttacking() && AttackState.bThrow && AttackState.bWhileMoving; }
	/**
	 * 걸으며 던질 때 몸이 볼 방향(yaw, 도). 표적 쪽(TargetYaw)으로 돌되 가는 방향(MoveYaw)에서 MaxStrafeDegrees까지만 돈다.
	 * 이동 블렌드스페이스에 옆걸음이 없어 몸을 표적으로 다 돌리면 발이 미끄러진다. 남은 각도는 애님이 가슴을 돌린다.
	 */
	static float ComputeWalkingThrowYaw(float MoveYaw, float TargetYaw, float MaxStrafeDegrees);
	/**
	 * Start에서 End로 Speed 속도의 낮은 포물선으로 던질 때의 처음 속도. 닿지 않으면 false.
	 * GravityZ는 월드 중력(음수, cm/s²)이다.
	 */
	static bool ComputeThrowVelocity(const FVector& Start, const FVector& End, float Speed, float GravityZ, FVector& OutVelocity);
	/**
	 * 던지기 동작을 느리게 늘이지 않고 원래 속도로 재생하기 위한 시작 시점. 손을 놓는 순간(StrikeSeconds)이 준비 끝에 오도록,
	 * 준비 시간이 더 길면 그 차이만큼 늦게 시작한다(OutDelay, 그동안은 동작 없이 돌아선다). 이미 그 시점을 지났으면(늦게 받은 클라이언트)
	 * 지난 만큼 건너뛴 위치(OutStartSeconds)에서 바로 시작한다. ElapsedSeconds는 준비를 시작한 뒤 지난 시간이다.
	 */
	static void ComputeThrowMontageStart(float WindupSeconds, float StrikeSeconds, float ElapsedSeconds, float& OutDelay, float& OutStartSeconds);
	/** 준비·후딜 중이다. */
	bool IsAttacking() const { return AttackState.Phase != EPDZombieAttackPhase::None; }
	/** 사망·행동 정지 때 진행 중인 공격과 예약 타격을 지운다. */
	void CancelAttack();
	/** 지금 공격의 동작(범위를 벗어나면 첫 동작, 비어 있으면 없음). 애님 인스턴스가 던지기 자세 시점을 읽는다. */
	const FPDZombieAttackAnim* GetCurrentAttackAnim() const;

	UFUNCTION(BlueprintPure, Category="PADO|Zombie|Attack")
	const FPDZombieAttackState& GetAttackState() const { return AttackState; }

	/** 몸 방향에서 이 수평 방향까지의 각도(도, 0~180). */
	float GetYawDeltaTo(const FVector& Direction) const;
	/** 서버: 제자리에서 이 수평 방향으로 한 프레임만큼 돈다(TurnInPlaceDegreesPerSecond). 다 돌았으면 true. */
	bool TurnInPlaceStep(const FVector& Direction, float DeltaSeconds);
	/** 걷기 전에 먼저 돌아설 최소 각도. 이보다 작으면 걸으면서 돈다. */
	float GetTurnInPlaceMinAngle() const { return GetStats().TurnInPlaceMinAngle; }

	/**
	 * 서버: 제자리에서 이 수평 방향으로 회전 동작을 재생하며 돈다(발을 떼고 딛는다). 서버가 동작의 루트 회전 곡선대로 몸을 돌린다.
	 * 돌 각도가 TurnAnimMinAngle보다 작거나 맞는 동작이 없으면 false(호출자가 TurnInPlaceStep으로 돈다).
	 * MaxSeconds가 0보다 크면 그 시간 안에 거의 다 돌도록 동작을 빠르게 재생한다(0이면 TurnAnimMaxSeconds).
	 */
	bool StartTurn(const FVector& Direction, float MaxSeconds = 0.0f);
	/** 회전 동작으로 도는 중이다(몸이 다 돌 때까지. 동작의 마무리 자세는 그 뒤에도 이어질 수 있다). */
	bool IsTurning() const { return TurnState.bActive; }
	void CancelTurn();
	/** 이 기기에서 재생 중인 회전 동작(없으면 null). 걷기 시작하면 애님 인스턴스가 풀어 준다. */
	UAnimMontage* GetTurnMontage() const { return TurnMontage.Get(); }
	/** 돌 각도(도, 오른쪽 +)에 가장 가까운 같은 방향 회전 동작의 순번. ClipAngles는 동작별 회전 각도. 없으면 INDEX_NONE. */
	static int32 PickTurnAnim(const TArray<float>& ClipAngles, float DeltaYaw);

	/** 서버에서 바라볼 대상을 정한다(컨트롤러 판단 때). 바뀔 때만 복제된다. */
	void SetLookTarget(AActor* Actor, const FVector& Location, bool bActive);
	const FPDZombieLookTarget& GetLookTarget() const { return LookTarget; }
	bool IsSweepingSearchArea() const { return bSweepingSearchArea; }
	/** 다른 좀비를 손에 들고 있다(엘리트). 애님 인스턴스가 들고 이동하는 블렌드스페이스로 바꾸는 데 쓴다. */
	virtual bool IsCarryingZombie() const { return false; }
	/** 애니메이션이 머리를 돌릴 월드 위치. 바라볼 대상이 없으면 false. 표적이면 표적의 눈높이. */
	bool GetLookAtLocation(FVector& OutLocation) const;
	const FPDZombieHitReaction& GetHitReaction() const { return HitReaction; }

	UPROPERTY(BlueprintAssignable, Category="PADO|Zombie")
	FPDZombieDiedSignature OnZombieDied;

protected:
	virtual float GetStatsHealthMultiplier() const { return 1.0f; }
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDZombieAttackTest;
	friend class FPDZombieDecisionTest;
	friend class FPDZombieAnimTest;
	friend class FPDZombieBalanceTest;
	friend class FPDZombieThrowTest;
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

	/** 종류별 밸런스 수치 에셋(일반 DA_ZombieStats_Normal, 방해 DA_ZombieStats_Disruptor). 비우면 코드 기본값(일반 좀비). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Zombie")
	TObjectPtr<UPDZombieStatsData> Stats;

	// 아래는 연출 값이다(해당 애니메이션·사운드 에셋과 함께 둔다). 밸런스 수치는 Stats 에셋에 있다.

	/**
	 * 공격 동작 목록. 준비를 시작할 때 서버가 하나를 무작위로 고르고(2개 이상이면 직전 동작은 피함) 모든 기기에서 재생한다.
	 * 휘두르는 순간이 준비 끝(타격 판정)에 오도록 시작 지점을 뒤로 옮기고, 준비 시간이 더 길면 처음부터 느리게 재생한다. 비우면 BP 이벤트만 보낸다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack")
	TArray<FPDZombieAttackAnim> AttackAnims;

	/** 돌 던지기 동작 목록(투척 좀비). 손을 놓는 순간을 StrikeSeconds에 넣는다. 비우면 공격 동작 목록을 대신 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack")
	TArray<FPDZombieAttackAnim> ThrowAnims;
	/** 던지는 돌(투척 좀비). 비우면 기본 투사체(임시 외형)를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack")
	TSubclassOf<APDZombieProjectile> ProjectileClass;
	/**
	 * 후딜 최소 시간. 수치 에셋의 후딜(근접·던지기)이 이보다 짧아도 이만큼은 후딜 상태로 둔다.
	 * 한 프레임에 준비 → 후딜 → 끝이 되면 클라이언트는 준비 → 끝만 받아 끊긴 공격으로 보고 휘두르던 동작을 멈춘다. 0이면 보정하지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Attack", meta=(ClampMin="0.0", Units="s"))
	float MinAttackRecoverySeconds = 0.1f;

	/**
	 * 제자리 회전 동작 목록(좌·우 45°·90°·135°·180°). 각 동작의 회전 각도와 걸리는 시간은 루트 회전에서 읽는다.
	 * 루트 고정(Force Root Lock)으로 다리만 제자리에서 딛고, 몸은 서버가 같은 곡선으로 돌린다. 비우면 회전 동작 없이 돈다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation")
	TArray<TObjectPtr<UAnimSequence>> TurnAnims;
	/** 회전 동작을 재생할 애님 BP 슬롯(다리 쪽, 상하체 섞기 전). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation")
	FName TurnSlotName = TEXT("LowerBody");
	/** 돌 각도가 이보다 작으면 회전 동작을 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation", meta=(ClampMin="0.0", Units="deg"))
	float TurnAnimMinAngle = 30.0f;
	/** 몸이 거의 다 도는 데 걸리는 최대 시간. 더 오래 걸리는 동작은 빠르게 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation", meta=(ClampMin="0.1", Units="s"))
	float TurnAnimMaxSeconds = 0.9f;
	/** 회전 동작의 최대 재생 속도. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation", meta=(ClampMin="1.0"))
	float TurnAnimMaxPlayRate = 2.0f;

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
	/** 발견했을 때 고함(하울링)을 키우는 시간(초). 바로 들려야 해서 딸깍 소리만 막을 만큼 짧게. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0", Units="s"))
	float VoiceAlertFadeInSeconds = 0.1f;
	/**
	 * 목소리가 끊긴 채 남지 않게 다시 확인하는 간격(좀비마다 첫 확인 시점을 흩뜨린다). 동시 재생 제한에 밀려 시작조차 못 한 소리는
	 * 재생 종료 알림이 오지 않아 다음 목소리가 예약되지 않는다. 살아 있고 아무 소리도 나지 않으면 지금 상태의 목소리를 다시 낸다. 0이면 끈다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Sound", meta=(ClampMin="0.0", Units="s"))
	float VoiceRetrySeconds = 3.0f;

private:
	void ApplyMaxHealth();
	/** 휘두르는 순간이 준비 끝에 오게 하는 몽타주 시작 지점과 재생 속도. */
	void GetAttackMontageTiming(const FPDZombieAttackAnim& Anim, float& OutStartSeconds, float& OutPlayRate) const;
	/** 서버: 이번 공격 동작 순번(동작이 Count개). 2개 이상이면 직전 동작을 빼고 무작위로 고른다. */
	int32 PickAttackAnimIndex(int32 Count);
	/** 지금 공격(근접·던지기)의 동작 목록. 던지기 목록이 비어 있으면 공격 동작 목록. */
	const TArray<FPDZombieAttackAnim>& GetCurrentAttackAnims() const;
	/** 지금 공격(근접·던지기)의 준비 시간. */
	float GetCurrentWindupSeconds() const;
	/** 준비를 시작하기 전 시야 검사와 손이 없는 모델에서 사용하는 기준 위치. */
	FVector GetThrowOrigin() const;
	FVector GetThrowOrigin(const FVector& Position, const FVector& Forward) const;
	bool HasClearThrowLine(const AActor& Target, const FVector& Position, const FVector& Origin) const;
	/** 서버: 지금 표적 위치로 돌을 던진다. 닿지 않거나 표적이 없으면 던지지 않는다. */
	void ThrowProjectile();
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
	UPROPERTY(ReplicatedUsing=OnRep_TurnState)
	FPDZombieTurnState TurnState;
	UFUNCTION()
	void OnRep_TurnState();
	/** 회전 동작을 이 기기에서 재생한다(전용 서버 제외). 늦게 받았으면 지난 만큼 건너뛴다. */
	void PresentTurnState();
	/** 서버: 회전 동작의 루트 회전 곡선을 따라 몸을 돌린다. 다 돌면 끝낸다. */
	void TickTurn();
	/** 회전 동작 하나의 루트 회전(1/30초 간격 누적 각도), 전체 각도, 거의 다 도는 시각·다 도는 시각. 동작 에셋에만 달려 모든 좀비가 나눠 쓴다. */
	struct FTurnClip
	{
		TArray<float> Yaw;
		float Angle = 0.0f;
		float MostlyTurnedSeconds = 0.0f;
		float TurnedSeconds = 0.0f;
	};
	/** TurnAnims 순서대로 각 동작의 루트 회전(서버). 처음 쓸 때 공유 결과를 받아 둔다(GetSharedTurnClip). */
	const TArray<TSharedRef<const FTurnClip>>& GetTurnClips();
	/**
	 * 동작 하나의 루트 회전을 프로세스에서 한 번만 읽는다. 동작 에셋을 약한 키로 공유해 두므로 에셋을 다시 불러오면 새로 읽는다.
	 * 동작이 비었으면 빈 결과(각도 0 → 회전 동작으로 쓰지 않음).
	 */
	static TSharedRef<const FTurnClip> GetSharedTurnClip(const UAnimSequence* Anim);
	TArray<TSharedRef<const FTurnClip>> TurnClips;
	bool bTurnClipsCached = false;
	TWeakObjectPtr<UAnimMontage> TurnMontage;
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
	/**
	 * 목소리 컴포넌트 설정(동시 재생 제한·재생 종료 알림·볼륨)을 소리를 내기 전에 한 번 한다. 여러 번 불러도 된다.
	 * 클라이언트는 복제된 흥분 상태(OnRep)가 BeginPlay보다 먼저 와 하울링을 낼 수 있어 UpdateVoice에서도 부른다.
	 */
	void EnsureVoiceSetup();
	bool bVoiceSetUp = false;
	/** 하울링을 줄이는 중이다. 끝나면(OnAudioFinished) 대기 목소리를 시작한다. */
	bool bVoiceFadingOut = false;
	UFUNCTION()
	void HandleVoiceFinished();
	void PlayDeathVoice();
	/** VoiceRetrySeconds마다: 살아 있고 줄이는 중·다음 목소리 예약이 없는데 아무 소리도 나지 않으면 다시 낸다(시작하지 못한 소리 복구). */
	void RetryVoice();
	FTimerHandle VoiceTimer;
	FTimerHandle VoiceRetryTimer;

	FVector HomeLocation = FVector::ZeroVector;
	FTimerHandle AttackTimer;
	/** 화면 밖 애니메이션 갱신 방식을 듣는 위치와의 거리로 정한다(비전용 서버·클라이언트, 0.5초마다). */
	void UpdateOffscreenAnimation();
	/** 듣는 위치에서 화면 밖 애니메이션 갱신 거리 안이면 자세까지, 밖이면 몽타주만 갱신한다. */
	void ApplyOffscreenAnimation(const FVector& Listener);
	FTimerHandle OffscreenAnimationTimer;
	FTimerHandle AttackMontageEndTimer;
	/** 던지기 동작을 늦게 시작할 때 쓰는 예약(준비 초반은 동작 없이 표적 쪽으로 돌아선다). */
	FTimerHandle AttackMontageStartTimer;
	/** 지금 공격의 동작을 이 위치·속도로 재생하고, 풀 시각이 정해져 있으면 그때 풀도록 예약한다. 공격이 끊겼으면 재생하지 않는다. */
	void PlayAttackMontage(float StartSeconds, float PlayRate);
	int32 LastAttackAnimIndex = INDEX_NONE;
	FDelegateHandle DamagedHandle;
	/** 공격 전 이동 감속·이동 방향 회전 여부. 공격이 끝나면 되돌린다. 공격 중에는 Tick이 몸 방향을 정한다. */
	float MoveBrakingDeceleration = 0.0f;
	bool bMoveOrientsToMovement = true;
	/** 추적·수색·소리 조사·보행 중 고른 이동 단계. 속도는 적용할 때마다 수치 에셋에서 읽는다. */
	enum class EPace : uint8 { Walk, Investigate, Search, Chase };
	EPace Pace = EPace::Walk;
	float GetPaceSpeed() const;
#if WITH_EDITOR
	/** 에디터에서 수치 에셋이 바뀌면 최대 체력(비율 유지)·이동 속도를 다시 적용한다(서버). */
	void HandleStatsEdited(const UPDZombieStatsData& Edited);
	FDelegateHandle StatsEditedHandle;
#endif
	/** 준비 동작 동안 몸을 돌려 바라볼 표적. 서버에서만 쓴다. */
	TWeakObjectPtr<AActor> AttackTarget;
	/** 서버: 이 시각 전에는 다시 던지지 않는다. */
	float NextThrowTime = 0.0f;
	/** SetSpawnHealthScale. 수치 에셋 최대 체력에 곱한다. */
	float SpawnHealthScale = 1.0f;
	bool bHealthApplied = false;
	bool bDeathProcessed = false;
};
