#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "TPSAnimationTypes.generated.h"

UENUM(BlueprintType)
enum class ETPSGait : uint8
{
	Walk = 0,
	Run = 1,
	Sprint = 2
};

/** Value-only animation inputs, captured on the game thread before AnimGraph update. */
USTRUCT(BlueprintType)
struct PADO_API FTPSAnimationState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FTransform ActorTransform = FTransform::Identity;

	/** World-space movement velocity, in cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FVector Velocity = FVector::ZeroVector;

	/** World-space movement input acceleration; not a velocity derivative. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FVector Acceleration = FVector::ZeroVector;

	/** Actor-space velocity, with X forward and Y right. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FVector LocalVelocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FVector LocalAcceleration = FVector::ZeroVector;

	/** Horizontal speed in cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	float Speed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	float MaxSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	float MaxAcceleration = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	float MaxDeceleration = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	TEnumAsByte<EMovementMode> MovementMode = MOVE_None;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	uint8 CustomMovementMode = 0;

	/** Effective movement tier, not a measured-speed threshold. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	ETPSGait Gait = ETPSGait::Run;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bWantsToWalk = false;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bWantsToSprint = false;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bWantsToAim = false;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bWantsToCrouch = false;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bCrouched = false;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bAiming = false;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bFalling = false;

	/** True for the animation update that observes a falling-to-grounded transition. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bJustLanded = false;

	/** Last sampled airborne velocity before landing; for presentation, not damage. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FVector LandVelocity = FVector::ZeroVector;

	/** GroundLocation/Normal come from the CMC floor result only while grounded. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	bool bHasGround = false;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FVector GroundLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FVector GroundNormal = FVector::UpVector;

	/** Desired world-space facing rotation; pitch and roll are zero. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FRotator OrientationIntent = FRotator::ZeroRotator;

	/** World-space view rotation, including the remote player's replicated aim. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	FRotator AimRotation = FRotator::ZeroRotator;

	/** Normalized yaw relative to actor facing, in degrees. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	float AimYaw = 0.0f;

	/** Pitch relative to actor facing, clamped to [-90, 90] degrees. */
	UPROPERTY(BlueprintReadOnly, Category = "TPS|Animation")
	float AimPitch = 0.0f;
};
