#include "Traversal/PDAnimNotifyState_TraversalBlendOut.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/BlendProfile.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

void UPDAnimNotifyState_TraversalBlendOut::NotifyTick(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    float Delta, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyTick(Mesh, Animation, Delta, EventReference);
    const ACharacter* Character = Mesh ? Cast<ACharacter>(Mesh->GetOwner()) : nullptr;
    UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    UAnimMontage* Montage = Cast<UAnimMontage>(Animation);
    if (!Character || !Anim || !Montage || !Anim->Montage_IsPlaying(Montage)) return;
    const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    if (!Movement) return;
    const bool bExit = BlendOutCondition == EPDTraversalBlendOutCondition::ForceBlendOut
        || (BlendOutCondition == EPDTraversalBlendOutCondition::WithMovementInput && !Movement->GetCurrentAcceleration().IsNearlyZero(0.1f))
        || (BlendOutCondition == EPDTraversalBlendOutCondition::IfFalling && Movement->IsFalling());
    if (!bExit) return;
    FMontageBlendSettings Settings;
    Settings.Blend.BlendTime = BlendOutTime;
    Settings.Blend.BlendOption = EAlphaBlendOption::HermiteCubic;
    Settings.BlendProfile = const_cast<UBlendProfile*>(Anim->GetBlendProfileByName(BlendProfile));
    Anim->Montage_StopWithBlendSettings(Settings, Montage);
}
