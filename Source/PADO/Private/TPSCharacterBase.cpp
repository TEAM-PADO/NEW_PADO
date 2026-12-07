#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "AbilitySystemComponent.h"
#include "TPSAnimationProfile.h"
#include "TPSAnimInstance.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Definition/PDAbilityDefinition.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Character/PDCameraBoomComponent.h"
#include "PADO/Character/PDCharacterAbilityData.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Character/PDFirstPersonAimComponent.h"
#include "PADO/Character/PDRecoilComponent.h"
#include "PADO/Character/PDRunNoiseComponent.h"
#include "PADO/Character/PDClothingMaterialComponent.h"
#include "PADO/Character/PDCharacterVoiceComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "TimerManager.h"
#include "Settings/PDGameUserSettings.h"
#include "Traversal/PDTraversalComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogTPSCharacter, Log, All);

namespace
{
/** Aim camera interpolation stops once every value is this close to the target. */
constexpr float AimCameraSettleTolerance = 0.1f;

/** 직접 조작과 관전 카메라가 같은 속도와 종료 기준으로 앉기 높이 차이를 줄입니다. */
float DecayCrouchCameraOffset(float Offset, float DeltaSeconds, float InterpSpeed)
{
    const float NewOffset = Offset * FMath::Exp(-FMath::Max(0.f, DeltaSeconds) * InterpSpeed);
    return FMath::Abs(NewOffset) < 0.01f ? 0.f : NewOffset;
}

bool IsSupportedPresentationMontage(const UAnimMontage* Montage, float PlayRate)
{
    if (!Montage || Montage->HasRootMotion() || !FMath::IsFinite(PlayRate) || PlayRate <= 0.f
        || !FMath::IsFinite(Montage->RateScale) || Montage->RateScale <= 0.f
        || !FMath::IsFinite(Montage->GetPlayLength()) || Montage->GetPlayLength() <= 0.f
        || Montage->TimeStretchCurve.IsValid()) return false;
    const float EffectiveRate = PlayRate * Montage->RateScale;
    const float Duration = Montage->GetPlayLength() / EffectiveRate;
    if (!FMath::IsFinite(EffectiveRate) || EffectiveRate <= 0.f || !FMath::IsFinite(Duration) || Duration <= 0.f) return false;
    // The durable state uses an absolute timeline: looping or jumping sections need a different protocol.
    for (int32 Index = 0; Index < Montage->CompositeSections.Num(); ++Index)
    {
        const FName ExpectedNext = Montage->CompositeSections.IsValidIndex(Index + 1)
            ? Montage->CompositeSections[Index + 1].SectionName : NAME_None;
        if (Montage->CompositeSections[Index].NextSectionName != ExpectedNext) return false;
    }
    return true;
}
}

ATPSCharacterBase::ATPSCharacterBase(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UTPSCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
    PrimaryActorTick.bCanEverTick = true;
    bReplicates = true;
    bUseControllerRotationPitch = false;
    bUseControllerRotationYaw = false;
    bUseControllerRotationRoll = false;
    GetCapsuleComponent()->InitCapsuleSize(30.f, 90.f);
    IdleCameraPose.ArmLength = 300.f;
    IdleCameraPose.SocketOffset = FVector(0.f, 55.f, 65.f);
    IdleCameraPose.FieldOfView = 90.f;
    IndoorIdleCameraPose.ArmLength = 100.f;
    IndoorIdleCameraPose.SocketOffset = FVector(0.f, 40.f, 65.f);
    IndoorIdleCameraPose.FieldOfView = 100.f;
    ShoulderedCameraPose.ArmLength = 160.f;
    ShoulderedCameraPose.SocketOffset = FVector(0.f, 60.f, 50.f);
    ShoulderedCameraPose.FieldOfView = 85.f;
    AimingCameraPose.ArmLength = 110.f;
    AimingCameraPose.SocketOffset = FVector(0.f, 45.f, 45.f);
    AimingCameraPose.FieldOfView = 60.f;
    CameraBoom = CreateDefaultSubobject<UPDCameraBoomComponent>(TEXT("CameraBoom"));
    CameraBoom->SetupAttachment(GetRootComponent());
    CameraBoom->TargetArmLength = IdleCameraPose.ArmLength;
    CameraBoom->SocketOffset = IdleCameraPose.SocketOffset;
    CameraBoom->bUsePawnControlRotation = true;
    CameraBoom->AddTickPrerequisiteComponent(GetCharacterMovement());
    FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
    FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
    FollowCamera->bUsePawnControlRotation = false;
    FollowCamera->SetFieldOfView(IdleCameraPose.FieldOfView);
    Flashlight = CreateDefaultSubobject<USpotLightComponent>(TEXT("Flashlight"));
    Flashlight->SetupAttachment(GetMesh(), FlashlightSocket);
    // Mounting position and direction are authored together on the mesh socket.
    Flashlight->SetRelativeTransform(FTransform::Identity);
    Flashlight->SetMobility(EComponentMobility::Movable);
    Flashlight->SetIntensityUnits(ELightUnits::Lumens);
    Flashlight->SetIntensity(1200.f);
    Flashlight->SetAttenuationRadius(2000.f);
    Flashlight->SetInnerConeAngle(15.f);
    Flashlight->SetOuterConeAngle(30.f);
    Flashlight->SetVisibility(false);
    // Subobject names are the keys of values saved in derived Blueprints. Do not rename.
    RecoilComponent = CreateDefaultSubobject<UPDRecoilComponent>(TEXT("Recoil"));
    FirstPersonAim = CreateDefaultSubobject<UPDFirstPersonAimComponent>(TEXT("FirstPersonAim"));
    RunNoiseComponent = CreateDefaultSubobject<UPDRunNoiseComponent>(TEXT("RunNoise"));
    CharacterAbilitySource = CreateDefaultSubobject<UPDAbilitySourceComponent>(TEXT("CharacterAbilitySource"));
    ClothingMaterialComponent = CreateDefaultSubobject<UPDClothingMaterialComponent>(TEXT("ClothingMaterials"));
    // 여성 플레이어 목소리(2026-12-07 연결). 사망은 1순위 01만 쓴다. 기절 소리는 파일이 이미 -6dB라 음량을 따로 줄이지 않는다.
    CharacterVoice = CreateDefaultSubobject<UPDCharacterVoiceComponent>(TEXT("CharacterVoice"));
    const auto AddVoice = [](TArray<TObjectPtr<USoundBase>>& Sounds, const TCHAR* Name)
    {
        const FString Path = FString::Printf(TEXT("/Game/PADO/Audio/Voice/Player/%s.%s"), Name, Name);
        ConstructorHelpers::FObjectFinder<USoundBase> Sound(*Path);
        if (Sound.Succeeded()) Sounds.Add(Sound.Object);
    };
    AddVoice(CharacterVoice->PainSounds, TEXT("SW_VO_Combat_FemalePain_01"));
    AddVoice(CharacterVoice->PainSounds, TEXT("SW_VO_Combat_FemalePain_02"));
    AddVoice(CharacterVoice->DeathSounds, TEXT("SW_VO_Combat_FemaleDeath_01"));
    AddVoice(CharacterVoice->DownedSounds, TEXT("SW_Player_Downed"));
    AddVoice(CharacterVoice->RevivedSounds, TEXT("SW_Player_Revived"));
}

