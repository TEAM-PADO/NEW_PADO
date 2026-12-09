#pragma once
#include "CoreMinimal.h"
#include "AI/PDAICharacterBase.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDRangedTacticTypes.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "PDRangedEnemy.generated.h"

class UGameplayAbility;
class UAnimSequence;
class UPDAIEquipmentComponent;
class UPDAIWeaponControlComponent;
class UPDCharacterVoiceComponent;
struct FPDDamageEvent;
struct FPDLifeStateChangedMessage;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDAIEnemyDamaged, AActor*, DamageSource, float, AppliedDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDAIEnemyDied, AActor*, Killer);

/** 서버가 선택한 Additive 피격 모션. 클라이언트도 같은 시작 시각으로 평가한다. */
USTRUCT()
struct FPDRangedHitReactionState
{
	GENERATED_BODY()
	UPROPERTY() float StartServerTime = -1.0f;
	UPROPERTY() float Duration = 0.0f;
	UPROPERTY() TObjectPtr<UAnimSequence> Animation = nullptr;
	UPROPERTY() float Weight = 0.0f;
};

/** AnimBP Update에서 한 번 읽고 Sequence Evaluator와 Apply Additive에 전달한다. */
USTRUCT(BlueprintType)
struct FPDRangedHitReactionPlayback
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Hit Reaction") TObjectPtr<UAnimSequence> Animation = nullptr;
	/** 반복하지 않는 Explicit Time이다. Evaluator는 Teleport to Explicit Time을 사용한다. */
	UPROPERTY(BlueprintReadOnly, Category="Hit Reaction") float Position = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category="Hit Reaction") float Weight = 0.0f;
};

/**
 * 원거리 적의 몸. 판단은 APDRangedEnemyController가, 사격은 AttackAbilityClass(기본 UPDAIRangedAttackAbility)가 한다.
 * 이 클래스는 장비, 피격 반응, 사망, 이동 빠르기·자세, 살피기 시선만 맡는다.
 */
UCLASS()
class PADO_API APDRangedEnemy : public APDAICharacterBase, public IPDAimStateProvider
{
	GENERATED_BODY()
public:
	explicit APDRangedEnemy(const FObjectInitializer& ObjectInitializer);
	AActor* GetPatrolRoute() const { return PatrolRoute; }
	FVector GetPatrolOrigin() const { return bPatrolOriginSet ? PatrolOrigin : GetActorLocation(); }
	virtual void PossessedBy(AController* NewController) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 사격 능력을 켠다(표적 유무와 관계없이 서버에서 계속 돈다). 이미 켜져 있으면 그대로다. */
	bool StartAttack();
	void StopAttack();
	/** 판단이 고른 주 위협. BP의 시선 처리가 읽는다. 바뀔 때 BP_AimTargetChanged를 부른다. */
	void SetAttackTarget(AActor* NewTarget);
	AActor* GetAttackTarget() const { return AttackTarget; }
	/** 사격 능력이 판단의 사격 지시를 따르는 기본 원거리 사격인가. 아니면(화염 등) 그 능력이 교전 중 이동을 맡는다. */
	bool UsesTacticalFireControl() const;
	/** 사격 능력 클래스. 행동 후보가 그 기본값(아군 사선 여유 등)을 읽는다. */
	TSubclassOf<UGameplayAbility> GetAttackAbilityClass() const { return AttackAbilityClass; }

	void SetInvestigationScan(float InYaw, bool bEnabled);
	/** ABP가 읽는 살피기 고개 각도. 이름은 기존 ABP 연결을 위해 유지한다. */
	UFUNCTION(BlueprintPure, Category="AI Test|Investigation") float GetInvestigationScanYaw() const { return InvestigationScanYaw; }
	void SetCombatAiming(bool bEnabled) { bCombatAiming = bEnabled; }
	bool IsCombatAiming() const { return bCombatAiming; }
	/**
	 * ABP가 읽는 총 든 자세: 겨누는 중(보이지 않는 곳을 쏘는 제압 사격·매복 포함)이거나 보이는 공격 대상이 있다.
	 * 사격 능력은 겨누는 중일 때만 쏘므로, 쏘는 순간에는 늘 총을 든 자세다.
	 */
	UFUNCTION(BlueprintPure, Category="AI Test|Combat") bool IsWeaponRaised() const { return bCombatAiming || AttackTarget != nullptr; }
	virtual EPDAimState GetAimState() const override { return bCombatAiming ? EPDAimState::Shouldered : EPDAimState::Idle; }

	/** 이동 빠르기를 바꾼다. 실제 속도 = 빠르기별 값 × 이동 속도 배율. */
	void SetMovePace(EPDRangedMovePace Pace);
	EPDRangedMovePace GetMovePace() const { return MovePace; }
	float GetPaceSpeed(EPDRangedMovePace Pace) const;
	/** 웅크림을 요청한다. 위에 천장이 있으면 엔진이 일어서기를 미룬다. */
	void SetCrouchStance(bool bCrouch);

