#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDHunterCombatComponent.generated.h"

class APDWorldItemActor;
class USoundBase;
UENUM(BlueprintType)
enum class EPDHunterAttackPhase : uint8 { Idle, Tracking, Locked, Firing, Recovery };

/** 공격 순서만 제어한다. 발사·피해·탄창·재장전은 기존 공용 API를 사용한다. */
UCLASS()
class PADO_API UPDHunterCombatComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPDHunterCombatComponent();
	void UpdateAttack(AActor* Target, bool bVisible, float DeltaSeconds, float AttackRange);
	void StopAttack();
	bool IsFixedShot() const { return Phase == EPDHunterAttackPhase::Locked || Phase == EPDHunterAttackPhase::Firing; }
	bool IsTracking() const { return Phase == EPDHunterAttackPhase::Tracking; }
	bool GetShotView(FVector& Location, FRotator& Rotation) const;
	UFUNCTION(BlueprintPure, Category="Hunter|Attack") EPDHunterAttackPhase GetPhase() const { return Phase; }
	UFUNCTION(BlueprintPure, Category="Hunter|Attack") FVector GetAimPoint() const { return AimPoint; }
	/** GameState의 서버 시각 기준. 이후 ABP·소리 연결에서 남은 시간을 계산한다. */
	UFUNCTION(BlueprintPure, Category="Hunter|Attack") float GetPhaseEndServerTime() const { return PhaseEndServerTime; }
	/** 현재 프리셋은 0=샷건, 1=스나이퍼다. */
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack") int32 SniperSlot = 1;
	UPROPERTY(EditDefaultsOnly, Category="Hunter|Attack") TObjectPtr<USoundBase> LockSound;
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
private:
	float ServerTime() const;
	void SetPhase(EPDHunterAttackPhase NewPhase, float Duration = 0.f);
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
	FDelegateHandle ShotHandle;
};
