#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDHunterCombatComponent.generated.h"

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
	bool IsFixedShot() const { return Phase == EPDHunterAttackPhase::Locked || Phase == EPDHunterAttackPhase::Firing; }
	bool IsTracking() const { return Phase == EPDHunterAttackPhase::Tracking; }
	bool IsInRecoveryDelay() const;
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
	/** 스나이퍼 발사 후 다음 공격을 시작하기까지의 최소 대기 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack", meta=(ClampMin="0.0", Units="s")) float SniperRecoverySeconds = 2.5f;
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack") TObjectPtr<USoundBase> LockSound;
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
};
