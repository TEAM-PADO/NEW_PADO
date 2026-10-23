#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "PDMetaHumanAnimInstance.generated.h"

/** Post-process inputs for the visible body. Locomotion stays on the source AnimBP. */
UCLASS(Blueprintable, Transient)
class PADO_API UPDMetaHumanAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float TPSLeftHandIKWeight = 0.0f;

	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float TPSRightHandIKWeight = 0.0f;

	/** The source caches this in the actual attachment body's hand_r space. */
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	FTransform TPSLeftHandTargetRelative = FTransform::Identity;

	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	FTransform TPSRightHandOffset = FTransform::Identity;

private:
	void ResetHandInputs();
};
