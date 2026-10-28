#include "PDMetaHumanAnimInstance.h"

#include "Components/SkeletalMeshComponent.h"
#include "Character/PDCharacterBase.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/PDWorldItemActor.h"
#include "TPSAnimInstance.h"

void UPDMetaHumanAnimInstance::ResetHandInputs()
{
	TPSLeftHandIKWeight = TPSRightHandIKWeight = 0.0f;
	TPSLeftHandTargetRelative = TPSRightHandOffset = FTransform::Identity;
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
	}
}
