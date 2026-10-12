#include "Traversal/PDTraversalPoseChannels.h"
#include "Chooser.h"
#include "Character/Interface/PDLocomotionAnimInterface.h"

FVector UPDTraversalPositionChannel::BP_GetWorldPositionFromContext_Implementation(FChooserEvaluationContext& Context) const
{
    UObject* Anim = Context.GetFirstObjectParam();
    return Anim && Anim->GetClass()->ImplementsInterface(UPDLocomotionAnimInterface::StaticClass())
        ? IPDLocomotionAnimInterface::Execute_GetInteractionTransform(Anim).GetLocation() : FVector::ZeroVector;
}
FQuat UPDTraversalHeadingChannel::BP_GetWorldRotationFromContext_Implementation(FChooserEvaluationContext& Context) const
{
    UObject* Anim = Context.GetFirstObjectParam();
    return Anim && Anim->GetClass()->ImplementsInterface(UPDLocomotionAnimInterface::StaticClass())
        ? IPDLocomotionAnimInterface::Execute_GetInteractionTransform(Anim).GetRotation() : FQuat::Identity;
}