void ATPSCharacterBase::PostInitializeComponents()
{
    Super::PostInitializeComponents();
    // Every machine resolves the same definition from the class default, so the client can
    // predict the activation the server grants. This runs before possession grants it.
    CharacterAbilitySource->ConfigureAbilityDefinition(CharacterAbility ? CharacterAbility->Ability.Get() : nullptr);
}

void ATPSCharacterBase::BeginPlay()
{
    Super::BeginPlay();
    Flashlight->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, FlashlightSocket);
    OnRep_FlashlightOn();
    PresentationAnimInstance = GetMesh()->GetAnimInstance();
    OnRep_AnimationProfile();
    OnRep_AnimationAction();
}

void ATPSCharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(ActionTimer);
    Super::EndPlay(EndPlayReason);
}

void ATPSCharacterBase::NotifyControllerChanged()
{
    Super::NotifyControllerChanged();
    // Intent held by the previous local controller must not outlive it.
    if (!IsLocallyControlled())
    {
        if (HasAuthority()) SetAimState(EPDAimState::Idle);
        SetSprintIntent(false);
        SetWalkIntent(false);
        SetCrouchIntent(false);
        StopJumping();
    }
}

UTPSCharacterMovementComponent* ATPSCharacterBase::GetTPSMovement() const
{
    return CastChecked<UTPSCharacterMovementComponent>(GetCharacterMovement());
}

void ATPSCharacterBase::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UAnimInstance* CurrentAnim = GetMesh()->GetAnimInstance();
    if (PresentationAnimInstance.Get() != CurrentAnim)
    {
        if (PresentationAnimInstance.IsValid() && LinkedWeaponLayer)
            PresentationAnimInstance->UnlinkAnimClassLayers(LinkedWeaponLayer);
        PresentationAnimInstance = CurrentAnim;
        LinkedWeaponLayer = nullptr;
        PresentedMontage.Reset();
        LastPresentedRevision = 0;
        OnRep_AnimationProfile();
        OnRep_AnimationAction();
    }
    // CMC already carries the owning client's view rotation to the server with movement.
    if (HasAuthority())
    {
        ReplicatedAimRotation = GetBaseAimRotation().GetNormalized();
    }
    UpdateAimState();
    UpdateCrouchCamera(DeltaSeconds);
    UpdateAimCamera(DeltaSeconds);
    UpdateFlashlight();
}

void ATPSCharacterBase::ToggleFlashlight()
{
    if (!IsAlive() || (!HasAuthority() && !IsLocallyControlled())) return;
    if (!HasAuthority())
    {
        ServerToggleFlashlight();
        return;
    }
    bFlashlightOn = !bFlashlightOn;
    OnRep_FlashlightOn();
    MulticastPlayFlashlightSound(bFlashlightOn);
    ForceNetUpdate();
}

void ATPSCharacterBase::ServerToggleFlashlight_Implementation()
{
    // Actor RPC ownership admits only this body's owning connection; check life state here too.
    ToggleFlashlight();
}

void ATPSCharacterBase::OnRep_FlashlightOn()
{
    Flashlight->SetVisibility(bFlashlightOn && IsAlive() && GetNetMode() != NM_DedicatedServer);
}

void ATPSCharacterBase::MulticastPlayFlashlightSound_Implementation(bool bTurnedOn)
{
    USoundBase* Sound = bTurnedOn ? FlashlightOnSound : FlashlightOffSound;
    if (GetNetMode() != NM_DedicatedServer && Sound)
    {
        // 실제 토글 이벤트만 전달한다. 초기 복제와 사망에 따른 상태 정리는 무음이다.
        UGameplayStatics::PlaySoundAtLocation(this, Sound, GetActorLocation());
    }
}

