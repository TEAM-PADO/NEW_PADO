#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDHunterCombatComponent.generated.h"

class APDHunterTrap;
class APDWorldItemActor;
class USoundBase;
/** Tracking~Recovery는 스나이퍼 순서다. Shotgun은 샷건을 겨누고 방아쇠를 당기는 동안이다(추적·고정·후딜 없음). */
UENUM(BlueprintType)
enum class EPDHunterAttackPhase : uint8 { Idle, Tracking, Locked, Firing, Recovery, Shotgun };

/** 공격 순서와 거리별 무기 선택만 제어한다. 발사·피해·탄창·재장전은 기존 공용 API를 사용한다. */
UCLASS()
class PADO_API UPDHunterCombatComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPDHunterCombatComponent();
	/** AttackRange는 스나이퍼 사거리다. 무기 전환은 샷건 진입 거리와 샷건 사거리를 나눠 판단한다. */
	void UpdateAttack(AActor* Target, bool bVisible, float DeltaSeconds, float AttackRange);
	void StopAttack();
	/**
	 * 덫 반응 사격 예약. 먼저 속박된 순서로 처리한다. 차례가 되면 그 플레이어를 우선 표적으로 삼고,
	 * 추적 없이 머리 위치로 1초 고정한 뒤 같은 덫에 묶여 있을 때만 쏜다. 진행 중인 덫 고정은 새 발동으로 초기화하지 않는다.
	 */
	void QueueTrapShot(APDHunterTrap& Trap);
	/** 덫 투척으로 공격을 멈춰도 되는지. 이미 시작한 고정 사격과 대기 중인 덫 반응 사격을 먼저 마친다. */
	bool CanPauseForThrow() const;
	/** Target이 지금 처리할 덫 반응 사격의 대상이다(고정 중이거나 대기열의 첫 유효 요청). 컨트롤러가 사격 위치 확보에 쓴다. */
	bool HasTrapShotFor(const AActor& Target) const;
	/** 지금 처리할 덫 반응 사격의 대상(고정 중인 덫, 없으면 대기열의 첫 유효 요청). 컨트롤러 표적 선정이 일반 점수보다 먼저 쓴다. */
	AActor* GetTrapShotTarget() const;
	void ClearTrapShots() { TrapShots.Reset(); }
	bool IsFixedShot() const { return Phase == EPDHunterAttackPhase::Locked || Phase == EPDHunterAttackPhase::Firing; }
	bool IsTracking() const { return Phase == EPDHunterAttackPhase::Tracking; }
	/** 아직 쏘지 않은 일반 고정 사격이고 덫 반응 요청이 기다린다. 덫 반응이 이 고정을 취소하고 먼저 쏜다. */
	bool IsLockYieldingToTrap() const { return Phase == EPDHunterAttackPhase::Locked && !bTrapShot && GetTrapShotTarget() != nullptr; }
	bool IsInRecoveryDelay() const;
	/** 샷건 교전이 한도(발 수·시간)로 끝났다는 신호를 한 번만 돌려준다. 컨트롤러가 이탈을 시작할 때 쓴다. */
	bool ConsumeShotgunBurstEnded();
	/** 스나이퍼가 실제로 발사돼 후딜이 시작됐다는 신호를 한 번만 돌려준다. 컨트롤러가 돌진을 판단할 때 쓴다. */
	bool ConsumeSniperShotFired();
	/** 샷건 교전이 끝난 뒤 샷건을 다시 꺼내지 않는 동안이다(거리와 상관없이 스나이퍼). */
	bool IsShotgunLockedOut() const;
	/**
	 * 샷건 한 발을 지금 쏴도 되는지. 공용 발사 반복이 발마다 사냥꾼 조준 상태(APDHunter::GetAimState)로 묻는다.
	 * 투척·무기 복귀 중이거나 몸이 조준점에서 ShotgunFireStopAngleDegrees 넘게 돌아가 있으면 거짓이다(그 발만 막고 간격은 유지된다).
	 */
	bool IsShotgunShotAllowed() const;
	/** 몸 정면(수평)과 현재 조준점(수평)의 사잇각이 MaxAngleDegrees 이하인지. 높이 차는 보지 않는다. */
	bool IsBodyFacingAim(float MaxAngleDegrees) const;
	bool GetShotView(FVector& Location, FRotator& Rotation) const;
	UFUNCTION(BlueprintPure, Category="Hunter|Attack") EPDHunterAttackPhase GetPhase() const { return Phase; }
	UFUNCTION(BlueprintPure, Category="Hunter|Attack") FVector GetAimPoint() const { return AimPoint; }
	/** GameState의 서버 시각 기준. 이후 ABP·소리 연결에서 남은 시간을 계산한다. */
	UFUNCTION(BlueprintPure, Category="Hunter|Attack") float GetPhaseEndServerTime() const { return PhaseEndServerTime; }
	/** 현재 프리셋은 0=샷건, 1=스나이퍼다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack") int32 ShotgunSlot = 0;
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack") int32 SniperSlot = 1;
	/** 스나이퍼에서 샷건으로 전환하는 거리. 샷건 사거리보다 크게 설정해도 사거리까지만 적용한다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="cm")) float ShotgunEquipRange = 800.f;
	/** 샷건을 든 상태에서 이 거리를 초과하면 스나이퍼로 전환한다. 실제 샷건 사거리와 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="cm")) float ShotgunRange = 1000.f;
	/** 스나이퍼 공격을 시작한 뒤(꺼내기 포함) 표적을 따라 조준하는 시간. 이 시간이 끝나야 조준을 고정한다(SniperLockSeconds). */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="s")) float SniperTrackSeconds = 1.5f;
	/** 스나이퍼 조준 방향을 고정한 뒤 발사를 시도하기까지의 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="s")) float SniperLockSeconds = 1.f;
	/** 덫에 속박된 표적에게 사용하는 고정 시간. 일반 스나이퍼 고정과 별도로 조정한다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="s")) float TrapLockSeconds = 0.3f;
	/** 스나이퍼 발사 후 다음 공격을 시작하기까지의 최소 대기 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="s")) float SniperRecoverySeconds = 2.5f;
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack") TObjectPtr<USoundBase> LockSound;
	/** 몸 정면과 조준점의 수평 사잇각이 이 이하일 때만 샷건 방아쇠를 누른다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack|Shotgun", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float ShotgunFireStartAngleDegrees = 15.f;
	/** 누르고 있는 동안 이 각을 넘으면 그 발을 막고 다음 판단에서 방아쇠를 놓는다. 시작 각보다 작으면 시작 각을 쓴다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack|Shotgun", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float ShotgunFireStopAngleDegrees = 30.f;
	/** 샷건 교전 한 번의 최대 실제 발사 수(탄창 1개). 닿으면 방아쇠를 놓고 이탈 신호를 낸다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack|Shotgun", meta=(ClampMin="1"))
	int32 ShotgunBurstShots = 6;
	/** 샷건 교전 한 번의 최대 시간. 샷건 단계에 처음 들어간 시각부터 센다(꺼내기·몸 정렬 포함). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack|Shotgun", meta=(ClampMin="0.1", Units="s"))
	float ShotgunBurstSeconds = 4.5f;
	/** 샷건 교전이 끝난 뒤 샷건을 다시 꺼내지 않는 시간. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack|Shotgun", meta=(ClampMin="0.0", Units="s"))
	float ShotgunLockoutSeconds = 3.f;
	/** 넣어 둔 무기(손에 없는 장착 무기)가 가득 차 있지 않으면 이 시간 뒤 동작 없이 탄창을 채운다. 그 전에 꺼내면 손에서 평소대로 재장전하고, 다시 넣으면 처음부터 센다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="s"))
	float HolsteredReloadSeconds = 2.f;
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
private:
	float ServerTime() const;
	void SetPhase(EPDHunterAttackPhase NewPhase, float Duration = 0.f);
	/** 사거리·시야가 맞으면 샷건을 들고 준비가 끝난 뒤 방아쇠를 누르고 있는다. 발 간격은 무기 정의가 정한다. */
	void UpdateShotgun(AActor& Target, bool bVisible);
	void ReleaseTrigger();
	/** 넣어 둔 무기의 자동 장전. 공격 판단마다(표적이 없어도) 부른다. */
	void UpdateHolsteredReload();
	/** 진행 중인 샷건 교전이 한도(발 수·시간)에 닿았다. */
	bool IsShotgunBurstOver() const;
	/** 한도로 끝난 샷건 교전 정리: 방아쇠를 놓고 재교전 금지를 시작하고 이탈 신호를 낸다. */
	void EndShotgunBurst();
	/** 샷건 교전 기록만 지운다(거리로 스나이퍼 복귀, 교전 표적 없음). 재교전 금지 시각은 그대로 둔다. */
	void ResetShotgunBurst();
	/** 현재 AimPoint로 발사 방향을 고정하고 발을 멈춘 뒤 고정음을 낸다. 일반·덫 반응 스나이퍼가 함께 쓴다. */
	/** bWarningSound가 false면 잠금 효과음을 내지 않는다(속박된 표적은 피할 수 없어 경고가 필요 없다). 대사는 낸다. */
	void LockAim(float LockSeconds, bool bWarningSound = true);
	/** 덫 반응 사격을 진행한다. 이번 판단을 덫 반응이 맡았으면 참이다. */
	bool UpdateTrapShot(AActor& Target, bool bVisible, float AttackRange);
	/** 아직 속박 중인 첫 대기 덫. 풀린 덫은 건너뛴다. */
	APDHunterTrap* GetNextTrapShot();
	/** 대기열에서 아직 속박 중인 첫 덫. 대기열을 고치지 않는다. */
	const APDHunterTrap* FindPendingTrap() const;
	/** 덫 반응 전에 기존 장착·재장전 API로 스나이퍼에 탄을 준비한다. 준비됐으면 참. */
	bool PrepareTrapSniper();
	void HandleShot(APDWorldItemActor* Item);
	UFUNCTION(NetMulticast, Reliable) void MulticastLockSound(float StartServerTime);
	UPROPERTY(Replicated) EPDHunterAttackPhase Phase = EPDHunterAttackPhase::Idle;
	UPROPERTY(Replicated) float PhaseEndServerTime = 0.f;
	UPROPERTY(Replicated) FVector AimPoint = FVector::ZeroVector;
	TWeakObjectPtr<AActor> AttackTarget;
	FName AimBone;
	TWeakObjectPtr<APDWorldItemActor> AttackWeapon;
	FRotator FixedRotation = FRotator::ZeroRotator;
	float LostSightSeconds = 0.f;
	float NextReloadAttempt = 0.f;
	/** 장착칸별 넣어 둔 무기가 채워지는 서버 시각. 손에 들거나 가득 차면 지운다. */
	TMap<int32, float> HolsteredRefillServerTimes;
	/** 스나이퍼 후딜이 끝나는 시각. 공격을 멈추거나 무기를 바꿔도 이 시각 전에는 새 공격을 시작하지 않는다. */
	float RecoveryEndServerTime = 0.f;
	/** 마지막 샷건 발 + 발 간격. 교체로 새로 든 샷건의 발사 준비가 초기화돼도 간격을 지킨다. */
	float NextShotgunShotServerTime = 0.f;
	bool bTriggerHeld = false;
	/** 샷건 교전 진행 중. 샷건 단계에 처음 들어갈 때 시작하고 한도·거리 복귀·표적 없음으로 끝난다. */
	bool bShotgunBurstActive = false;
	float ShotgunBurstStartServerTime = 0.f;
	int32 ShotgunBurstShotCount = 0;
	float ShotgunLockoutEndServerTime = 0.f;
	bool bShotgunBurstEndedSignal = false;
	bool bSniperShotSignal = false;
	FDelegateHandle ShotHandle;
	/** 차례를 기다리는 덫 반응 사격. */
	TArray<TWeakObjectPtr<APDHunterTrap>> TrapShots;
	/** 지금 고정 중인 덫 반응 사격의 덫. 고정 종료 시 같은 덫이 같은 표적을 붙잡고 있어야 쏜다. */
	TWeakObjectPtr<APDHunterTrap> LockedTrap;
	bool bTrapShot = false;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDHunterTargetPriorityTest;
	friend class FPDHunterShotgunGateTest;
	friend class FPDHunterTrapShotTest;
	friend class FPDHunterShotgunBurstTest;
	friend class FPDHunterHolsteredReloadTest;
	friend class FPDHunterChargeTest;
#endif
};
