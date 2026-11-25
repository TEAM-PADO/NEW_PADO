#pragma once

#include "Animation/AnimInstance.h"
#include "Components/SceneComponent.h"
#include "PDRaiderGripComponent.generated.h"

/** The right-hand pose marker. FabFlamer and its child LeftHandGrip define the mounting and palm frames. */
UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDRaiderGripComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	bool GetLeftPalmInRightHand(const USkeletalMeshComponent& Body, FTransform& OutTarget) const;
	const FVector& GetCrouchedGripOffset() const { return CrouchedGripOffset; }
	float GetPostureBlendSpeed() const { return PostureBlendSpeed; }

private:
	/** The retargeted crouch drops the chest while Body stays in the same local frame: move the right hand by this (Body space). */
	UPROPERTY(EditAnywhere, Category="Weapon Grip")
	FVector CrouchedGripOffset = FVector(0.0, -3.0, -52.0);

	/** How fast the hand follows a stand/crouch change (0 = jump at once). */
	UPROPERTY(EditAnywhere, Category="Weapon Grip", meta=(ClampMin="0"))
	float PostureBlendSpeed = 15.0f;

	UPROPERTY(EditAnywhere, Category="Weapon Grip")
	FComponentReference Weapon;

	UPROPERTY(EditAnywhere, Category="Weapon Grip")
	FComponentReference LeftHandGrip;
};

/** Samples authored grip components before the animation graph evaluates. */
UCLASS(Blueprintable, Transient)
class PADO_API UPDRaiderGripAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Weapon Grip")
	FVector RightHandPosition = FVector::ZeroVector;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Weapon Grip")
	FRotator RightWristRotation = FRotator::ZeroRotator;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Weapon Grip")
	float RightHandAlpha = 0.0f;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Weapon Grip")
	FTransform LeftPalmInRightHand = FTransform::Identity;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Weapon Grip")
	float LeftHandAlpha = 0.0f;
};
