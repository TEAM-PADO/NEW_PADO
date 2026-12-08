#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/NetSerialization.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "Templates/SubclassOf.h"
#include "PDHealthComponent.generated.h"

class APDCharacterBase;
class APawn;
class UAbilitySystemComponent;
class UCameraShakeBase;
class UPDHealthAttributeSet;
class UPDGA_Revive;
class USkeletalMeshComponent;
class UAnimSequence;
struct FPDDamageEvent;

/** 생명 상태와 빈사 체력 기준점을 함께 복제한다. 자연 감소는 서버 타이머가 확정한다. */
USTRUCT()
struct FPDLifeStateStruct
{
    GENERATED_BODY()

    UPROPERTY() EPDLifeState State = EPDLifeState::Alive;
    UPROPERTY() TObjectPtr<AActor> Instigator = nullptr;
    UPROPERTY() TObjectPtr<AActor> EffectCauser = nullptr;
    UPROPERTY() FVector_NetQuantize10 ImpactVelocity = FVector::ZeroVector;
    UPROPERTY() float DownedHealth = 0.0f;
    UPROPERTY() float DownedHealthServerTime = 0.0f;
    /** 이 사람이 소생하는 동안 자연 감소만 멈춘다. 공격 피해는 계속 받는다. */
    UPROPERTY() TObjectPtr<APDCharacterBase> Reviver = nullptr;
    /** 소생을 시작한 서버 시각이다. Reviver가 있을 때만 의미가 있다. */
    UPROPERTY() float ReviveStartServerTime = 0.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
    FPDLifeStateChangedSignature, EPDLifeState, PreviousState, EPDLifeState, NewState);

/**
 * 몸의 생명 상태다. 일반 체력은 ASC, 빈사 체력과 소생 대상은 이 몸이 소유한다.
 * 빈사는 이동을 멈추고 손 행동을 차단한다. 애니메이션은 enum/태그를 읽는 ABP가 담당한다.
 * 사망 시에만 소지품을 시체로 옮기고 래그돌을 시작한다.
 */
