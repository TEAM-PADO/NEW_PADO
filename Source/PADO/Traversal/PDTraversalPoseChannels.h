#pragma once
#include "CoreMinimal.h"
#include "PoseSearch/PoseSearchFeatureChannel_Position.h"
#include "PoseSearch/PoseSearchFeatureChannel_Heading.h"
#include "PDTraversalPoseChannels.generated.h"

/** GASP's authored channel data remains editable; query logic uses the native animation contract. */
UCLASS(Blueprintable, EditInlineNew)
class PADO_API UPDTraversalPositionChannel : public UPoseSearchFeatureChannel_Position
{
    GENERATED_BODY()
public:
    virtual FVector BP_GetWorldPositionFromContext_Implementation(FChooserEvaluationContext& Context) const override;
};
UCLASS(Blueprintable, EditInlineNew)
class PADO_API UPDTraversalHeadingChannel : public UPoseSearchFeatureChannel_Heading
{
    GENERATED_BODY()
public:
    virtual FQuat BP_GetWorldRotationFromContext_Implementation(FChooserEvaluationContext& Context) const override;
};
