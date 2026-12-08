#pragma once

#include "CoreMinimal.h"
#include "GameplayAbilitySpecHandle.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/Character/PDCharacterBase.h"
#include "TPSAnimationTypes.h"
#include "TPSCharacterBase.generated.h"

class UCameraComponent;
class USpringArmComponent;
class USpotLightComponent;
class UTPSAnimationProfile;
class UTPSCharacterMovementComponent;
class UAnimMontage;
class UPDRecoilComponent;
class UPDFirstPersonAimComponent;
class UPDRunNoiseComponent;
class UPDAbilitySourceComponent;
class UPDCharacterAbilityData;
class UPDClothingMaterialComponent;
class UPDCharacterVoiceComponent;
class USoundBase;
struct FMinimalViewInfo;

/** Camera placement for one aim state. */
USTRUCT(BlueprintType)
struct FPDAimCameraPose
{
    GENERATED_BODY()
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Aim", meta=(ClampMin="0.0", Units="cm")) float ArmLength = 300.f;
    /** Spring arm socket offset. Y is right, Z is up. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Aim") FVector SocketOffset = FVector::ZeroVector;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Aim", meta=(ClampMin="5.0", ClampMax="170.0")) float FieldOfView = 90.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDAimStateChangedSignature, EPDAimState, NewAimState);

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

/**
 * The player-controlled body. Movement, camera, animation and the actions input calls live
 * here; APDPlayerController owns the input bindings and forwards intent to these functions.
 * The shared body (ASC link, held item, interaction, knockback, health) comes from
 * APDCharacterBase. The Ability System is owned by APDPlayerState and this character is its avatar.
 */
UCLASS(Blueprintable)
class PADO_API ATPSCharacterBase : public APDCharacterBase, public IPDAimStateProvider
{
    GENERATED_BODY()
public:
    ATPSCharacterBase(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
    virtual void Tick(float DeltaSeconds) override;
    virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;
    /** 관전 대상이 바뀔 때 이전 대상의 카메라 보간 상태를 초기화합니다. */
    virtual void BecomeViewTarget(APlayerController* PC) override;
    virtual void EndViewTarget(APlayerController* PC) override;
    virtual void Jump() override;
    virtual void CheckJumpInput(float DeltaTime) override;
    virtual void NotifyControllerChanged() override;
    virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
    virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UFUNCTION(BlueprintCallable, Category="TPS|Input") void Move(FVector2D Input);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void Look(FVector2D Input);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetAimIntent(bool bEnabled);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetSprintIntent(bool bEnabled);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetWalkIntent(bool bEnabled);
    UFUNCTION(BlueprintCallable, Category="TPS|Input") void SetCrouchIntent(bool bEnabled);
    /** Stand using CMC's collision check; only clear the toggle after standing succeeds. */
    UFUNCTION(BlueprintCallable, Category="TPS|Input") bool TryExitCrouchForAction();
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

    /**
     * Same durable action as PlayAnimationAction, for a montage chosen by the caller rather than the profile
     * (e.g. a consumable's use motion from a server-only ability). Same token and cancellation rules.
     */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="TPS|Animation")
    int32 PlayAnimationMontage(FName Action, UAnimMontage* Montage, float PlayRate = 1.f, bool bFullBody = false);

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

    /** Always available body-mounted light; independent of inventory and held items. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Flashlight") TObjectPtr<USpotLightComponent> Flashlight;
    UFUNCTION(BlueprintCallable, Category="PADO|Flashlight") void ToggleFlashlight();
    /** 실내 고정 뷰를 켜고 끈다. 이 머신의 화면만 바꾸며 복제하지 않는다. */
    UFUNCTION(BlueprintCallable, Category="TPS|Camera") void ToggleIndoorCamera() { bIndoorCamera = !bIndoorCamera; }
    UFUNCTION(BlueprintPure, Category="TPS|Camera") bool IsIndoorCamera() const { return bIndoorCamera; }
    UFUNCTION(BlueprintPure, Category="PADO|Flashlight") bool IsFlashlightOn() const { return bFlashlightOn; }
    UFUNCTION(BlueprintPure, Category="PADO|Clothing") UPDClothingMaterialComponent* GetClothingMaterialComponent() const { return ClothingMaterialComponent; }

