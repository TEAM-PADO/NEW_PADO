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

	/** Left hand finger grip pose child index for the post-process graph (EPDLeftHandGrip - 1, 0 when none). */
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	int32 LeftHandGripIndex = 0;

	/** Finger grip pose weight: the left hand IK weight when the held item names a grip, otherwise 0. */
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float LeftHandGripWeight = 0.0f;

	/** Per-grip weights for the post-process graph's chained finger layers (only the held item's grip is non-zero). */
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float LeftGripWeight_Handguard = 0.0f;
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float LeftGripWeight_Vertical = 0.0f;
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float LeftGripWeight_Angled = 0.0f;
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float LeftGripWeight_Pump = 0.0f;
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float LeftGripWeight_PistolSupport = 0.0f;
	UPROPERTY(Transient, BlueprintReadOnly, Category="PD|Hand IK")
	float LeftGripWeight_Forend = 0.0f;

	/** Source animation curve that releases the left hand (reloads). The hand rig reads the same curve, so the finger grip fades with it. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PD|Hand IK")
	FName ReleaseLeftHandCurve = TEXT("DisableLeftHandIK");

private:
	void ResetHandInputs();
};