void ATPSCharacterBase::UpdateFlashlight()
{
    if (!bFlashlightOn) return;
    if (!IsAlive())
    {
        Flashlight->SetVisibility(false);
        if (HasAuthority())
        {
            bFlashlightOn = false;
            ForceNetUpdate();
        }
        return;
    }
    if (GetNetMode() == NM_DedicatedServer) return;
    if (!Flashlight->IsVisible()) Flashlight->SetVisibility(true);
}

void ATPSCharacterBase::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
    Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
    if (IsLocallyControlled() && GetCharacterMovement()->bCrouchMaintainsBaseLocation)
        AddCrouchCameraOffset(ScaledHalfHeightAdjust);
}

void ATPSCharacterBase::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
    Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
    if (IsLocallyControlled() && GetCharacterMovement()->bCrouchMaintainsBaseLocation)
        AddCrouchCameraOffset(-ScaledHalfHeightAdjust);
}

void ATPSCharacterBase::AddCrouchCameraOffset(float HeightAdjustment)
{
    if (!CameraBoom) return;
    // CMC moves the capsule immediately; cancel that step in world space before the
    // spring arm updates. Aim's socket offset and collision probe remain independent.
    CrouchCameraOffset += HeightAdjustment;
    CameraBoom->TargetOffset.Z += HeightAdjustment;
}

void ATPSCharacterBase::UpdateCrouchCamera(float DeltaSeconds)
{
    if (!CameraBoom) return;
    const float NewOffset = DecayCrouchCameraOffset(CrouchCameraOffset, DeltaSeconds, CrouchCameraInterpSpeed);
    float TargetMoveHeight = 0.f;
    const UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (bIsCrouched && Movement->IsMovingOnGround())
    {
        const float MaxSpeed = Movement->GetMaxSpeed();
        const float GroundSpeed = Movement->Velocity.Size2D();
        if (MaxSpeed > SMALL_NUMBER)
        {
            TargetMoveHeight = CrouchMoveCameraHeight * FMath::Clamp(GroundSpeed / MaxSpeed, 0.f, 1.f);
        }
    }
    const float NewMoveOffset = TargetMoveHeight + DecayCrouchCameraOffset(
        CrouchMoveCameraOffset - TargetMoveHeight, DeltaSeconds, CrouchCameraInterpSpeed);
    // TargetOffset is world-space, so the height stays vertical at every camera pitch.
    CameraBoom->TargetOffset.Z += (NewOffset - CrouchCameraOffset) + (NewMoveOffset - CrouchMoveCameraOffset);
    CrouchCameraOffset = NewOffset;
    CrouchMoveCameraOffset = NewMoveOffset;
}

void ATPSCharacterBase::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
    Super::CalcCamera(DeltaTime, OutResult);
    const UPDTraversalComponent* Traversal = FindComponentByClass<UPDTraversalComponent>();
    const bool bAction = Traversal && Traversal->IsTraversing();
    const FVector Desired = OutResult.Location;
    const float Alpha = 1.f - FMath::Exp(-FMath::Max(0.f, DeltaTime) * ActionCameraInterpSpeed);
    if (!bCameraLocationInitialized || FVector::DistSquared(LastCameraLocation, Desired) > FMath::Square(2000.f))
    {
        LastCameraLocation = Desired;
        ActionCameraOffset = FVector::ZeroVector;
        bCameraLocationInitialized = true;
    }
    if (bAction)
        ActionCameraOffset = FMath::Lerp(LastCameraLocation, Desired, Alpha) - Desired;
    else
        ActionCameraOffset *= 1.f - Alpha;
    FVector Smoothed = Desired + ActionCameraOffset;
    // Smooth the actual view after the boom's collision test, then check the residual
    // segment as well so the delayed camera cannot linger behind a wall.
    if (CameraBoom && CameraBoom->bDoCollisionTest && !ActionCameraOffset.IsNearlyZero())
    {
        FHitResult Hit;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(TPSActionCamera), false, this);
        if (GetWorld()->SweepSingleByChannel(Hit, Desired, Smoothed, FQuat::Identity, CameraBoom->ProbeChannel,
            FCollisionShape::MakeSphere(CameraBoom->ProbeSize), Query)) Smoothed = Hit.Location;
    }
    OutResult.Location = LastCameraLocation = Smoothed;
    ActionCameraOffset = Smoothed - Desired;
    UpdateSpectatingCamera(DeltaTime, OutResult);
    // 1인칭 조준은 3인칭 카메라 계산이 끝난 뒤 시점을 눈으로 옮긴다. 3인칭 보간 상태는 건드리지 않는다.
    if (FirstPersonAim)
    {
        FirstPersonAim->ApplyToView(DeltaTime, OutResult);
    }
}

void ATPSCharacterBase::BecomeViewTarget(APlayerController* PC)
{
    /** 호스트에서 여러 원격 관전자가 같은 대상을 선택해도 로컬 카메라 상태를 덮어쓰지 않습니다. */
    if (PC && PC->IsLocalController())
    {
        CameraViewer = PC;
        bSpectatingCameraInitialized = false;
    }
    Super::BecomeViewTarget(PC);
}

void ATPSCharacterBase::EndViewTarget(APlayerController* PC)
{
    if (CameraViewer.Get() == PC)
    {
        CameraViewer.Reset();
        bSpectatingCameraInitialized = false;
    }
    Super::EndViewTarget(PC);
}

