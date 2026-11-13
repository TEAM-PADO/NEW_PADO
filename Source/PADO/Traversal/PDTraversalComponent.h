#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "PDTraversalTypes.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDTraversalComponent.generated.h"
class APDCharacterBase;
class ACharacter;
class UPDTraversalDefinition;
class UPDGA_Traversal;
class UAbilitySystemComponent;
class UMotionWarpingComponent;
class UAnimInstance;
DECLARE_LOG_CATEGORY_EXTERN(LogPDTraversal, Log, All);

/** Optional parkour feature: player hierarchy and its input assets stay intact. */
UCLASS(BlueprintType, ClassGroup=(PD), meta=(BlueprintSpawnableComponent))
class PADO_API UPDTraversalComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UPDTraversalComponent();
    /** Returns true if traversal consumes this press; false means use the player's existing Jump. */
    UFUNCTION(BlueprintCallable, Category="PD|Traversal") bool TryTraversalOrConsumeJump();
    UFUNCTION(BlueprintCallable, Category="PD|Traversal") void ReleaseJump();
    UFUNCTION(BlueprintCallable, Category="PD|Traversal") void CancelTraversal();
    UFUNCTION(BlueprintPure, Category="PD|Traversal") bool IsTraversing() const { return LocalState.bActive; }
    UFUNCTION(BlueprintPure, Category="PD|Traversal") bool IsJumpConsumed() const { return bJumpConsumed; }
    UFUNCTION(BlueprintPure, Category="PD|Traversal") FPDTraversalState GetTraversalState() const { return LocalState; }
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PD|Traversal") TObjectPtr<UPDTraversalDefinition> Definition;

    bool BuildPlan(const FVector& Direction, FPDTraversalState& OutPlan) const;
    // Shared by runtime planning and the editor preview. Resolves the authored route and fixed montage; never plays it.
    static bool BuildWindowPlan(const APDTraversalWindow* Window, const ACharacter* Character,
        const UPDTraversalDefinition* Profile, const FVector& Feet, const FVector& Direction,
        float Radius, float HalfHeight, FPDTraversalState& Plan, const TCHAR*& Failure);
    static bool HasWindowLandingRoom(const ACharacter* Character, const UPDTraversalDefinition* Profile,
        const FPDTraversalState& Plan, const FVector& Landing, float Radius, float HalfHeight);
    static bool SetWindowMontage(FPDTraversalState& Plan, const TCHAR*& Failure);
    bool BeginAbility(UPDGA_Traversal* Ability, const FPDTraversalState& Plan, bool bAuthority);
    void EndAbility(UPDGA_Traversal* Ability, bool bCancelled);
    const FPDTraversalState& GetPendingPlan() const { return PendingPlan; }
    FVector GetPendingDirection() const { return PendingDirection; }
    void RejectRequest(int32 Sequence);
protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
private:
    UPROPERTY(ReplicatedUsing=OnRep_State) FPDTraversalState ReplicatedState;
    UPROPERTY(Transient) FPDTraversalState LocalState;
    UPROPERTY(Transient) FPDTraversalState PendingPlan;
    TWeakObjectPtr<APDCharacterBase> Body;
    TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
    TWeakObjectPtr<UMotionWarpingComponent> Warping;
    TWeakObjectPtr<UPDGA_Traversal> RunningAbility;
    TWeakObjectPtr<UAnimInstance> TraversalAnim;
    int32 TraversalMontageInstanceId = INDEX_NONE;
    int32 LastLocallyCompletedSequence = 0;
    TWeakObjectPtr<UPrimitiveComponent> IgnoredObstacle;
    FTransform ActiveObstacleTransform = FTransform::Identity;
    FTransform ActiveWindowTransform = FTransform::Identity;
    TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoredWindowFrames;
    TArray<FTransform> ActiveWindowFrameTransforms;
    FGameplayAbilitySpecHandle AbilityHandle;
    FVector PendingDirection = FVector::ForwardVector;
    int32 NextSequence = 0;
    int32 LastRejectedSequence = 0;
    int32 PendingFallbackSequence = 0;
    float FallbackDeadline = 0.f;
    bool bPendingStartedOnGround = false;
    bool bJumpHeld = false;
    bool bJumpConsumed = false;
    bool bHandsBlockedByUs = false;
    bool bIgnoredObstacleByUs = false;
    bool bChangedMeshTick = false;
    uint8 SavedMeshTickOption = 0;
    uint8 PreviousMovementMode = 0;
    bool bPreviousOrientRotation = false;
    bool bPreviousControllerRotation = false;
    float ExecutionStartedAt = 0.f;
    float LastRequestAt = -100.f;
    // Geometry is checked for the capsule used by the standing root-motion montage.
    bool GetExecutionCapsule(FVector& Center, float& Radius, float& HalfHeight) const;
    bool CanStandForTraversal() const;
    bool SelectMontage(FPDTraversalState& Plan) const;
    bool SetWarpTargets(FPDTraversalState& Plan) const;
    void BindAbilitySystem();
    void ApplyLocalState(const FPDTraversalState& State);
    void BindMontageBlendingOut(UAnimInstance* Anim);
    void OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 InstanceId, int32 Sequence);
    void CleanupLocalState(bool bStopMontage, bool bCompleted = false);
    void FallbackJump(int32 Sequence);
    void TryDeferredFallbackJump();
    float ServerTime() const;
    UFUNCTION() void OnRep_State();
    UFUNCTION() void OnLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
    UFUNCTION(Client, Reliable) void ClientRejectRequest(int32 Sequence);
};
