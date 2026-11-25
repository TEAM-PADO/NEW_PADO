#include "PDRaiderGripComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"

namespace
{
	// The retargeted crouch drops the chest while Body stays in the same local frame.
	const FVector CrouchedGripOffset(0.0, -3.0, -52.0);
	constexpr float GripPostureBlendSpeed = 15.0f;

	const USceneComponent* ResolveGripPart(const FComponentReference& Reference, AActor* Owner, FName DefaultPart)
	{
		if (Reference.ComponentProperty.IsNone() && Reference.PathToComponent.IsEmpty() &&
			!Reference.OtherActor.IsValid() && !Reference.OverrideComponent.IsValid())
		{
			// Older level instances may still have empty references from before the grip was wired.
			return FindObjectFast<USceneComponent>(Owner, DefaultPart);
		}
		return Cast<USceneComponent>(Reference.GetComponent(Owner));
	}
}

bool UPDRaiderGripComponent::GetLeftPalmInRightHand(const USkeletalMeshComponent& Body, FTransform& OutTarget) const
{
	AActor* Owner = GetOwner();
	if (!Owner) return false;
	const USceneComponent* Mount = ResolveGripPart(Weapon, Owner, TEXT("FabFlamer"));
	const USceneComponent* Palm = ResolveGripPart(LeftHandGrip, Owner, TEXT("LeftHandGrip"));
	if (!IsValid(Mount) || !IsValid(Palm) || Mount->GetAttachParent() != &Body
		|| Mount->GetAttachSocketName() != TEXT("hand_r") || Palm->GetAttachParent() != Mount)
	{
		return false;
	}

	OutTarget = Palm->GetRelativeTransform() * Mount->GetRelativeTransform();
	OutTarget.SetScale3D(FVector::OneVector);
	return true;
}

void UPDRaiderGripAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const bool bHadRightHandPose = RightHandAlpha > 0.0f;
	RightHandAlpha = LeftHandAlpha = 0.0f;

	const AActor* Owner = GetOwningActor();
	const USkeletalMeshComponent* Body = GetSkelMeshComponent();
	const UPDRaiderGripComponent* Grip = Owner ? Owner->FindComponentByClass<UPDRaiderGripComponent>() : nullptr;
	if (!Grip || !Body || Grip->GetAttachParent() != Body) return;

	const ACharacter* Character = Cast<ACharacter>(Owner);
	FVector HandTarget = Grip->GetRelativeLocation();
	if (Character && Character->bIsCrouched)
	{
		HandTarget += CrouchedGripOffset;
	}
	RightHandPosition = bHadRightHandPose
		? FMath::VInterpTo(RightHandPosition, HandTarget, DeltaSeconds, GripPostureBlendSpeed)
		: HandTarget;
	RightWristRotation = Grip->GetRelativeRotation();
	RightHandAlpha = 1.0f;
	if (Grip->GetLeftPalmInRightHand(*Body, LeftPalmInRightHand)) LeftHandAlpha = 1.0f;
}