void ATPSCharacterBase::UpdateSpectatingCamera(float DeltaSeconds, FMinimalViewInfo& OutResult)
{
    const APlayerController* Viewer = CameraViewer.Get();
    if (!Viewer || !Viewer->IsLocalController() || !Viewer->IsInState(NAME_Spectating)
        || IsLocallyControlled() || !CameraBoom || !FollowCamera || !FollowCamera->IsActive()
        || FollowCamera->GetAttachParent() != CameraBoom || CameraBoom->GetAttachParent() != GetRootComponent())
    {
        bSpectatingCameraInitialized = false;
        return;
    }

    const FRotator RawRotation = OutResult.Rotation;
    /** 클라이언트는 엔진의 관전 회전 보간을 재사용하고 Controller의 원시 회전을 읽는 호스트만 추가 보간합니다. */
    if (HasAuthority() && bSpectatingCameraInitialized)
    {
        SpectatingCameraRotation = FMath::RInterpTo(SpectatingCameraRotation, RawRotation,
            DeltaSeconds, SpectatingCameraRotationInterpSpeed);
    }
    else
    {
        SpectatingCameraRotation = RawRotation;
    }
    /** CMC는 캡슐 대신 메시를 보간하므로 표시 위치와 기준 위치의 차이만 카메라에 더합니다. */
    FVector MeshOffset = FVector::ZeroVector;
    if (GetMesh() && GetMesh()->GetAttachParent() == GetRootComponent() && !GetMesh()->IsSimulatingPhysics())
    {
        MeshOffset = GetMesh()->GetComponentLocation() - GetActorTransform().TransformPosition(GetBaseTranslationOffset());
    }
    const FVector RawOrigin = CameraBoom->GetComponentLocation() + CameraBoom->TargetOffset;
    FVector SmoothedOrigin = RawOrigin + MeshOffset;
    const float CapsuleHalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const float CapsuleBottomZ = GetActorLocation().Z - CapsuleHalfHeight;
    const float DesiredHeight = SmoothedOrigin.Z - CapsuleBottomZ;
    if (!bSpectatingCameraInitialized)
    {
        SpectatingCameraHeight = DesiredHeight;
        bSpectatingCrouchTransition = false;
    }
    else if (!FMath::IsNearlyEqual(LastSpectatingCapsuleHalfHeight, CapsuleHalfHeight))
    {
        bSpectatingCrouchTransition = GetCharacterMovement()->bCrouchMaintainsBaseLocation;
    }
    else
    {
        /** 캡슐의 수직 패킷 이동을 상쇄하는 메시 보정만 즉시 반영하고 앉기 메시 오프셋의 복귀는 계속 보간합니다. */
        const float CapsuleDeltaZ = CapsuleBottomZ - LastSpectatingCapsuleBottomZ;
        const float MeshDeltaZ = MeshOffset.Z - LastSpectatingMeshOffsetZ;
        if (CapsuleDeltaZ * MeshDeltaZ < 0.f)
        {
            SpectatingCameraHeight += FMath::Sign(MeshDeltaZ)
                * FMath::Min(FMath::Abs(CapsuleDeltaZ), FMath::Abs(MeshDeltaZ));
        }
    }
    if (bSpectatingCrouchTransition)
    {
        /** 발 기준 상대 높이만 보간하므로 점프·계단·낙하의 월드 이동은 지연시키지 않습니다. */
        const float Offset = DecayCrouchCameraOffset(SpectatingCameraHeight - DesiredHeight,
            DeltaSeconds, CrouchCameraInterpSpeed);
        SpectatingCameraHeight = DesiredHeight + Offset;
        SmoothedOrigin.Z = CapsuleBottomZ + SpectatingCameraHeight;
        bSpectatingCrouchTransition = Offset != 0.f;
    }
    else
    {
        SpectatingCameraHeight = DesiredHeight;
    }
    LastSpectatingCapsuleHalfHeight = CapsuleHalfHeight;
    LastSpectatingMeshOffsetZ = MeshOffset.Z;
    LastSpectatingCapsuleBottomZ = CapsuleBottomZ;
    bSpectatingCameraInitialized = true;
    /** 회전과 카메라의 궤도 위치를 함께 보정해 방향만 보간하고 위치는 튀는 현상을 방지합니다. */
    const FVector SmoothedLocation = SmoothedOrigin
        + SpectatingCameraRotation.RotateVector(RawRotation.UnrotateVector(OutResult.Location - RawOrigin));
    if (CameraBoom->bDoCollisionTest && !SmoothedLocation.Equals(OutResult.Location))
    {
        FHitResult Hit;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(TPSSpectatingCamera), false, this);
        if (GetWorld()->SweepSingleByChannel(Hit, SmoothedOrigin, SmoothedLocation, FQuat::Identity,
            CameraBoom->ProbeChannel, FCollisionShape::MakeSphere(CameraBoom->ProbeSize), Query))
        {
            OutResult.Location = Hit.Location;
        }
        else
        {
            OutResult.Location = SmoothedLocation;
        }
    }
    else
    {
        OutResult.Location = SmoothedLocation;
    }
    OutResult.Rotation = SpectatingCameraRotation;
}

FRotator ATPSCharacterBase::GetAimViewRotation() const
{
    return (HasAuthority() || IsLocallyControlled()) ? GetBaseAimRotation() : ReplicatedAimRotation;
}

