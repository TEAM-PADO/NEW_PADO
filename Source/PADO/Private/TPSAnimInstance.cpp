#include "TPSAnimInstance.h"
#include "Traversal/PDTraversalComponent.h"

#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Character/Experiments/PDPointFireTestComponent.h"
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
	bWeaponObstructed = false;
	bAiming = bWantsToAim = false;
	AimRotation = FRotator::ZeroRotator;
	AimYaw = AimPitch = 0.0f;
	bTPSCharacterOwner = false;
	TPSAnimationProfile = nullptr;
	TPSAimWeight = 0.0f;
	TPSHoldArmsWeight = 1.0f;
	SearchedHeldPose = EPDHeldPose::Default;
	TPSLeftHandIKWeight = 0.0f;
	TPSRightHandIKWeight = 0.0f;
	TPSLeftHandTargetRelative = FTransform::Identity;
	TPSRightHandOffset = FTransform::Identity;
	ResetHandGripState();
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
		bWeaponObstructed = false;
		bAiming = bWantsToAim = false;
		AimRotation = FRotator::ZeroRotator;
		AimYaw = AimPitch = 0.0f;
		TPSAnimationProfile = nullptr;
		TPSAimWeight = 0.0f;
		TPSHoldArmsWeight = 1.0f;
		SearchedHeldPose = EPDHeldPose::Default;
		TPSLeftHandIKWeight = 0.0f;
		TPSRightHandIKWeight = 0.0f;
		TPSLeftHandTargetRelative = FTransform::Identity;
		TPSRightHandOffset = FTransform::Identity;
		ResetHandGripState();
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
	UPDHeldItemComponent* HeldItems = PDCharacter ? PDCharacter->GetHeldItemComponent() : nullptr;
	const APDWorldItemActor* HeldItem = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDItemDefinition* ItemDefinition = HeldItem ? HeldItem->GetItemDefinition() : nullptr;
	HeldPose = IsValid(ItemDefinition) ? ItemDefinition->Presentation.HeldPose : EPDHeldPose::Default;

	const ATPSCharacterBase* TPSCharacter = Cast<ATPSCharacterBase>(Character);
	const UPDPointFireTestComponent* PointFire = Character->FindComponentByClass<UPDPointFireTestComponent>();
	const bool bPointFirePose = PointFire && PointFire->IsPointFireRaised();
	bTPSCharacterOwner = TPSCharacter != nullptr;
	const UTPSCharacterMovementComponent* TPSMovement = Cast<UTPSCharacterMovementComponent>(Movement);
	NewState.AimRotation = TPSCharacter ? TPSCharacter->GetAimViewRotation() : Character->GetBaseAimRotation();
	NewState.AimRotation.Normalize();
	NewState.bAiming = bPointFirePose || (TPSMovement && TPSMovement->IsAiming());
	if (TPSMovement)
	{
		NewState.bWantsToWalk = TPSMovement->IsWalkingRequested();
		NewState.bWantsToSprint = TPSMovement->IsSprintingRequested();
		NewState.bWantsToAim = bPointFirePose || TPSMovement->IsAimingRequested();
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
	bWeaponObstructed = LifeState == EPDLifeState::Alive && HeldItems && HeldItems->IsFireObstructed();
	// Reuse the existing upper-body mask with the existing Idle pose. Movement and the
	// camera retain the requested aim state; only weapon presentation is lowered.
	TPSAimWeight = (NewState.bAiming || bWeaponObstructed) && !bFullBodyAction
		? (TPSAnimationProfile ? FMath::Clamp(TPSAnimationProfile->AimWeight, 0.0f, 1.0f) : 1.0f)
		: 0.0f;
	// Hold only fills in arms missing from locomotion. Wall carry uses the interpolated
	// upper-body blend above; overriding Hold here would snap the arms before that blend.
	TPSHoldArmsWeight = CurrentDatabaseTags.Contains(GetWeaponBodyDatabaseTag()) ? 0.0f : 1.0f;
	TPSState = NewState;
	AimState = TPSCharacter && !bWeaponObstructed ? TPSCharacter->GetAimState() : EPDAimState::Idle;
	if (bPointFirePose && !bWeaponObstructed)
	{
		// The animation Blueprint already has a raised, non-ADS upper-body pose.
		AimState = EPDAimState::Shouldered;
	}
	bAiming = NewState.bAiming;
	bWantsToAim = NewState.bWantsToAim;
	AimRotation = NewState.AimRotation;
	AimYaw = NewState.AimYaw;
	AimPitch = NewState.AimPitch;
	// Resolve after publishing this frame's aim/state, so Blueprint selection sees current values.
	const USkeletalMeshComponent* AttachmentMesh = HeldItems && ItemDefinition
		? Cast<USkeletalMeshComponent>(HeldItems->GetAttachmentComponentForItem(ItemDefinition)) : nullptr;
	UpdateWeaponHandIK(DeltaSeconds, HeldItem, AttachmentMesh, bFullBodyAction);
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

FName UTPSAnimInstance::SelectLeftHandGrip_Implementation() const
{
	static const FName DefaultGrip(TEXT("LH_Default"));
	static const FName AimGrip(TEXT("LH_Aim"));
	return bLeftHandGripOverridden ? LeftHandGripOverride : (bAiming && !bWeaponObstructed ? AimGrip : DefaultGrip);
}

FName UTPSAnimInstance::GetWeaponBodyDatabaseTag()
{
	static const FName Tag(TEXT("WeaponBody"));
	return Tag;
}

void UTPSAnimInstance::SetLeftHandGripOverride(FName GripName)
{
	// An action may start in the same frame as pickup, before the first animation update.
	// Synchronize first so that update does not mistake this request for the previous item's override.
	const APDCharacterBase* Character = Cast<APDCharacterBase>(TryGetPawnOwner());
	const UPDHeldItemComponent* Hand = Character ? Character->GetHeldItemComponent() : nullptr;
	const APDWorldItemActor* Item = Hand ? Hand->GetHeldItem() : nullptr;
	const USkeletalMeshComponent* AttachmentMesh = Item
		? Cast<USkeletalMeshComponent>(Hand->GetAttachmentComponentForItem(Item->GetItemDefinition())) : nullptr;
	SynchronizeHandGripContext(Item, AttachmentMesh);
	bLeftHandGripOverridden = true;
	LeftHandGripOverride = GripName;
}

void UTPSAnimInstance::ClearLeftHandGripOverride()
{
	bLeftHandGripOverridden = false;
	LeftHandGripOverride = NAME_None;
}

void UTPSAnimInstance::ResetHandGripState()
{
	ClearLeftHandGripOverride();
	PreviousGripItem.Reset();
	PreviousGripBody.Reset();
	PreviousGripBodyAsset.Reset();
	ActiveLeftHandGrip = NAME_None;
	TPSLeftHandIKWeight = 0.0f;
	TPSLeftHandTargetRelative = LeftHandBlendStart = FTransform::Identity;
	LeftHandBlendElapsed = 0.0f;
	bHasLeftHandTarget = false;
}

void UTPSAnimInstance::SynchronizeHandGripContext(const APDWorldItemActor* Item,
	const USkeletalMeshComponent* AttachmentMesh)
{
	USkeletalMesh* BodyAsset = IsValid(AttachmentMesh) ? AttachmentMesh->GetSkeletalMeshAsset() : nullptr;
	if (PreviousGripItem.Get() != Item || PreviousGripBody.Get() != AttachmentMesh || PreviousGripBodyAsset.Get() != BodyAsset)
	{
		// A new item/body must never inherit an action override or blend from the old item/body.
		ResetHandGripState();
		PreviousGripItem = Item;
		PreviousGripBody = AttachmentMesh;
		PreviousGripBodyAsset = BodyAsset;
	}
}

void UTPSAnimInstance::UpdateWeaponHandIK(float DeltaSeconds, const APDWorldItemActor* Item,
	const USkeletalMeshComponent* AttachmentMesh, bool bFullBodyAction)
{
	SynchronizeHandGripContext(Item, AttachmentMesh);
	TPSRightHandIKWeight = 0.0f;
	TPSRightHandOffset = FTransform::Identity;
	const UPDItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	const UMeshComponent* ItemMesh = IsValid(Item) ? Item->GetItemMesh() : nullptr;
	if (bFullBodyAction || !IsValid(Definition) || !Definition->Presentation.HandIK.bEnabled ||
		!IsValid(AttachmentMesh) || AttachmentMesh->GetBoneIndex(TEXT("hand_r")) == INDEX_NONE ||
		!IsValid(ItemMesh) || !ItemMesh->IsAttachedTo(AttachmentMesh))
	{
		ActiveLeftHandGrip = NAME_None;
		TPSLeftHandIKWeight = 0.0f;
		bHasLeftHandTarget = false;
		return;
	}

	const FPDWeaponHandIKSettings& IK = Definition->Presentation.HandIK;
	TPSRightHandOffset = IK.RightHandOffset;
	TPSRightHandIKWeight = FMath::Clamp(IK.RightHandWeight, 0.0f, 1.0f);
	const FName SelectedGrip = SelectLeftHandGrip();
	const float BlendTime = FMath::IsFinite(LeftHandGripBlendTime) ? FMath::Max(0.0f, LeftHandGripBlendTime) : 0.15f;
	const float Step = FMath::Max(0.0f, DeltaSeconds);
	float DesiredWeight = 0.0f;
	if (!SelectedGrip.IsNone() && ItemMesh->DoesSocketExist(SelectedGrip))
	{
		// No mesh-origin or other-grip fallback: the chosen name is the complete contract.
		const FTransform DesiredTarget = (IK.LeftHandTarget * ItemMesh->GetSocketTransform(SelectedGrip))
			.GetRelativeTransform(AttachmentMesh->GetSocketTransform(TEXT("hand_r")));
		if (!bHasLeftHandTarget)
		{
			TPSLeftHandTargetRelative = DesiredTarget;
			LeftHandBlendElapsed = BlendTime;
			bHasLeftHandTarget = true;
		}
		else if (SelectedGrip != ActiveLeftHandGrip)
		{
			LeftHandBlendStart = TPSLeftHandTargetRelative;
			LeftHandBlendElapsed = 0.0f;
		}
		LeftHandBlendElapsed += Step;
		const float Alpha = BlendTime > UE_SMALL_NUMBER ? FMath::Clamp(LeftHandBlendElapsed / BlendTime, 0.0f, 1.0f) : 1.0f;
		// Re-read the destination every frame so sockets on animated weapon bones keep moving.
		TPSLeftHandTargetRelative.Blend(LeftHandBlendStart, DesiredTarget, Alpha);
		const float ProfileWeight = TPSAnimationProfile ? TPSAnimationProfile->LeftHandIKWeight : 1.0f;
		DesiredWeight = FMath::Clamp(IK.LeftHandWeight, 0.0f, 1.0f) * FMath::Clamp(ProfileWeight, 0.0f, 1.0f);
	}
	ActiveLeftHandGrip = SelectedGrip;
	TPSLeftHandIKWeight = BlendTime > UE_SMALL_NUMBER
		? FMath::FInterpConstantTo(TPSLeftHandIKWeight, DesiredWeight, Step, 1.0f / BlendTime) : DesiredWeight;
	// Keep the previous target while fading out; never pull a releasing hand toward the origin.
	if (DesiredWeight == 0.0f && TPSLeftHandIKWeight <= UE_SMALL_NUMBER)
	{
		bHasLeftHandTarget = false;
	}
}
