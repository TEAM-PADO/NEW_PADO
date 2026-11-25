#pragma once

#include "Abilities/GameplayAbility.h"
#include "AITypes.h"
#include "Components/ActorComponent.h"
#include "PDRaiderStatsData.h"
#include "TimerManager.h"
#include "PDRaiderFlameAbility.generated.h"

class APDRangedEnemy;
class APDRangedEnemyController;
class UAudioComponent;
class UParticleSystemComponent;
class USoundBase;

/** Replicates the boss's flame and taunt presentation. */
UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDRaiderFlameState : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDRaiderFlameState();
	UParticleSystemComponent* GetMuzzle() const;
	void SetFlameActive(bool bActive);
	void SetTauntDuration(float Duration);
	bool IsCommittedAttack() const;
	float GetAttackStartRange() const;
	UFUNCTION(BlueprintPure, Category="Raider|Flamethrower")
	static float GetTauntPlaybackPosition(const AActor* Raider);
	/** Server: shouts for backup on every client, at most once per Cooldown. Returns true when the shout played. */
	bool TryCallBackup(float Cooldown);
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UFUNCTION()
	void OnRep_FlameStartTime();
	UFUNCTION()
	void OnRep_Taunt();
	UFUNCTION()
	void OnRep_BackupCall();
	void UpdateAttackLaugh(float Elapsed);
	UAudioComponent* CreateVoiceAudio(FName Name, USoundBase* Sound) const;

	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> FlameSound;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> FlameAudio;
	UPROPERTY(ReplicatedUsing=OnRep_FlameStartTime)
	double FlameStartTime = -1.0;
	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> AttackLaughSound;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AttackLaughAudio;
	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> TauntSound;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> TauntAudio;
	UPROPERTY(ReplicatedUsing=OnRep_Taunt)
	FVector2D TauntStartAndDuration = FVector2D::ZeroVector;

	/** Shout when the boss calls the zone's raiders for backup. Empty = the taunt voice. */
	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> BackupCallSound;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> BackupCallAudio;

	/** Server time of the last backup shout, -1 = none yet. */
	UPROPERTY(ReplicatedUsing=OnRep_BackupCall)
	double BackupCallTime = -1.0;
};

UCLASS()
class PADO_API UPDRaiderFlameAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UPDRaiderFlameAbility();

protected:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	enum class EPhase : uint8 { Waiting, Windup, Firing, Recovery, Reposition };

	void UpdateAttack();
	void HandleCoverHold(bool bHold);
	void SetPhase(EPhase NextPhase, double Until = 0.0);
	void Approach(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Target, double Now);
	void Advance(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, double Now);
	bool RequestMove(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, FVector Goal,
		float AcceptanceRadius, bool bAllowPartialPath);
	void RestoreMoveSpeed();
	void StopApproach();
	bool CanReach(const APDRangedEnemy& Enemy, const AActor& Target, const UParticleSystemComponent& Muzzle) const;
	void ApplyPulse(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const UParticleSystemComponent& Muzzle) const;

	TWeakObjectPtr<APDRangedEnemy> OwnerEnemy;
	TWeakObjectPtr<UPDRaiderFlameState> FlameState;
	TWeakObjectPtr<APDRangedEnemyController> MovingController;
	FAIRequestID ApproachRequest;
	FDelegateHandle CoverHoldHandle;
	FTimerHandle UpdateTimer;
	FPDRaiderFlameStats Tuning;
	EPhase Phase = EPhase::Waiting;
	double PhaseEnd = 0.0;
	double NextPulse = 0.0;
	double NextApproach = 0.0;
	TOptional<float> SavedMoveSpeed;
	FVector LastAimLocation = FVector::ZeroVector;
	float StrafeSide = 1.0f;
};