FTPSAnimationState ATPSCharacterBase::GetAnimationState() const
{
    if (const auto* Anim = Cast<UTPSAnimInstance>(GetMesh()->GetAnimInstance()))
        return Anim->GetTPSAnimationState();
    return FTPSAnimationState();
}

void ATPSCharacterBase::Move(FVector2D Input)
{
    if (!Controller || !IsAlive()) return;
    const FRotator Yaw(0.f, Controller->GetControlRotation().Yaw, 0.f);
    AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), Input.Y);
    AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y), Input.X);
}

void ATPSCharacterBase::Look(FVector2D Input)
{
    AddControllerYawInput(Input.X);
    AddControllerPitchInput(Input.Y);
    // Recoil the player has already pulled down is not recovered again.
    if (RecoilComponent)
    {
        RecoilComponent->NotifyLookInput(Input);
    }
}

void ATPSCharacterBase::SetAimIntent(bool bEnabled) { GetTPSMovement()->SetWantsToAim(bEnabled && IsAlive()); }
void ATPSCharacterBase::SetSprintIntent(bool bEnabled)
{
    if (!bEnabled || !IsAlive())
    {
        bSprintInputDown = bSprintPressAccepted = false;
        GetTPSMovement()->SetWantsToSprint(false);
        return;
    }
    if (!bSprintInputDown)
    {
        bSprintInputDown = true;
        bSprintPressAccepted = TryExitCrouchForAction();
    }
    GetTPSMovement()->SetWantsToSprint(bSprintPressAccepted);
}
void ATPSCharacterBase::SetWalkIntent(bool bEnabled) { GetTPSMovement()->SetWantsToWalk(bEnabled && IsAlive()); }
void ATPSCharacterBase::SetCrouchIntent(bool bEnabled) { if (!IsAlive()) return; if (bEnabled) Crouch(); else UnCrouch(); }

bool ATPSCharacterBase::TryExitCrouchForAction()
{
    if (!IsAlive() || IsActorBeingDestroyed()) return false;
    if (bIsCrouched)
    {
        // Do not clear bWantsToCrouch before CMC's encroachment test. A blocked
        // press stays crouched and does not leave a delayed uncrouch request.
        GetTPSMovement()->UnCrouch();
        if (!IsAlive() || IsActorBeingDestroyed() || bIsCrouched) return false;
    }
    UnCrouch();
    return true;
}

void ATPSCharacterBase::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);
    InitializePlayerAbilitySystem();
    if (const auto* State = GetPlayerState<APDPlayerState>())
        ClothingMaterialComponent->ApplySelection(State->GetClothingSelection());
}

void ATPSCharacterBase::OnRep_PlayerState()
{
    Super::OnRep_PlayerState();
    InitializePlayerAbilitySystem();
    if (const auto* State = GetPlayerState<APDPlayerState>())
        ClothingMaterialComponent->ApplySelection(State->GetClothingSelection());
}

void ATPSCharacterBase::OnRep_Controller()
{
    Super::OnRep_Controller();
    InitializePlayerAbilitySystem();
}

void ATPSCharacterBase::PawnClientRestart()
{
    Super::PawnClientRestart();
    InitializePlayerAbilitySystem();
}

void ATPSCharacterBase::InitializePlayerAbilitySystem()
{
    // The server has the PlayerState at possession; a client receives PlayerState, Controller and
    // Pawn in any order. Each boundary tries, and a missing PlayerState waits for the next one.
    APlayerState* CurrentPlayerState = GetPlayerState();
    if (!CurrentPlayerState) return;
    APDPlayerState* PDPlayerState = Cast<APDPlayerState>(CurrentPlayerState);
    if (!PDPlayerState)
    {
        // A different GameMode PlayerState class has no ASC; abilities stay on the null path.
        if (!bWarnedUnexpectedPlayerState)
        {
            UE_LOG(LogTPSCharacter, Warning,
                TEXT("%s: PlayerState %s is not an APDPlayerState, so the Ability System was not linked. Check the GameMode PlayerStateClass."),
                *GetNameSafe(this), *GetNameSafe(CurrentPlayerState));
            bWarnedUnexpectedPlayerState = true;
        }
        return;
    }
    InitializeAbilitySystem(PDPlayerState->GetPDAbilitySystemComponent(), PDPlayerState);
    // Granting the same source again is a no-op, so every server boundary may try.
    if (HasAuthority() && CharacterAbilitySource->HasAbilityDefinition())
    {
        CharacterAbilitySource->GrantToAbilitySystem(PDPlayerState->GetPDAbilitySystemComponent());
    }
}

void ATPSCharacterBase::Interact_Implementation()
{
    // The target decides what happens. A world item rejects the request while something is held.
    if (UPDInteractionComponent* Interaction = GetInteractionComponent())
    {
        Interaction->TryInteract();
    }
}

void ATPSCharacterBase::DropHeldItem()
{
    if (UPDHeldItemComponent* HeldItems = GetHeldItemComponent())
    {
        HeldItems->TryDropHeldItem();
    }
}

void ATPSCharacterBase::Attack_Implementation()
{
}

bool ATPSCharacterBase::StartAttacking()
{
    if (!IsAlive()) return false;
    UPDHeldItemComponent* HeldItems = GetHeldItemComponent();
    if (HeldItems && HeldItems->HasHeldItem())
    {
        // Recoil subscribes to the shot signal of the held item. Kicking here too would add a second gate.
        return HeldItems->PressHeldItemUse();
    }
    Attack();
    return false;
}

