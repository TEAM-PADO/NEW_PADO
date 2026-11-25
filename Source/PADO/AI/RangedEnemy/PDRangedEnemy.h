#pragma once
#include "CoreMinimal.h"
#include "AI/PDAICharacterBase.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDAICoverTypes.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "PDRangedEnemy.generated.h"

class APDAICoverPoint;
class APDRaiderZone;
class UGameplayAbility;
class UAnimSequence;
class UPDAIEquipmentComponent;
class UPDAIWeaponControlComponent;
struct FPDDamageEvent;
struct FPDLifeStateChangedMessage;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDAIEnemyDamaged, AActor*, DamageSource, float, AppliedDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDAIEnemyDied, AActor*, Killer);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDAICoverHoldChanged, bool /*bHold*/);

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

UCLASS()
class PADO_API APDRangedEnemy : public APDAICharacterBase, public IPDAimStateProvider
{
	GENERATED_BODY()
public:
	explicit APDRangedEnemy(const FObjectInitializer& ObjectInitializer);
	AActor* GetPatrolRoute() const { return PatrolRoute; }
	APDRaiderZone* GetAssignedRaiderZone() const { return AssignedRaiderZone; }
	APDAICoverPoint* GetCoverPoint() const { return CoverPoint; }
	FVector GetPatrolOrigin() const { return bPatrolOriginSet ? PatrolOrigin : GetActorLocation(); }
	virtual void PossessedBy(AController* NewController) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	bool StartAttack(AActor* NewTarget);
	void StopAttack();
	void SetInvestigationScan(float InYaw, bool bEnabled);
	UFUNCTION(BlueprintPure, Category="AI Test|Investigation") float GetInvestigationScanYaw() const { return InvestigationScanYaw; }
	void SetCombatAiming(bool bEnabled) { bCombatAiming = bEnabled; }
	virtual EPDAimState GetAimState() const override { return bCombatAiming ? EPDAimState::Shouldered : EPDAimState::Idle; }
	/** 사격 판정 전용 추가 퍼짐이다. 매 발 현재 값을 읽어 연발 도중의 피격에도 반영한다. */
	UFUNCTION(BlueprintPure, Category="AI Test|Hit Feedback") float GetHitAimPunchSpreadDegrees() const;
	/** 최종 무기/몽타주 자세 위에 Local Space Additive로 적용하고 상체만 마스킹한다. */
	UFUNCTION(BlueprintPure, Category="AI Test|Hit Feedback") FPDRangedHitReactionPlayback GetHitReactionPlayback() const;
	AActor* GetAttackTarget() const { return AttackTarget; }
	/**
	 * 교전 단위 경고사격 상태다. 일시적인 표적 상실·재발견은 같은 교전이고,
	 * 마지막 목격 위치 조사까지 끝나 순찰 상태로 돌아가면(EndEngagement) 다음 발견이 새 교전이다.
	 */
	/** Combat 진입에서만 시작한다. 표적 교체·수색 후 재진입은 진행 중인 교전을 초기화하지 않는다. */
	void BeginEngagement();
	bool ShouldFireWarningShot() const { return bEngagementActive && !bWarningShotFiredThisEngagement; }
	bool HasFiredWarningShot() const { return bWarningShotFiredThisEngagement; }
	void MarkWarningShotFired() { if (bEngagementActive) bWarningShotFiredThisEngagement = true; }
	/** 교전 중이다(Combat 진입부터 순찰 복귀까지, 수색 포함). */
	bool IsEngagementActive() const { return bEngagementActive; }
	/**
	 * 동료 지원 알림 상태. 경고사격과 따로 기록하고, 둘 다 EndEngagement(순찰 복귀)에서만 풀린다.
	 * 직접 발견으로 이번 교전 알림을 이미 보냈거나, 동료 알림을 받아 대응했으면 이번 교전에서 다시 알리지 않는다.
	 */
	bool CanSendAllyAlert() const { return !bAllyAlertSentThisEngagement && !bJoinedByAllyAlertThisEngagement; }
	bool HasSentAllyAlert() const { return bAllyAlertSentThisEngagement; }
	bool HasJoinedByAllyAlert() const { return bJoinedByAllyAlertThisEngagement; }
	void MarkAllyAlertSent() { bAllyAlertSentThisEngagement = true; }
	void MarkJoinedByAllyAlert() { bJoinedByAllyAlertThisEngagement = true; }
	void EndEngagement();
	/**
	 * 엄폐 이동·대기 중이다. 사격 능력은 새 발을 쏘지 않고 준비도 멈추며,
	 * 컨트롤러는 벽에 가려진 현재 표적을 놓지 않는다. 풀리면 사격 능력이 준비부터 다시 한다.
	 */
	bool IsCoverHoldActive() const { return bCoverHold; }
	void SetCoverHold(bool bHold);
	void RequestCoverPosture(EPDAICoverPosture Posture);
	bool HasCoverPosture(EPDAICoverPosture Posture) const;
	float GetCoverHalfHeight(EPDAICoverPosture Posture) const;
	bool CanOccupyCoverPosture(const FVector& FloorLocation, EPDAICoverPosture Posture) const;
	bool IsCoverFallbackActive() const { return bCoverFallback; }
	bool HasCompletedOpeningBurst() const { return bOpeningBurstCompleted; }
	void SetCoverFallbackActive(bool bActive);
	FPDAICoverHoldChanged OnCoverHoldChanged;
	/** 숨는 위치에 도착한 StateTree 태스크가 사격 능력에 재장전을 요청한다. */
	FSimpleMulticastDelegate OnCoverReloadRequested;
	void RequestCoverReload() { if (HasAuthority()) OnCoverReloadRequested.Broadcast(); }
	/** 사격 능력의 일반 연발 시간이 끝났다. 엄폐 주기는 이 알림으로 사격 구간을 끝낸다. */
	FSimpleMulticastDelegate OnBurstEnded;
	void NotifyBurstEnded() { bOpeningBurstCompleted = true; OnBurstEnded.Broadcast(); }
	UPDAIEquipmentComponent* GetAIEquipmentComponent() const { return AIEquipment; }
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDied OnEnemyDied;
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDamaged OnEnemyDamaged;
protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedEnemyHitFeedbackTest;
	friend class FPDRangedEnemyDamageSignalsTest;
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
	/** 겹치는 구역 중 이 약탈자가 소속될 구역. 비우면 배치 위치로 소속을 정한다. */
	UPROPERTY(EditInstanceOnly, Category="PADO|Raider")
	TObjectPtr<APDRaiderZone> AssignedRaiderZone = nullptr;
	FVector PatrolOrigin = FVector::ZeroVector;
	bool bPatrolOriginSet = false;