	/** 사격 판정 전용 추가 퍼짐이다. 매 발 현재 값을 읽어 연발 도중의 피격에도 반영한다. */
	UFUNCTION(BlueprintPure, Category="AI Test|Hit Feedback") float GetHitAimPunchSpreadDegrees() const;
	/** 최종 무기/몽타주 자세 위에 Local Space Additive로 적용하고 상체만 마스킹한다. */
	UFUNCTION(BlueprintPure, Category="AI Test|Hit Feedback") FPDRangedHitReactionPlayback GetHitReactionPlayback() const;
	UPDAIEquipmentComponent* GetAIEquipmentComponent() const { return AIEquipment; }
	UPDAIWeaponControlComponent* GetAIWeaponControl() const { return AIWeaponControl; }
	/** 피격·사망·발견 목소리. 기본값은 남성 약탈자 목소리다. */
	UPDCharacterVoiceComponent* GetCharacterVoice() const { return CharacterVoice; }
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDied OnEnemyDied;
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDamaged OnEnemyDamaged;
	void NotifyShotFired() { BP_OnShotFired(); }

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedEnemyHitFeedbackTest;
#endif
	void ApplyHitFeedback(const AActor* Attacker);
	float GetHitFeedbackServerTime() const;
	/** 피격 직후 추가되는 원뿔 반각. 기존 무기/연발 퍼짐에 더하며 연속 피격으로 누적하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback", meta=(ClampMin="0.0", ClampMax="30.0", Units="deg"))
	float HitAimPunchSpreadDegrees = 4.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback", meta=(ClampMin="0.0", Units="s"))
	float HitAimPunchRecoverySeconds = 0.4f;
	/** UEFN 원본 메시와 같은 스켈레톤의 Local Space Additive 모션을 지정한다(정면 03/04). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback")
	TArray<TObjectPtr<UAnimSequence>> FrontHitReactionAnimations;
	/** 후방 모션이 없거나 유효하지 않으면 정면 목록을 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback")
	TObjectPtr<UAnimSequence> BackHitReactionAnimation = nullptr;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback", meta=(ClampMin="0.0", ClampMax="1.0"))
	float HitReactionStrength = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback", meta=(ClampMin="0.0", Units="s"))
	float HitReactionBlendInSeconds = 0.05f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback", meta=(ClampMin="0.0", Units="s"))
	float HitReactionBlendOutSeconds = 0.1f;
	/** 펠릿·연속 피격이 진행 중인 움찔을 계속 초기화하지 못하게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback", meta=(ClampMin="0.0", Units="s"))
	float HitFlinchCooldownSeconds = 0.25f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Hit Feedback", meta=(ClampMin="0.0", ClampMax="1.0"))
	float ReloadFlinchScale = 0.25f;
	UPROPERTY(Replicated) FPDRangedHitReactionState HitReaction;
	// 정확도는 서버 사격 판정만 사용한다. 표적 전환/연발 재시작과 독립적으로 회복한다.
	float HitAimPunchStartServerTime = -1.0f;

	/** 레벨에 배치한 순찰 경로. Spline Component를 포함해야 한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="AI Test|Patrol")
	TObjectPtr<AActor> PatrolRoute = nullptr;
	FVector PatrolOrigin = FVector::ZeroVector;
	bool bPatrolOriginSet = false;

	/** 이동 빠르기별 최대 보행 속도(이동 속도 배율 적용 전). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Movement", meta=(ClampMin="1", Units="cm/s")) float SneakSpeed = 140.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Movement", meta=(ClampMin="1", Units="cm/s")) float WalkSpeed = 220.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Movement", meta=(ClampMin="1", Units="cm/s")) float JogSpeed = 380.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Movement", meta=(ClampMin="1", Units="cm/s")) float SprintSpeed = 520.0f;
	EPDRangedMovePace MovePace = EPDRangedMovePace::Walk;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|GAS") TSubclassOf<UGameplayAbility> AttackAbilityClass;
	/** 장비 프리셋. BP 기본값과 배치 개체별로 지정한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Equipment") TObjectPtr<UPDAIEquipmentComponent> AIEquipment;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Equipment") TObjectPtr<UPDAIWeaponControlComponent> AIWeaponControl;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Audio") TObjectPtr<UPDCharacterVoiceComponent> CharacterVoice;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Combat") TObjectPtr<AActor> AttackTarget;
	bool bDeathProcessed = false;
	/** 겨누는 중. 클라이언트의 총 든 자세(ABP)도 이 값을 따른다. */
	UPROPERTY(Replicated) bool bCombatAiming = false;
	UPROPERTY(Replicated, VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Investigation")
	float InvestigationScanYaw = 0.0f;
	bool bInvestigationScanActive = false;
	FGameplayMessageListenerHandle LifeStateMessageHandle;
	FDelegateHandle DamagedHandle;
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void HandleRagdollStarted();
	void HandleDamaged(const FPDDamageEvent& Event);
	void HandleLifeStateMessage(FGameplayTag Channel, const FPDLifeStateChangedMessage& Message);
	void FinishDeath(AActor* Killer);
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_AimTargetChanged(AActor* NewTarget);
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Combat") void BP_OnDied();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_OnShotFired();
};