UCLASS(BlueprintType, ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDHealthComponent : public UActorComponent, public IPDInteractable
{
    GENERATED_BODY()

public:
    UPDHealthComponent();
    void InitializeWithAbilitySystem(UAbilitySystemComponent* InAbilitySystem);
    void UninitializeFromAbilitySystem();

    UFUNCTION(BlueprintPure, Category = "PD|Health")
    EPDLifeState GetLifeState() const { return LifeState.State; }
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    bool IsAlive() const { return LifeState.State == EPDLifeState::Alive; }
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    bool IsDowned() const { return LifeState.State == EPDLifeState::Downed; }
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    bool IsDead() const { return LifeState.State == EPDLifeState::Dead; }

    /** 사망 시 물리를 맡는 몸이다. 별도 지정이 없으면 Character의 기본 메시다. */
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    USkeletalMeshComponent* GetRagdollMesh() const;

    void SetDeathAnimation(UAnimSequence* Animation) { DeathAnimation = Animation; }

    /** 물리 전환 처리가 끝난 뒤 부른다. 전용 서버의 시각 효과 생략도 포함한다. */
    FSimpleMulticastDelegate OnRagdollStarted;
    bool HasStartedRagdoll() const { return bRagdollStarted; }

    /** 서버는 타이머 잔여 시간, 클라이언트는 복제된 기준점과 공통 시간으로 현재 값을 읽는다. */
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    float GetDownedHealth() const;
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    float GetMaxDownedHealth() const { return MaxDownedHealth; }
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    float GetDownedHealthDrainPerSecond() const { return DownedHealthDrainPerSecond; }
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    bool IsBeingRevived() const { return IsDowned() && LifeState.Reviver != nullptr; }
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    float GetReviveDuration() const { return ReviveDuration; }
    /**
     * 소생받는 중이면 남은 시간과 전체 시간이다. 전체 시간은 소생하는 사람의 ReviveDuration이다.
     * 클라이언트도 복제된 시작 시각과 서버 공통 시간으로 계산한다. 소생받는 중이 아니면 false다.
     */
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    bool GetReviveProgress(float& OutRemaining, float& OutDuration) const;
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    bool IsReviving() const { return ReviveTarget != nullptr; }
    UFUNCTION(BlueprintPure, Category = "PD|Health")
    APDCharacterBase* GetReviveTarget() const { return ReviveTarget; }

    /** 관리용 즉시 소생 API. 일반 플레이는 상호작용의 4초 소생 Ability를 거친다. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Health")
    bool Revive();
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Health")
    bool Kill(AActor* Instigator, AActor* EffectCauser);

    bool CanReviveTarget(const APDCharacterBase* Target) const;
    bool TryStartRevive(APDCharacterBase* Target);
    void CancelRevive();

    virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
    virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

    UPROPERTY(BlueprintAssignable, Category = "PD|Health")
    FPDLifeStateChangedSignature OnLifeStateChanged;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UFUNCTION() void OnRep_LifeState(const FPDLifeStateStruct& PreviousLifeState);

    /**
     * 애니메이션 원본과 보이는 몸이 다르면 보이는 SkeletalMeshComponent를 지정한다.
     * 살아 있는 동안 총알(Weapon 채널)도 이 몸의 물리 에셋에 맞는다(ConfigureHitBody).
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Health|Ragdoll",
        meta = (UseComponentPicker, AllowedClasses = "/Script/Engine.SkeletalMeshComponent"))
    FComponentReference RagdollMeshComponent;

    /** 미지정이면 기존처럼 즉시 래그돌. 원본 Character 메시의 전신 사망 모션이다. */
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health|Ragdoll")
    TObjectPtr<UAnimSequence> DeathAnimation = nullptr;

    /** 플레이어에서 켠다. 주민 등은 체력 0에서 바로 사망한다. */
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health")
    bool bCanBeDowned = false;
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health", meta = (ClampMin = "1.0"))
    float MaxDownedHealth = 60.0f;
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health", meta = (ClampMin = "0.01"))
    float DownedHealthDrainPerSecond = 2.0f;
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health", meta = (ClampMin = "1.0"))
    float ReviveHealth = 30.0f;
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health", meta = (ClampMin = "0.05", Units = "s"))
    float ReviveDuration = 4.0f;
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health", meta = (ClampMin = "1.0", Units = "cm"))
    float ReviveReach = 200.0f;

    /** 공격이 흔들림 세기를 정한 피해를 맞았을 때 맞은 사람의 화면에 재생할 셰이크다. */
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health")
    TSubclassOf<UCameraShakeBase> DamageCameraShake;

    /** 캠프에서 마지막 피격 뒤 회복을 시작하기까지 기다리는 시간이다. 맞을 때마다 처음부터 다시 센다. */
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health|Camp", meta = (ClampMin = "0.0", Units = "s"))
    float CampRecoveryDelay = 3.0f;
    /** 캠프 회복 속도다. 초당 최대 체력에 곱하는 비율이다(0.25 = 초당 25%). */
    UPROPERTY(EditDefaultsOnly, Category = "PD|Health|Camp", meta = (ClampMin = "0.01"))
    float CampRecoveryMaxHealthPerSecond = 0.25f;

private:
    friend class UPDGA_Revive;
    bool BeginBeingRevived(APDCharacterBase* Source);
    void EndBeingRevived(APDCharacterBase* Source);
    void StartDownedDrain();
    float GetServerTime() const;
    void HandleDamaged(const FPDDamageEvent& Event);
    /**
     * 방향을 알 수 없는 피해의 WorldDirection은 0이다. 카메라 반응은 같은 프레임의 더 강한 피해에 갱신한다.
     * Attacker는 나를 맞힌 AI의 몸이다(플레이어·알 수 없으면 null). HUD가 보이는 동안 머리 위에 잠깐 표시한다.
     */
    UFUNCTION(Client, Unreliable)
    void ClientNotifyDamageTaken(float ShakeScale, FVector_NetQuantizeNormal WorldDirection, bool bPlayCameraFeedback, APawn* Attacker);
    void HandleDownedExpired();
    void RestartCampRecovery();
    void TickCampRecovery();
    void SetLifeState(EPDLifeState NewState, AActor* Instigator, AActor* EffectCauser);
    void ApplyLifeState();
    void ApplyStateTags();
    void RemoveStateTags();
    void TryStartRagdoll();
    bool TryPlayDeathAnimation();
    /** 사망 연출을 건너뛸 때(최종 보스 엔딩) 모션·래그돌 없이 그 자리에서 멈춘다. */
    void FreezeForSkippedDeathPresentation();
    /** 보이는 몸이 따로 있으면 총알을 그 몸이 받게 한다. 다른 채널은 애니메이션 원본이 그대로 맡는다. */
    void ConfigureHitBody();
    void BroadcastLifeStateChanged(EPDLifeState PreviousState);

    UPROPERTY(ReplicatedUsing = OnRep_LifeState) FPDLifeStateStruct LifeState;
    UPROPERTY(Replicated) TObjectPtr<APDCharacterBase> ReviveTarget = nullptr;
    TWeakObjectPtr<APDCharacterBase> PendingReviveTarget;
    FGameplayAbilitySpecHandle ReviveAbilityHandle;
    EPDLifeState AppliedState = EPDLifeState::Alive;
    uint8 MovementModeBeforeDowned = 1; // MOVE_Walking
    uint8 CustomMovementModeBeforeDowned = 0;
    TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
    TWeakObjectPtr<const UPDHealthAttributeSet> HealthSet;
    FDelegateHandle DamagedHandle;
    TWeakObjectPtr<UAbilitySystemComponent> TaggedAbilitySystem;
    FGameplayTagContainer AppliedStateTags;
    FTimerHandle DownedTimerHandle;
    FTimerHandle CampRecoveryTimerHandle;
    FTimerHandle DeathAnimationTimerHandle;
    /** 이 프레임에 이미 보낸 카메라 효과와 방향을 기록한다. */
    uint64 LastDamageNoticeFrame = MAX_uint64;
    float LastNoticeShakeScale = 0.0f;
    uint8 LastNoticeDirectionMask = 0;
    TWeakObjectPtr<const APawn> LastNoticeAttacker;
    bool bRagdollStarted = false;
    bool bEndingPlay = false;
};
