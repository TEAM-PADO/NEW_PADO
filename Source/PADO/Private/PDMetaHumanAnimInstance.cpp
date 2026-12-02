#include "PDMetaHumanAnimInstance.h"

#include "Components/SkeletalMeshComponent.h"
#include "Character/PDCharacterBase.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "TPSAnimInstance.h"

void UPDMetaHumanAnimInstance::ResetHandInputs()
{
	TPSLeftHandIKWeight = TPSRightHandIKWeight = 0.0f;
	TPSLeftHandTargetRelative = TPSRightHandOffset = FTransform::Identity;
	LeftHandGripIndex = 0;
	LeftHandGripWeight = 0.0f;
	LeftGripWeight_Handguard = LeftGripWeight_Vertical = LeftGripWeight_Angled = 0.0f;
	LeftGripWeight_Pump = LeftGripWeight_PistolSupport = LeftGripWeight_Forend = 0.0f;
}

void UPDMetaHumanAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	ResetHandInputs();
	if (const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner()))
	{
		USkeletalMeshComponent* Body = GetSkelMeshComponent();
		USkeletalMeshComponent* Source = Character->GetMesh();
		if (Body && Source && Body != Source)
		{
			Body->AddTickPrerequisiteComponent(Source);
		}
	}
}

void UPDMetaHumanAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	ResetHandInputs();
	const APDCharacterBase* Character = Cast<APDCharacterBase>(TryGetPawnOwner());
	const UPDHeldItemComponent* Hand = Character ? Character->GetHeldItemComponent() : nullptr;
	const APDWorldItemActor* Item = Hand ? Hand->GetHeldItem() : nullptr;
	const UTPSAnimInstance* Source = Character && Character->GetMesh()
		? Cast<UTPSAnimInstance>(Character->GetMesh()->GetAnimInstance()) : nullptr;
	if (Source && Item && Hand->GetAttachmentComponentForItem(Item->GetItemDefinition()) == GetSkelMeshComponent())
	{
		// All UObject reads happen here on the game thread. The post-process graph
		// only reads this snapshot, then solves against its current evaluated body pose.
		TPSLeftHandIKWeight = Source->TPSLeftHandIKWeight;
		TPSRightHandIKWeight = Source->TPSRightHandIKWeight;
		TPSLeftHandTargetRelative = Source->TPSLeftHandTargetRelative;
		TPSRightHandOffset = Source->TPSRightHandOffset;
		// Finger grip pose follows the left hand IK weight. Reload animations release the hand through a curve that the
		// hand rig reads directly (the IK weight itself stays at 1), so the grip fades with that curve too.
		const UPDItemDefinition* Definition = Item->GetItemDefinition();
		const EPDLeftHandGrip Grip = Definition ? Definition->Presentation.HandIK.LeftHandGrip : EPDLeftHandGrip::None;
		if (Grip != EPDLeftHandGrip::None)
		{
			const float Release = ReleaseLeftHandCurve.IsNone() ? 0.0f : FMath::Clamp(Source->GetCurveValue(ReleaseLeftHandCurve), 0.0f, 1.0f);
			LeftHandGripIndex = static_cast<int32>(Grip) - 1;
			LeftHandGripWeight = TPSLeftHandIKWeight * (1.0f - Release);
			switch (Grip)
			{
			case EPDLeftHandGrip::Handguard: LeftGripWeight_Handguard = LeftHandGripWeight; break;
			case EPDLeftHandGrip::Vertical: LeftGripWeight_Vertical = LeftHandGripWeight; break;
			case EPDLeftHandGrip::Angled: LeftGripWeight_Angled = LeftHandGripWeight; break;
			case EPDLeftHandGrip::Pump: LeftGripWeight_Pump = LeftHandGripWeight; break;
			case EPDLeftHandGrip::PistolSupport: LeftGripWeight_PistolSupport = LeftHandGripWeight; break;
			case EPDLeftHandGrip::Forend: LeftGripWeight_Forend = LeftHandGripWeight; break;
			default: break;
			}
		}
	}
}