    /** Interact with the target in view. The target decides what happens; a world item is picked up. */
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="PADO|Input") void Interact();
    virtual void Interact_Implementation();
    /** Drop the held item. The server confirms it. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") void DropHeldItem();
    /** Extension point for attacking without a held item. */
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="PADO|Input") void Attack();
    virtual void Attack_Implementation();
    /** Press the held item use action; calls Attack when nothing is held. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") bool StartAttacking();
    /** Release goes to the same Ability Spec that received the press. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") void StopAttacking();
    /** Request a server-authoritative reload when the held item is reloadable. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") bool ReloadHeldItem();
    /** Use the held item (e.g. a heal) on the teammate under the crosshair. The server confirms it. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") bool UseHeldItemOnTeammate();
    /** Holding the aim input shoulders the weapon; holding it while aiming steps down to shouldered. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") void StartShouldering();
    UFUNCTION(BlueprintCallable, Category="PADO|Input") void StopShouldering();
    /** A short aim press toggles aiming. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") void ToggleAiming();
    /** Press this character's own ability. The server confirms it, including its cooldown. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") bool PressCharacterAbility();
    /** Release goes to the same Ability Spec that received the press. */
    UFUNCTION(BlueprintCallable, Category="PADO|Input") void ReleaseCharacterAbility();
    UFUNCTION(BlueprintPure, Category="PADO|Ability") UPDCharacterAbilityData* GetCharacterAbility() const { return CharacterAbility; }
    UFUNCTION(BlueprintPure, Category="PADO|Ability") UPDAbilitySourceComponent* GetCharacterAbilitySource() const { return CharacterAbilitySource; }

    /** Shouldered and Aiming share the movement aim intent, so they move at the same speed. */
    UFUNCTION(BlueprintCallable, Category="PADO|Aim") void SetAimState(EPDAimState NewAimState);
    /** 원격 몸도 복제된 견착/조준 단계를 사용해 같은 카메라 포즈를 선택합니다. */
    UFUNCTION(BlueprintPure, Category="PADO|Aim") virtual EPDAimState GetAimState() const override;
    /** With bRequireHeldItemToAim, an item must be held. A held quickslot item (heal) never aims; its right click targets a teammate. */
    UFUNCTION(BlueprintPure, Category="PADO|Aim") bool CanEnterAimState() const;
    /** 손에 든 무기를 재장전 중이거나 재장전을 요청해 기다리는 중이다. 이 동안은 조준(Aiming)하지 않는다. */
    UFUNCTION(BlueprintPure, Category="PADO|Aim") bool IsHeldItemReloading() const;
    /** Fires only when the state actually changes. The AnimBP binds here. */
    UPROPERTY(BlueprintAssignable, Category="PADO|Aim") FPDAimStateChangedSignature OnAimStateChanged;
    UFUNCTION(BlueprintPure, Category="PADO|Recoil") UPDRecoilComponent* GetRecoilComponent() const { return RecoilComponent; }
    UFUNCTION(BlueprintPure, Category="PADO|Aim") UPDFirstPersonAimComponent* GetFirstPersonAimComponent() const { return FirstPersonAim; }
    UFUNCTION(BlueprintPure, Category="PADO|Noise") UPDRunNoiseComponent* GetRunNoiseComponent() const { return RunNoiseComponent; }