	/** 지정되면 우선 검증하는 수동 엄폐 지점. 무효하거나 비어 있으면 EQS를 사용한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="AI Test|Cover")
	TObjectPtr<APDAICoverPoint> CoverPoint = nullptr;
	bool bCoverHold = false;
	bool bCoverFallback = false;
	bool bOpeningBurstCompleted = false;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|GAS") TSubclassOf<UGameplayAbility> AttackAbilityClass;
	/** 장비 프리셋. BP 기본값과 배치 개체별로 지정한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Equipment") TObjectPtr<UPDAIEquipmentComponent> AIEquipment;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Equipment") TObjectPtr<UPDAIWeaponControlComponent> AIWeaponControl;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Combat") TObjectPtr<AActor> AttackTarget;
	bool bDeathProcessed = false;
	/** 수색까지 같은 교전이다. 순찰에 복귀할 때만 종료한다. */
	bool bEngagementActive = false;
	/** 이번 교전에서 경고사격을 이미 쐈는가. 순찰로 돌아가 교전이 끝나면 풀린다. */
	bool bWarningShotFiredThisEngagement = false;
	/** 이번 교전에서 직접 발견으로 동료에게 알렸는가. 순찰 복귀에서만 풀린다. */
	bool bAllyAlertSentThisEngagement = false;
	/** 이번 교전이 동료 알림으로 시작된 지원 대응인가. 재전파를 막고 추가 알림을 무시한다. 순찰 복귀에서만 풀린다. */
	bool bJoinedByAllyAlertThisEngagement = false;
	bool bCombatAiming = false;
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
	/** 더 이상 부르지 않는다(경고음 → 경고사격). BP의 이벤트 노드를 지운 뒤 함께 삭제한다. */
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_FirstEngagement();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Combat") void BP_OnDied();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_OnShotFired();
public:
	void NotifyShotFired() { BP_OnShotFired(); }
};
