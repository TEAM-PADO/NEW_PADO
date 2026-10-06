#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "TPSAnimationTypes.h"
#include "Animation/TrajectoryTypes.h"
#include "PoseSearch/PoseSearchHistory.h"
#include "PDLocomotionAnimInterface.generated.h"

/** Animation interaction/transition contract, callable from C++ and Blueprint. */
UINTERFACE(BlueprintType, Blueprintable)
class PADO_API UPDLocomotionAnimInterface : public UInterface
{
    GENERATED_BODY()
};

class PADO_API IPDLocomotionAnimInterface
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="PADO|Animation", meta=(BlueprintThreadSafe))
    void SetInteractionTransform(const FTransform& Value);

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, BlueprintPure=false, Category="PADO|Animation", meta=(BlueprintThreadSafe))
    FTransform GetInteractionTransform() const;

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, BlueprintPure=false, Category="PADO|Animation", meta=(BlueprintThreadSafe))
    FPoseHistoryReference GetPoseHistory() const;

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="PADO|Animation", meta=(BlueprintThreadSafe))
    void SetNotifyTransitionReTransition(bool Value);

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="PADO|Animation", meta=(BlueprintThreadSafe))
    void SetNotifyTransitionToLoop(bool Value);

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, BlueprintPure=false, Category="PADO|Animation", meta=(BlueprintThreadSafe))
    ETPSGait GetGait() const;

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, BlueprintPure=false, Category="PADO|Animation", meta=(BlueprintThreadSafe))
    FTransformTrajectory GetTrajectory() const;
};
