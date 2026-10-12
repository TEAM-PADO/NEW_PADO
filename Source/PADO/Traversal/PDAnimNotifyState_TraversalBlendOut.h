#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "PDAnimNotifyState_TraversalBlendOut.generated.h"
UENUM(BlueprintType)
enum class EPDTraversalBlendOutCondition : uint8 { ForceBlendOut, WithMovementInput, IfFalling };

/** GASP montage exit predicates in native code; window placement and blend settings stay in assets. */
UCLASS(Blueprintable, EditInlineNew, meta=(DisplayName="PADO Traversal Blend Out"))
class PADO_API UPDAnimNotifyState_TraversalBlendOut : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Blend") EPDTraversalBlendOutCondition BlendOutCondition = EPDTraversalBlendOutCondition::ForceBlendOut;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Blend", meta=(ClampMin="0", Units="s")) float BlendOutTime = 0.2f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Blend") FName BlendProfile;
    virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
    virtual FString GetNotifyName_Implementation() const override { return TEXT("PADO Traversal Blend Out"); }
};