void ATPSCharacterBase::StopAttacking()
{
    if (UPDHeldItemComponent* HeldItems = GetHeldItemComponent())
    {
        HeldItems->ReleaseHeldItemUse();
    }
}

bool ATPSCharacterBase::ReloadHeldItem()
{
    UPDHeldItemComponent* HeldItems = GetHeldItemComponent();
    return HeldItems && HeldItems->TryReloadHeldItem();
}

bool ATPSCharacterBase::UseHeldItemOnTeammate()
{
    UPDHeldItemComponent* HeldItems = GetHeldItemComponent();
    return HeldItems && HeldItems->TryUseHeldItemOnTeammate();
}

bool ATPSCharacterBase::PressCharacterAbility()
{
    if (!IsAlive()) return false;
    return CharacterAbilitySource->PressInput(CharacterAbilityPressedHandle);
}

void ATPSCharacterBase::ReleaseCharacterAbility()
{
    if (!CharacterAbilityPressedHandle.IsValid()) return;
    const FGameplayAbilitySpecHandle PressedHandle = CharacterAbilityPressedHandle;
    CharacterAbilityPressedHandle = FGameplayAbilitySpecHandle();
    CharacterAbilitySource->ReleaseInput(PressedHandle);
}

void ATPSCharacterBase::StartShouldering()
{
    SetAimState(EPDAimState::Shouldered);
}

void ATPSCharacterBase::StopShouldering()
{
    // Aiming turned on by the toggle stays on when the input is released.
    if (GetAimState() == EPDAimState::Shouldered)
    {
        SetAimState(EPDAimState::Idle);
    }
}

void ATPSCharacterBase::ToggleAiming()
{
    SetAimState(GetAimState() == EPDAimState::Aiming ? EPDAimState::Idle : EPDAimState::Aiming);
}

void ATPSCharacterBase::SetAimState(EPDAimState NewAimState)
{
    // 재장전과 조준은 함께 하지 않는다. 재장전 중의 조준 입력은 무시하고 지금 단계를 유지한다.
    if (NewAimState == EPDAimState::Aiming && IsHeldItemReloading())
    {
        return;
    }
    if (NewAimState != EPDAimState::Idle && !CanEnterAimState())
    {
        NewAimState = EPDAimState::Idle;
    }
    const bool bChanged = AimState != NewAimState;
    AimState = NewAimState;
    if (bChanged)
    {
        if (HasAuthority())
        {
            ForceNetUpdate();
            // 조준을 올리면 소생·회복품 사용을 끝낸다(2026-12-07).
            if (NewAimState != EPDAimState::Idle) CancelTimedActionAbilities();
        }
        else if (IsLocallyControlled()) ServerSetAimState(NewAimState);
    }
    // Both raised states share the predicted aim intent, so the server replays the same speed.
    // A throw in progress keeps it raised after the input lets go.
    SetAimIntent(NewAimState != EPDAimState::Idle || IsAimHeldByAction());
}

EPDAimState ATPSCharacterBase::GetAimState() const
{
    if (!IsAlive()) return EPDAimState::Idle;
    if (AimState != EPDAimState::Idle) return AimState;
    if (IsAimHeldByAction()) return EPDAimState::Shouldered;
    return GetTPSMovement()->IsAiming() ? EPDAimState::Aiming : EPDAimState::Idle;
}

void ATPSCharacterBase::ServerSetAimState_Implementation(EPDAimState NewAimState)
{
    if (NewAimState != EPDAimState::Idle && NewAimState != EPDAimState::Shouldered
        && NewAimState != EPDAimState::Aiming) return;
    if (NewAimState != EPDAimState::Idle && !CanEnterAimState()) NewAimState = EPDAimState::Idle;
    if (AimState == NewAimState) return;
    // 이동 속도/예측은 기존 CMC 이동 패킷을 따릅니다. 이 RPC는 표시 단계만 전달합니다.
    AimState = NewAimState;
    ForceNetUpdate();
    // 조준을 올리면 소생·회복품 사용을 끝낸다(2026-12-07).
    if (NewAimState != EPDAimState::Idle) CancelTimedActionAbilities();
}

bool ATPSCharacterBase::IsHeldItemReloading() const
{
    const UPDHeldItemComponent* HeldItems = GetHeldItemComponent();
    const APDWorldItemActor* HeldItem = HeldItems ? HeldItems->GetHeldItem() : nullptr;
    const UPDWeaponMagazineComponent* Magazine = HeldItem ? HeldItem->GetMagazineComponent() : nullptr;
    // 요청한 순간부터 본다. 소유 클라이언트는 서버의 재장전 상태가 오기 전에 조준을 푼다.
    return Magazine && (Magazine->IsReloading() || Magazine->IsReloadRequested());
}

bool ATPSCharacterBase::IsAimHeldByAction() const
{
    const UAbilitySystemComponent* Abilities = GetAbilitySystemComponent();
    return Abilities && Abilities->HasMatchingGameplayTag(TAG_PD_State_Action_AimHeld) && CanEnterAimState();
}

bool ATPSCharacterBase::CanEnterAimState() const
{
    if (!IsAlive()) return false;
    const UPDHeldItemComponent* HeldItems = GetHeldItemComponent();
    const APDWorldItemActor* HeldItem = HeldItems ? HeldItems->GetHeldItem() : nullptr;
    // The right click of an item used on a teammate (heal) is that use, not aiming. Others aim like a gun.
    if (HeldItems && HeldItems->CanUseHeldItemOnTeammate())
    {
        return false;
    }
    return !bRequireHeldItemToAim || HeldItem;
}

