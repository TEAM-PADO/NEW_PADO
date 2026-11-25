#pragma once

#include "Abilities/GameplayAbility.h"
#include "AITypes.h"
#include "Components/ActorComponent.h"
#include "PADO/Character/Enum/PDLifeState.h"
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
	/** Server: the flame ability currently sets the boss's speed (the raiders' reaction run stays off meanwhile). */
	bool IsMoveSpeedOverridden() const { return bMoveSpeedOverridden; }
	void SetMoveSpeedOverridden(bool bOverridden) { bMoveSpeedOverridden = bOverridden; }
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void OnRep_FlameStartTime();
	UFUNCTION()
	void OnRep_Taunt();
	UFUNCTION()
	void OnRep_BackupCall();
	/** On every machine: the boss went down, so its voices stop (the flame stops with the ability). */
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void UpdateAttackLaugh(float Elapsed);
	UAudioComponent* CreateVoiceAudio(FName Name, USoundBase* Sound) const;
	/** Puts the voice on the visible body's head if it was created before the body was ready. */
	void AttachVoiceToHead(UAudioComponent& Audio) const;
	void SetVoiceAttenuation(UAudioComponent& Audio, float FullVolumeRadius, float FalloffDistance) const;

	/** Length of the taunt animation the ABP plays through GetTauntPlaybackPosition (must match the asset). */
	UPROPERTY(EditAnywhere, Category="Flamethrower", meta=(ClampMin="0.1", Units="s"))
	float TauntAnimationLength = 3.0f;

	bool bMoveSpeedOverridden = false;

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
	/** In range but the flame cannot reach the target (too close, low cover): back off, step aside or close in. */
	void SeekFlameLine(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Target, double Now);
	bool RequestMove(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, FVector Goal,
		float AcceptanceRadius, bool bAllowPartialPath);
	/** Sets the boss's speed during the attack through the move speed attribute (like the raiders' reaction run), so
	 *  StateTree tasks that save and restore the walking speed in between keep their own values. Speed 0 = stand still. */
	void SetAttackMoveSpeed(float Speed);
	void RestoreMoveSpeed();
	void StopApproach();
	bool CanReach(const APDRangedEnemy& Enemy, const AActor& Target, const UParticleSystemComponent& Muzzle) const;
	void ApplyPulse(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const UParticleSystemComponent& Muzzle) const;

public:
	/** Server time of the next damage pulse after one at PulseTime: kept on the pulse schedule (no drift from the update
	 *  timer's lateness), and resynced instead of catching up after a long hitch. */
	static double GetNextPulseTime(double Scheduled, double Now, float Interval, float UpdateStep);

private:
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
	/** Move speed attribute base and walking speed before the attack changed the speed. */
	TOptional<float> SavedMoveSpeedBase;
	float SavedWalkSpeed = 0.0f;
	float SavedSpeedScale = 1.0f;
	FVector LastAimLocation = FVector::ZeroVector;
	float StrafeSide = 1.0f;
};
