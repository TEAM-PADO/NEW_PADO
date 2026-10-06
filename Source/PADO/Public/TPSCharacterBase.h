#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "TPSAnimationTypes.h"
#include "TPSCharacterBase.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UInputAction;
class UInputMappingContext;
class UEnhancedInputLocalPlayerSubsystem;
class UTPSAnimationProfile;
class UTPSCharacterMovementComponent;
class UAnimMontage;
struct FInputActionValue;

/** A durable presentation event. Combat rules are deliberately owned by the caller. */
USTRUCT(BlueprintType)
struct FTPSAnimationActionState
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 Revision = 0;
    UPROPERTY(BlueprintReadOnly) FName Action;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UAnimMontage> Montage = nullptr;
    UPROPERTY(BlueprintReadOnly) float PlayRate = 1.f;
    UPROPERTY(BlueprintReadOnly) float ServerStartTime = 0.f;
    UPROPERTY(BlueprintReadOnly) bool bActive = false;
    UPROPERTY(BlueprintReadOnly) bool bFullBody = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTPSAnimationActionFinished, int32, Revision, FName, Action, bool, bInterrupted);

/** Reusable TPS movement/presentation base. Weapon authority, ammo and damage live above it. */
UCLASS(Blueprintable)
class PADO_API ATPSCharacterBase : public ACharacter
{
    GENERATED_BODY()
public:
    ATPSCharacterBase(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
    virtual void Tick(float DeltaSeconds) override;
    virtual void NotifyControllerChanged() override;
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UFUNCTION(BlueprintCallable, Category="TPS|Input") void Move(FVector2D Input);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void Look(FVector2D Input);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetAimIntent(bool bEnabled);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetSprintIntent(bool bEnabled);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetWalkIntent(bool bEnabled);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetCrouchIntent(bool bEnabled);
    UFUNCTION(BlueprintPure, Category="TPS|Movement") UTPSCharacterMovementComponent* GetTPSMovement() const;
    UFUNCTION(BlueprintPure, Category="TPS|Animation") FRotator GetAimViewRotation() const;
    UFUNCTION(BlueprintPure, Category="TPS|Animation") FTPSAnimationState GetAnimationState() const;
    /** Typed by the adapter's output pin; translates the asset-authored GASP schema in C++. */
    UFUNCTION(BlueprintCallable, CustomThunk, Category="TPS|Animation", meta=(CustomStructureParam="OutProperties", BlueprintInternalUseOnly="true"))
    void GetGASPAnimationProperties(int32& OutProperties) const;
    DECLARE_FUNCTION(execGetGASPAnimationProperties);
    /** Native form of the sample-schema adapter. Called only on the game thread. */
    void WriteGASPAnimationProperties(UScriptStruct* Schema, void* Output) const;
    UFUNCTION(BlueprintPure, Category="TPS|Animation") UTPSAnimationProfile* GetAnimationProfile() const { return AnimationProfile; }
    UFUNCTION(BlueprintPure, Category="TPS|Animation") bool IsFullBodyActionActive() const { return AnimationAction.bActive && AnimationAction.bFullBody; }
    UFUNCTION(BlueprintPure, Category="TPS|Animation") FTPSAnimationActionState GetAnimationActionState() const { return AnimationAction; }

    /** Call from server equipment logic, with an authored profile chosen by that logic. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="TPS|Animation")
    bool SetAnimationProfile(UTPSAnimationProfile* NewProfile);

    /** Server-approved, non-root-motion action. Returns a token, or zero when rejected. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="TPS|Animation")
    int32 PlayAnimationAction(FName Action);

    /** An old callback cannot cancel a newer action: pass the token returned at start. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="TPS|Animation")
    bool CancelAnimationAction(int32 Revision);

    /** Unreliable short cosmetic event, e.g. recoil. Never use to confirm a hit/ammo change. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="TPS|Animation")
    bool PlayAnimationPulse(FName Action);

    /** Server timer/cancellation result; deliberately independent of animation notifies. */
    UPROPERTY(BlueprintAssignable, Category="TPS|Animation") FTPSAnimationActionFinished OnAnimationActionFinished;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="TPS|Camera") TObjectPtr<USpringArmComponent> CameraBoom;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="TPS|Camera") TObjectPtr<UCameraComponent> FollowCamera;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, ReplicatedUsing=OnRep_AnimationProfile, Category="TPS|Animation")
    TObjectPtr<UTPSAnimationProfile> AnimationProfile;
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_AnimationAction, Category="TPS|Animation")
    FTPSAnimationActionState AnimationAction;

    // Assign these assets in the Blueprint defaults. No asset path is baked into native code.
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputMappingContext> InputMapping;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") int32 MappingPriority = 0;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> MoveAction;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> LookAction;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> GamepadLookAction;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input", meta=(ClampMin="0")) float GamepadLookRate = 120.f;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> JumpAction;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> AimAction;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> SprintAction;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> WalkAction;
    UPROPERTY(EditDefaultsOnly, Category="TPS|Input") TObjectPtr<UInputAction> CrouchAction;

private:
    UPROPERTY(Replicated) FRotator ReplicatedAimRotation;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InstalledInputSubsystem;
    TSubclassOf<UAnimInstance> LinkedWeaponLayer;
    FTimerHandle ActionTimer;
    bool bChangingPresentation = false;
    int32 LastPresentedRevision = 0;
    TWeakObjectPtr<UAnimMontage> PresentedMontage;
    TWeakObjectPtr<UAnimInstance> PresentationAnimInstance;

    UFUNCTION() void OnRep_AnimationProfile();
    UFUNCTION() void OnRep_AnimationAction();
    UFUNCTION(NetMulticast, Unreliable) void MulticastAnimationPulse(UAnimMontage* Montage, float PlayRate);
    void FinishAnimationAction(int32 Revision, bool bInterrupted);
    float GetPresentationTime() const;
    void InputMove(const FInputActionValue& Value);
    void InputLook(const FInputActionValue& Value);
    void InputGamepadLook(const FInputActionValue& Value);
    void InputAim(const FInputActionValue& Value);
    void InputSprint(const FInputActionValue& Value);
    void InputWalk(const FInputActionValue& Value);
    void InputCrouch(const FInputActionValue& Value);
    void ReleaseAim() { SetAimIntent(false); }
    void ReleaseSprint() { SetSprintIntent(false); }
    void ReleaseWalk() { SetWalkIntent(false); }
    void ReleaseCrouch() { SetCrouchIntent(false); }
};