void ATPSCharacterBase::UpdateAimState()
{
    // Losing the weapon while raised leaves nothing to aim; drop and destruction both end here.
    // 원격 프록시는 보유품 복제 도착 순서 때문에 수신한 조준 단계를 지우면 안 됩니다.
    if ((HasAuthority() || IsLocallyControlled()) && AimState != EPDAimState::Idle && !CanEnterAimState())
    {
        SetAimState(EPDAimState::Idle);
    }
    // 조준 중에 재장전을 요청하면 조준을 풀고 평상시로 돌아간다. 재장전이 끝나도 다시 조준하지 않는다.
    if ((HasAuthority() || IsLocallyControlled()) && AimState == EPDAimState::Aiming && IsHeldItemReloading())
    {
        SetAimState(EPDAimState::Idle);
    }
    // When a throw takes or releases the hold, the intent follows: on while held, the input's own state after.
    const bool bAimHeld = IsAimHeldByAction();
    if (bAimHeld != bAimHeldByActionLastFrame && IPDAimStateProvider::IsAimChosenHere(this))
    {
        bAimHeldByActionLastFrame = bAimHeld;
        SetAimIntent(AimState != EPDAimState::Idle || bAimHeld);
    }
    const EPDAimState CurrentAimState = GetAimState();
    if (LastBroadcastAimState != CurrentAimState)
    {
        LastBroadcastAimState = CurrentAimState;
        OnAimStateChanged.Broadcast(CurrentAimState);
    }
}

const FPDAimCameraPose& ATPSCharacterBase::GetAimCameraPose(EPDAimState State) const
{
    switch (State)
    {
    case EPDAimState::Shouldered: return ShoulderedCameraPose;
    case EPDAimState::Aiming: return AimingCameraPose;
    case EPDAimState::Idle:
    default: return bIndoorCamera ? IndoorIdleCameraPose : IdleCameraPose;
    }
}

void ATPSCharacterBase::UpdateAimCamera(float DeltaSeconds)
{
    if (!CameraBoom || !FollowCamera) return;
    const FPDAimCameraPose& TargetPose = GetAimCameraPose(GetAimState());
    FVector TargetSocketOffset = TargetPose.SocketOffset;
    float TargetArmLength = TargetPose.ArmLength;
    const UPDTraversalComponent* Traversal = FindComponentByClass<UPDTraversalComponent>();
    if (Traversal && Traversal->IsTraversing())
    {
        TargetSocketOffset += TraversalCameraSocketOffset;
        TargetArmLength += TraversalCameraArmExtension;
    }
    const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
    const float TargetFieldOfView = TargetPose.FieldOfView * (Settings ? Settings->GetFieldOfViewScale() : 1.f);
    // Nothing to compute once the camera has settled.
    if (FMath::IsNearlyEqual(CameraBoom->TargetArmLength, TargetArmLength, AimCameraSettleTolerance)
        && CameraBoom->SocketOffset.Equals(TargetSocketOffset, AimCameraSettleTolerance)
        && FMath::IsNearlyEqual(FollowCamera->FieldOfView, TargetFieldOfView, AimCameraSettleTolerance)) return;
    CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArmLength, DeltaSeconds, AimCameraInterpSpeed);
    CameraBoom->SocketOffset = FMath::VInterpTo(CameraBoom->SocketOffset, TargetSocketOffset, DeltaSeconds, AimCameraInterpSpeed);
    FollowCamera->SetFieldOfView(FMath::FInterpTo(FollowCamera->FieldOfView, TargetFieldOfView, DeltaSeconds, AimCameraInterpSpeed));
}

bool ATPSCharacterBase::SetAnimationProfile(UTPSAnimationProfile* NewProfile)
{
    if (!HasAuthority() || bChangingPresentation) return false;
    TGuardValue<bool> ChangeGuard(bChangingPresentation, true);
    if (AnimationProfile == NewProfile) return true;
    if (AnimationAction.bActive) FinishAnimationAction(AnimationAction.Revision, true);
    AnimationProfile = NewProfile;
    OnRep_AnimationProfile();
    ForceNetUpdate();
    return true;
}

void ATPSCharacterBase::OnRep_AnimationProfile()
{
    if (UAnimInstance* Anim = GetMesh()->GetAnimInstance())
    {
        if (LinkedWeaponLayer) Anim->UnlinkAnimClassLayers(LinkedWeaponLayer);
        LinkedWeaponLayer = AnimationProfile ? AnimationProfile->WeaponAnimationLayer : nullptr;
        if (LinkedWeaponLayer) Anim->LinkAnimClassLayers(LinkedWeaponLayer);
    }
}

