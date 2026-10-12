#include "TPSAnimInstance.h"
#include "Traversal/PDTraversalComponent.h"

#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "TPSAnimationProfile.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"

void UTPSAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	TPSState = FTPSAnimationState();
    LifeState = EPDLifeState::Alive;
    bReviving = bBeingRevived = false;
	HeldPose = EPDHeldPose::Default;
	AimState = EPDAimState::Idle;
	bAiming = bWantsToAim = false;
	AimRotation = FRotator::ZeroRotator;
	AimYaw = AimPitch = 0.0f;
	bTPSCharacterOwner = false;
	TPSAnimationProfile = nullptr;
	TPSAimWeight = 0.0f;
	TPSLeftHandIKWeight = 0.0f;
	PreviousCharacter.Reset();
	bHasPreviousState = false;
    InitializeLocomotion();
}

void UTPSAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// NativeUpdateAnimation runs before parallel graph update. All UObject reads stay here.
	ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Character || !Movement)
	{
		bTPSCharacterOwner = false;
		TPSState = FTPSAnimationState();
        LifeState = EPDLifeState::Alive;
        bReviving = bBeingRevived = false;
		HeldPose = EPDHeldPose::Default;
		AimState = EPDAimState::Idle;
		bAiming = bWantsToAim = false;
		AimRotation = FRotator::ZeroRotator;
		AimYaw = AimPitch = 0.0f;
		TPSAnimationProfile = nullptr;
		TPSAimWeight = 0.0f;
		TPSLeftHandIKWeight = 0.0f;
		PreviousCharacter.Reset();
		bHasPreviousState = false;
        HasOwningActor = false;
		return;
	}

	const bool bSameCharacter = bHasPreviousState && PreviousCharacter.Get() == Character;
	const FTPSAnimationState PreviousState = TPSState;
	FTPSAnimationState NewState;
	NewState.ActorTransform = Character->GetActorTransform();
	NewState.Velocity = Character->GetVelocity();
	NewState.Acceleration = Movement->GetCurrentAcceleration();
	NewState.LocalVelocity = NewState.ActorTransform.InverseTransformVectorNoScale(NewState.Velocity);
	NewState.LocalAcceleration = NewState.ActorTransform.InverseTransformVectorNoScale(NewState.Acceleration);
	NewState.Speed = NewState.Velocity.Size2D();
	NewState.MaxSpeed = Movement->GetMaxSpeed();
	NewState.MaxAcceleration = Movement->GetMaxAcceleration();
	NewState.MaxDeceleration = Movement->GetMaxBrakingDeceleration();
	NewState.MovementMode = Movement->MovementMode;
	NewState.CustomMovementMode = Movement->CustomMovementMode;
	NewState.bWantsToCrouch = Movement->bWantsToCrouch;
	NewState.bCrouched = Character->bIsCrouched;
	NewState.bFalling = Movement->IsFalling();
	NewState.bJustLanded = bSameCharacter && PreviousState.bFalling && Movement->IsMovingOnGround();
	NewState.LandVelocity = bSameCharacter ? PreviousState.LandVelocity : FVector::ZeroVector;
	if (NewState.bJustLanded)
	{
		NewState.LandVelocity = PreviousState.Velocity;
	}

	NewState.bHasGround = Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor();
	NewState.GroundLocation = Character->GetActorLocation();
	if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
	{
		NewState.GroundLocation -= Character->GetActorUpVector() * Capsule->GetScaledCapsuleHalfHeight();
	}
	NewState.GroundNormal = Character->GetActorUpVector();
	if (NewState.bHasGround)
	{
		NewState.GroundLocation = Movement->CurrentFloor.HitResult.ImpactPoint;
		NewState.GroundNormal = Movement->CurrentFloor.HitResult.ImpactNormal;
	}

	const APDCharacterBase* PDCharacter = Cast<APDCharacterBase>(Character);
    const UPDHealthComponent* Health = PDCharacter ? PDCharacter->GetHealthComponent() : nullptr;
    LifeState = Health ? Health->GetLifeState() : EPDLifeState::Alive;
    bReviving = Health && Health->IsReviving();
    bBeingRevived = Health && Health->IsBeingRevived();
	const UPDHeldItemComponent* HeldItems = PDCharacter ? PDCharacter->GetHeldItemComponent() : nullptr;
	const APDWorldItemActor* HeldItem = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDItemDefinition* ItemDefinition = HeldItem ? HeldItem->GetItemDefinition() : nullptr;
	HeldPose = IsValid(ItemDefinition) ? ItemDefinition->Presentation.HeldPose : EPDHeldPose::Default;

	const ATPSCharacterBase* TPSCharacter = Cast<ATPSCharacterBase>(Character);
	bTPSCharacterOwner = TPSCharacter != nullptr;
	const UTPSCharacterMovementComponent* TPSMovement = Cast<UTPSCharacterMovementComponent>(Movement);
	NewState.AimRotation = TPSCharacter ? TPSCharacter->GetAimViewRotation() : Character->GetBaseAimRotation();
	NewState.AimRotation.Normalize();
	NewState.bAiming = TPSMovement && TPSMovement->IsAiming();
	if (TPSMovement)
	{
		NewState.bWantsToWalk = TPSMovement->IsWalkingRequested();
		NewState.bWantsToSprint = TPSMovement->IsSprintingRequested();
		NewState.bWantsToAim = TPSMovement->IsAimingRequested();
		NewState.Gait = TPSMovement->IsSprinting() ? ETPSGait::Sprint
			: (NewState.bCrouched || NewState.bAiming || TPSMovement->IsWalkingRequested()) ? ETPSGait::Walk
			: ETPSGait::Run;
	}
	else
	{
		NewState.Gait = NewState.bCrouched ? ETPSGait::Walk : ETPSGait::Run;
	}

	const FRotator ActorRotation = NewState.ActorTransform.Rotator();
	NewState.OrientationIntent = FRotator(0.0f, ActorRotation.Yaw, 0.0f);
	if (NewState.bAiming || !Movement->bOrientRotationToMovement)
	{
		NewState.OrientationIntent.Yaw = NewState.AimRotation.Yaw;
	}
	else if (!NewState.Acceleration.IsNearlyZero())
	{
		NewState.OrientationIntent.Yaw = NewState.Acceleration.Rotation().Yaw;
	}
	else if (NewState.Speed > UE_KINDA_SMALL_NUMBER)
	{
		NewState.OrientationIntent.Yaw = NewState.Velocity.Rotation().Yaw;
	}

	const FRotator RelativeAim = (NewState.AimRotation - ActorRotation).GetNormalized();
	NewState.AimYaw = RelativeAim.Yaw;
	NewState.AimPitch = FMath::Clamp(RelativeAim.Pitch, -90.0, 90.0);

	TPSAnimationProfile = TPSCharacter ? TPSCharacter->GetAnimationProfile() : nullptr;
	const UPDTraversalComponent* Traversal = Character->FindComponentByClass<UPDTraversalComponent>();
	const bool bFullBodyAction = LifeState != EPDLifeState::Alive || (Traversal && Traversal->IsTraversing()) || (TPSCharacter && TPSCharacter->IsFullBodyActionActive());
	TPSAimWeight = NewState.bAiming && !bFullBodyAction
		? (TPSAnimationProfile ? FMath::Clamp(TPSAnimationProfile->AimWeight, 0.0f, 1.0f) : 1.0f)
		: 0.0f;
	TPSLeftHandIKWeight = TPSAnimationProfile && !bFullBodyAction
		? FMath::Clamp(TPSAnimationProfile->LeftHandIKWeight, 0.0f, 1.0f)
		: 0.0f;

	TPSState = NewState;
	AimState = TPSCharacter ? TPSCharacter->GetAimState() : EPDAimState::Idle;
	bAiming = NewState.bAiming;
	bWantsToAim = NewState.bWantsToAim;
	AimRotation = NewState.AimRotation;
	AimYaw = NewState.AimYaw;
	AimPitch = NewState.AimPitch;
	PreviousCharacter = Character;
	bHasPreviousState = true;
    TPSUpdatePropertiesFromCharacter();
    TPSUpdateCVarDrivenVariables();
    if (HasOwningActor && !UseThreadSafeUpdateAnimation) TPSUpdateLogic();
}

void UTPSAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);
    if (HasOwningActor && UseThreadSafeUpdateAnimation) TPSUpdateLogic();
}
