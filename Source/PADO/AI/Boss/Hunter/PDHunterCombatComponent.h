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
	bool IsInRecoveryDelay() const;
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
	/** 현재 AimPoint로 발사 방향을 고정하고 발을 멈춘 뒤 고정음을 낸다. 일반·덫 반응 스나이퍼가 함께 쓴다. */
	void LockAim(float LockSeconds);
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
	/** 스나이퍼 후딜이 끝나는 시각. 공격을 멈추거나 무기를 바꿔도 이 시각 전에는 새 공격을 시작하지 않는다. */
	float RecoveryEndServerTime = 0.f;
	/** 마지막 샷건 발 + 발 간격. 교체로 새로 든 샷건의 발사 준비가 초기화돼도 간격을 지킨다. */
	float NextShotgunShotServerTime = 0.f;
	bool bTriggerHeld = false;
	FDelegateHandle ShotHandle;
	/** 차례를 기다리는 덫 반응 사격. */
	TArray<TWeakObjectPtr<APDHunterTrap>> TrapShots;
	/** 지금 고정 중인 덫 반응 사격의 덫. 고정 종료 시 같은 덫이 같은 표적을 붙잡고 있어야 쏜다. */
	TWeakObjectPtr<APDHunterTrap> LockedTrap;
	bool bTrapShot = false;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDHunterTargetPriorityTest;
	friend class FPDHunterShotgunGateTest;
#endif
};