float ATPSCharacterBase::GetPresentationTime() const
{
    const AGameStateBase* State = GetWorld() ? GetWorld()->GetGameState() : nullptr;
    return State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

int32 ATPSCharacterBase::PlayAnimationAction(FName Action)
{
    if (!HasAuthority() || !AnimationProfile || bChangingPresentation) return 0;
    const FTPSMontageDefinition* Definition = AnimationProfile->Actions.Find(Action);
    if (!Definition) return 0;
    const FTPSMontageDefinition ChosenDefinition = *Definition;
    return PlayAnimationMontage(Action, ChosenDefinition.Montage, ChosenDefinition.PlayRate, ChosenDefinition.bFullBody);
}

int32 ATPSCharacterBase::PlayAnimationMontage(FName Action, UAnimMontage* Montage, float PlayRate, bool bFullBody)
{
    if (!HasAuthority() || bChangingPresentation) return 0;
    TGuardValue<bool> ChangeGuard(bChangingPresentation, true);
    // This API does not claim to synchronize root-motion traversal; that needs a movement action.
    if (!IsSupportedPresentationMontage(Montage, PlayRate)) return 0;
    if (AnimationAction.bActive) FinishAnimationAction(AnimationAction.Revision, true);
    AnimationAction.Revision = AnimationAction.Revision == MAX_int32 ? 1 : AnimationAction.Revision + 1;
    AnimationAction.Action = Action;
    AnimationAction.Montage = Montage;
    AnimationAction.PlayRate = PlayRate;
    AnimationAction.ServerStartTime = GetPresentationTime();
    AnimationAction.bFullBody = bFullBody;
    AnimationAction.bActive = true;
    OnRep_AnimationAction();
    const int32 Token = AnimationAction.Revision;
    GetWorldTimerManager().SetTimer(ActionTimer, FTimerDelegate::CreateWeakLambda(this, [this, Token]
    {
        FinishAnimationAction(Token, false);
    }), Montage->GetPlayLength() / (PlayRate * Montage->RateScale), false);
    ForceNetUpdate();
    return Token;
}

bool ATPSCharacterBase::CancelAnimationAction(int32 Revision)
{
    if (!HasAuthority() || bChangingPresentation || !AnimationAction.bActive || Revision != AnimationAction.Revision) return false;
    FinishAnimationAction(Revision, true);
    return true;
}

void ATPSCharacterBase::FinishAnimationAction(int32 Revision, bool bInterrupted)
{
    if (!HasAuthority() || !AnimationAction.bActive || Revision != AnimationAction.Revision) return;
    const FName FinishedAction = AnimationAction.Action;
    {
        TGuardValue<bool> ChangeGuard(bChangingPresentation, true);
        GetWorldTimerManager().ClearTimer(ActionTimer);
        AnimationAction.bActive = false;
        OnRep_AnimationAction();
        ForceNetUpdate();
    }
    OnAnimationActionFinished.Broadcast(Revision, FinishedAction, bInterrupted);
}

void ATPSCharacterBase::OnRep_AnimationAction()
{
    UAnimInstance* Anim = GetMesh()->GetAnimInstance();
    if (!Anim || GetNetMode() == NM_DedicatedServer) return;
    if (PresentedMontage.IsValid() && (!AnimationAction.bActive || LastPresentedRevision != AnimationAction.Revision))
    {
        Anim->Montage_Stop(0.15f, PresentedMontage.Get());
        PresentedMontage.Reset();
    }
    if (!AnimationAction.bActive || !AnimationAction.Montage || LastPresentedRevision == AnimationAction.Revision) return;
    const float Position = FMath::Max(0.f, GetPresentationTime() - AnimationAction.ServerStartTime)
        * AnimationAction.PlayRate * AnimationAction.Montage->RateScale;
    LastPresentedRevision = AnimationAction.Revision;
    if (Position >= AnimationAction.Montage->GetPlayLength()) return;
    if (Anim->Montage_Play(AnimationAction.Montage, AnimationAction.PlayRate,
        EMontagePlayReturnType::MontageLength, Position, true) > 0.f)
    {
        PresentedMontage = AnimationAction.Montage;
    }
}

bool ATPSCharacterBase::PlayAnimationPulse(FName Action)
{
    if (!HasAuthority() || !AnimationProfile || IsFullBodyActionActive()) return false;
    const FTPSMontageDefinition* Definition = AnimationProfile->Actions.Find(Action);
    if (!Definition || Definition->bFullBody || !IsSupportedPresentationMontage(Definition->Montage, Definition->PlayRate)) return false;
    // Pulses must use their own slot group so they cannot interrupt a durable action.
    if (AnimationAction.bActive && AnimationAction.Montage
        && AnimationAction.Montage->GetGroupName() == Definition->Montage->GetGroupName()) return false;
    MulticastAnimationPulse(Definition->Montage, Definition->PlayRate);
    return true;
}

void ATPSCharacterBase::MulticastAnimationPulse_Implementation(UAnimMontage* Montage, float PlayRate)
{
    if (GetNetMode() != NM_DedicatedServer)
    {
        if (UAnimInstance* Anim = GetMesh()->GetAnimInstance())
            Anim->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, 0.f, true);
    }
}

void ATPSCharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(ATPSCharacterBase, AimState, COND_SkipOwner);
    DOREPLIFETIME_CONDITION(ATPSCharacterBase, ReplicatedAimRotation, COND_SkipOwner);
    DOREPLIFETIME(ATPSCharacterBase, AnimationProfile);
    DOREPLIFETIME(ATPSCharacterBase, AnimationAction);
    DOREPLIFETIME(ATPSCharacterBase, bFlashlightOn);
}

void ATPSCharacterBase::Jump()
{
    if (TryExitCrouchForAction()) Super::Jump();
    else StopJumping();
}

void ATPSCharacterBase::CheckJumpInput(float DeltaTime)
{
    // Autonomous/server move replay checks jumping before PerformMovement's
    // posture update. Apply the already-requested uncrouch before that check.
    if (bPressedJump && bIsCrouched && !GetTPSMovement()->bWantsToCrouch
        && !TryExitCrouchForAction())
    {
        StopJumping();
        return;
    }
    Super::CheckJumpInput(DeltaTime);
}