protected:
    virtual void PostInitializeComponents() override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void PossessedBy(AController* NewController) override;
    virtual void OnRep_PlayerState() override;
    virtual void OnRep_Controller() override;
    virtual void PawnClientRestart() override;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, ReplicatedUsing=OnRep_AnimationProfile, Category="TPS|Animation")
    TObjectPtr<UTPSAnimationProfile> AnimationProfile;
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_AnimationAction, Category="TPS|Animation")
    FTPSAnimationActionState AnimationAction;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Aim") FPDAimCameraPose IdleCameraPose;
    /**
     * 실내 고정 뷰의 평상시 카메라 배치다. 거리를 짧게 두어 벽에 닿을 일을 줄이고, 좁아진 시야는 화각으로 보완한다.
     * 벽 앞에서 멈추는 검사는 그대로 남는다. 견착·조준 배치는 바꾸지 않는다.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Aim", meta=(DisplayName="실내 고정 뷰 배치 (IndoorIdleCameraPose)")) FPDAimCameraPose IndoorIdleCameraPose;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Aim") FPDAimCameraPose ShoulderedCameraPose;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Aim") FPDAimCameraPose AimingCameraPose;
    /** Higher is faster. 12 settles in about 0.2-0.3 seconds. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Aim", meta=(ClampMin="0.1")) float AimCameraInterpSpeed = 12.f;
    /**
     * 앉은 지상 이동에서 추가하는 최대 카메라 높이(cm). 0 이상이며 0이면 보정하지 않습니다.
     * 실제 수평 속도와 현재 최대 이동 속도의 비율에 따라 적용량이 정해집니다.
     * 캐릭터 블루프린트의 클래스 기본값에서 조절하고 컴파일 후 새 플레이에 반영합니다.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Camera", meta=(ClampMin="0.0", Units="cm", DisplayName="앉은 이동 추가 높이 (CrouchMoveCameraHeight)")) float CrouchMoveCameraHeight = 15.f;
    /**
     * 앉기/일어서기와 앉은 이동 카메라 높이의 보간 속도(1/초). 0.1 이상이며 클수록 빠르게 전환합니다.
     * 캐릭터 블루프린트의 클래스 기본값에서 조절하고 컴파일 후 새 플레이에 반영합니다.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Camera", meta=(ClampMin="0.1", DisplayName="앉기 카메라 보간 속도 (CrouchCameraInterpSpeed)")) float CrouchCameraInterpSpeed = 12.f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Camera", meta=(ClampMin="0.1")) float ActionCameraInterpSpeed = 12.f;
    /** 호스트가 원격 동료를 관전할 때 수신된 시점 회전을 부드럽게 따라가는 속도입니다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Camera", meta=(ClampMin="0.1")) float SpectatingCameraRotationInterpSpeed = 12.f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Camera") FVector TraversalCameraSocketOffset = FVector(0.f, 0.f, 20.f);
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Camera", meta=(ClampMin="0")) float TraversalCameraArmExtension = 35.f;
    /** Turn off to shoulder and aim empty-handed, e.g. to check the camera. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Aim") bool bRequireHeldItemToAim = true;
    /** Mesh socket owns both mounting position and direction; no camera rotation override. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Flashlight") FName FlashlightSocket = TEXT("FlashlightSocket");
    /** 수동으로 켤 때 몸 위치에서 재생한다. 비우면 무음이며 초기 복제·자동 소등에는 재생하지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Flashlight", meta=(DisplayName="켜기 사운드 (Flashlight On Sound)")) TObjectPtr<USoundBase> FlashlightOnSound;
    /** 수동으로 끌 때 재생한다. 사운드 애셋에서 음량·음색을 조절한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Flashlight", meta=(DisplayName="끄기 사운드 (Flashlight Off Sound)")) TObjectPtr<USoundBase> FlashlightOffSound;
    /**
     * This character's own ability. Each character Blueprint picks one; empty means none.
     * The body grants it to the PlayerState's ASC, so the cooldown outlives a body change.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Ability") TObjectPtr<UPDCharacterAbilityData> CharacterAbility;

private:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Clothing", meta=(AllowPrivateAccess="true")) TObjectPtr<UPDClothingMaterialComponent> ClothingMaterialComponent;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Recoil", meta=(AllowPrivateAccess="true")) TObjectPtr<UPDRecoilComponent> RecoilComponent;
    /** 무기에 First Person Aim Trait이 있으면 조준 단계를 사수 화면에서 1인칭으로 보여 준다. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Aim", meta=(AllowPrivateAccess="true")) TObjectPtr<UPDFirstPersonAimComponent> FirstPersonAim;
    /** Reports this player's running to AI hearing. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Noise", meta=(AllowPrivateAccess="true")) TObjectPtr<UPDRunNoiseComponent> RunNoiseComponent;
    /** Grants CharacterAbility to the PlayerState's ASC and revokes it when this body ends. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Ability", meta=(AllowPrivateAccess="true")) TObjectPtr<UPDAbilitySourceComponent> CharacterAbilitySource;
    /** 피격 신음·기절·부활·사망 소리. 기본값은 여성 플레이어 목소리다. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Audio", meta=(AllowPrivateAccess="true")) TObjectPtr<UPDCharacterVoiceComponent> CharacterVoice;
    FGameplayAbilitySpecHandle CharacterAbilityPressedHandle;
    UPROPERTY(Replicated) FRotator ReplicatedAimRotation;
    UPROPERTY(ReplicatedUsing=OnRep_FlashlightOn) bool bFlashlightOn = false;
    UFUNCTION(Server, Reliable) void ServerToggleFlashlight();
    UFUNCTION(NetMulticast, Unreliable) void MulticastPlayFlashlightSound(bool bTurnedOn);
    UFUNCTION() void OnRep_FlashlightOn();
    void UpdateFlashlight();
    /** 소유자는 즉시 적용하고 서버가 원격 관전자에게 전달합니다. 이동 예측의 aim intent와는 별개입니다. */
    UPROPERTY(Replicated)
    EPDAimState AimState = EPDAimState::Idle;
    UFUNCTION(Server, Reliable) 
    void ServerSetAimState(EPDAimState NewAimState);
    EPDAimState LastBroadcastAimState = EPDAimState::Idle;
    /** A wrong PlayerState class repeats at every init boundary, so warn once. */
    bool bWarnedUnexpectedPlayerState = false;
    TSubclassOf<UAnimInstance> LinkedWeaponLayer;
    FTimerHandle ActionTimer;
    bool bChangingPresentation = false;
    int32 LastPresentedRevision = 0;
    TWeakObjectPtr<UAnimMontage> PresentedMontage;
    TWeakObjectPtr<UAnimInstance> PresentationAnimInstance;
    bool bIndoorCamera = false;
    float CrouchCameraOffset = 0.f;
    float CrouchMoveCameraOffset = 0.f;
    FVector LastCameraLocation = FVector::ZeroVector;
    FVector ActionCameraOffset = FVector::ZeroVector;
    bool bCameraLocationInitialized = false;
    /** 로컬 관전자에게 표시할 때만 사용하는 상태이며 서버 판정과 복제에는 사용하지 않습니다. */
    TWeakObjectPtr<APlayerController> CameraViewer;
    FRotator SpectatingCameraRotation = FRotator::ZeroRotator;
    bool bSpectatingCameraInitialized = false;
    /** 앉기 때만 발 기준 높이를 보간하며 실제 캐릭터의 수직 이동과 분리합니다. */
    float SpectatingCameraHeight = 0.f;
    float LastSpectatingCapsuleHalfHeight = 0.f;
    float LastSpectatingMeshOffsetZ = 0.f;
    float LastSpectatingCapsuleBottomZ = 0.f;
    bool bSpectatingCrouchTransition = false;
    // Remember the physical sprint press even when a ceiling refuses it. Held
    // Triggered events must not repeatedly undo a later crouch press.
    bool bSprintInputDown = false;
    bool bSprintPressAccepted = false;

    UFUNCTION() void OnRep_AnimationProfile();
    UFUNCTION() void OnRep_AnimationAction();
    UFUNCTION(NetMulticast, Unreliable) void MulticastAnimationPulse(UAnimMontage* Montage, float PlayRate);
    void FinishAnimationAction(int32 Revision, bool bInterrupted);
    float GetPresentationTime() const;
    void InitializePlayerAbilitySystem();
    void UpdateAimState();
    /** 조준이 필요한 행동(수류탄 투척)이 진행 중이라 조준 입력과 관계없이 견착을 유지한다. */
    bool IsAimHeldByAction() const;
    bool bAimHeldByActionLastFrame = false;
    const FPDAimCameraPose& GetAimCameraPose(EPDAimState State) const;
    void UpdateAimCamera(float DeltaSeconds);
    void AddCrouchCameraOffset(float HeightAdjustment);
    void UpdateCrouchCamera(float DeltaSeconds);
    /** 메시의 기존 이동 보간과 호스트 관전 회전 보간을 최종 카메라에 반영하고 벽 충돌을 재검사합니다. */
    void UpdateSpectatingCamera(float DeltaSeconds, FMinimalViewInfo& OutResult);
};
