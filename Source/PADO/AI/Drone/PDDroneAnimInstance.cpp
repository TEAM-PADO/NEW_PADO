#include "PDDroneAnimInstance.h"

#include "PADO/AI/GunAI/PDGunAICharacter.h"
#include "GameFramework/CharacterMovementComponent.h"

FRotator UPDDroneAnimInstance::ComputeLocalAim(const FRotator& AimWorld, const FRotator& BodyRotation,
	const float PitchUp, const float PitchDown, const float Yaw)
{
	const FRotator Delta = (AimWorld - BodyRotation).GetNormalized();
	return FRotator(FMath::Clamp(Delta.Pitch, -PitchDown, PitchUp), FMath::Clamp(Delta.Yaw, -Yaw, Yaw), 0.0f);
}

void UPDDroneAnimInstance::NativeUpdateAnimation(const float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const APDGunAICharacter* Drone = Cast<APDGunAICharacter>(TryGetPawnOwner());
	if (!Drone) return;

	const UCharacterMovementComponent* Movement = Drone->GetCharacterMovement();
	const float MaxSpeed = Movement ? FMath::Max(Movement->GetMaxSpeed(), 1.0f) : 1.0f;
	const FVector LocalVelocity = Drone->GetActorRotation().UnrotateVector(Drone->GetVelocity());
	MoveRight = FMath::FInterpTo(MoveRight,
		FMath::Clamp(static_cast<float>(LocalVelocity.Y) / MaxSpeed, -1.0f, 1.0f) * MovementAxisScale, DeltaSeconds, MovementInterpSpeed);
	MoveForward = FMath::FInterpTo(MoveForward,
		FMath::Clamp(static_cast<float>(LocalVelocity.X) / MaxSpeed, -1.0f, 1.0f) * MovementAxisScale, DeltaSeconds, MovementInterpSpeed);
	SpeedRatio = FMath::Clamp(static_cast<float>(Drone->GetVelocity().Size()) / MaxSpeed, 0.0f, 1.0f);

	if (HoverPhase < 0.0f) HoverPhase = FMath::FRandRange(0.0f, UE_TWO_PI);
	HoverTime += DeltaSeconds;
	const float Angle = HoverTime * HoverFrequency * UE_TWO_PI + HoverPhase;
	// 바닥에 놓인 몸(센트리 임시 외형)은 흔들지 않는다.
	const float HoverScale = Drone->UsesHoverAnimation() ? 1.0f : 0.0f;
	HoverOffset = FVector(0.0f, 0.0f, FMath::Sin(Angle) * HoverAmplitude * HoverScale);
	HoverRotation = FRotator(FMath::Sin(Angle * 0.7f) * HoverRotationAmplitude * HoverScale, 0.0f,
		FMath::Cos(Angle * 0.5f) * HoverRotationAmplitude * HoverScale);

	bWeaponDeployed = Drone->IsWeaponDeployed() && Drone->IsAlive();
	// 탐조등과 같은 바라보는 방향이다(드론은 컨트롤러 회전·복제된 조준 높이, 센트리는 복제된 포탑 방향).
	const FRotator TargetAim = bWeaponDeployed
		? ComputeLocalAim(Drone->GetLookRotation(), Drone->GetAimReferenceRotation(), MaxAimPitchUp, MaxAimPitchDown, MaxAimYaw)
		: FRotator::ZeroRotator;
	AimRotation = FMath::RInterpTo(AimRotation, TargetAim, DeltaSeconds, AimInterpSpeed);
	GunYawRotation = FRotator(0.0f, AimRotation.Yaw, 0.0f);
	GunPitchRotation = FRotator(AimRotation.Pitch, 0.0f, 0.0f);
	DeployAlpha = FMath::FInterpConstantTo(DeployAlpha, bWeaponDeployed ? 1.0f : 0.0f, DeltaSeconds, DeployInterpSpeed);
}
