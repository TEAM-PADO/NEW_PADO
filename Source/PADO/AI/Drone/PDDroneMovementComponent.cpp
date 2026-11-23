#include "PDDroneMovementComponent.h"

#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Engine/World.h"
#include "CoreGlobals.h"

UPDDroneMovementComponent::UPDDroneMovementComponent()
{
	DefaultLandMovementMode = MOVE_Flying;
	NavAgentProps.bCanFly = true;
	MaxFlySpeed = 600.0f;
	MaxAcceleration = 1200.0f;
	BrakingDecelerationFlying = 1200.0f;
	// 몸은 표적(Focus) 쪽을 본다. 선회·후퇴 중에도 총구가 표적을 향한다.
	bOrientRotationToMovement = false;
	bUseControllerDesiredRotation = true;
	RotationRate = FRotator(0.0f, 240.0f, 0.0f);
	// 경로 입력과 높이 유지 입력을 같은 가속 입력으로 더한다.
	NavMovementProperties.bUseAccelerationForPaths = true;
}

FCollisionQueryParams UPDDroneMovementComponent::MakeQueryParams() const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDDroneGround), false, GetOwner());
	if (const AActor* Owner = GetOwner())
	{
		// 든 총기 등 붙은 액터는 지면·천장이 아니다.
		TArray<AActor*> Attached;
		Owner->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
	}
	return Params;
}

bool UPDDroneMovementComponent::FindGround(const FVector& From, FVector& OutGround) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, From, From - FVector::UpVector * GroundTraceDistance, Objects, MakeQueryParams()))
		return false;
	OutGround = FVector(From.X, From.Y, Hit.ImpactPoint.Z);
	return true;
}

float UPDDroneMovementComponent::ClampFeetZUnderCeiling(const float GroundZ, const float DesiredFeetZ,
	const TOptional<float> CeilingZ, const float CapsuleHeight, const float Clearance, const float MinClearance)
{
	if (!CeilingZ.IsSet()) return DesiredFeetZ;
	const float HighestFeetZ = CeilingZ.GetValue() - CapsuleHeight - Clearance;
	if (HighestFeetZ >= DesiredFeetZ) return DesiredFeetZ;
	// 천장이 너무 낮으면 지면 쪽 최소 간격을 지킨다. 그래도 끼면 캡슐 충돌이 막는다.
	return FMath::Max(HighestFeetZ, GroundZ + MinClearance);
}

float UPDDroneMovementComponent::ComputeTargetFeetZ(const FVector& CapsuleCenter, const float GroundZ) const
{
	const float DesiredFeetZ = GroundZ + HoverHeight;
	const UWorld* World = GetWorld();
	const float HalfHeight = CharacterOwner && CharacterOwner->GetCapsuleComponent()
		? CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.0f;
	if (!World) return DesiredFeetZ;
	// 목표 높이의 캡슐 꼭대기까지 천장을 찾는다. 지금 낮게 떠 있어도 올라갈 자리에 천장이 있는지 본다.
	const float TopZ = DesiredFeetZ + HalfHeight * 2.0f + CeilingClearance;
	if (TopZ <= CapsuleCenter.Z) return DesiredFeetZ;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FHitResult Hit;
	TOptional<float> CeilingZ;
	if (World->LineTraceSingleByObjectType(Hit, CapsuleCenter, FVector(CapsuleCenter.X, CapsuleCenter.Y, TopZ),
		Objects, MakeQueryParams()))
	{
		CeilingZ = static_cast<float>(Hit.ImpactPoint.Z);
	}
	return ClampFeetZUnderCeiling(GroundZ, DesiredFeetZ, CeilingZ, HalfHeight * 2.0f, CeilingClearance, MinGroundClearance);
}

float UPDDroneMovementComponent::ComputeAltitudeInput(const float CurrentFeetZ, const float TargetFeetZ,
	const float ResponseDistance, const float MaxInput)
{
	const float Error = TargetFeetZ - CurrentFeetZ;
	return FMath::Clamp(Error / FMath::Max(ResponseDistance, 1.0f), -1.0f, 1.0f) * FMath::Clamp(MaxInput, 0.0f, 1.0f);
}

FVector UPDDroneMovementComponent::GetActorFeetLocation() const
{
	const FVector CapsuleFeet = Super::GetActorFeetLocation();
	if (!UpdatedComponent) return CapsuleFeet;
	const FVector Center = UpdatedComponent->GetComponentLocation();
	if (CachedGroundFrame != GFrameCounter || !CachedGroundFrom.Equals(Center, 0.1))
	{
		CachedGroundFrame = GFrameCounter;
		CachedGroundFrom = Center;
		bCachedGroundFound = FindGround(Center, CachedGround);
	}
	return bCachedGroundFound ? CachedGround : CapsuleFeet - FVector::UpVector * HoverHeight;
}

void UPDDroneMovementComponent::TickComponent(const float DeltaTime, const ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	// 높이 유지는 서버의 AI 이동에만 준다. 클라이언트는 복제된 위치를 따른다.
	if (CharacterOwner && CharacterOwner->HasAuthority() && MovementMode == MOVE_Flying && UpdatedComponent)
	{
		const FVector Center = UpdatedComponent->GetComponentLocation();
		const FVector Ground = GetActorFeetLocation();
		const float CurrentFeetZ = Super::GetActorFeetLocation().Z;
		const float Input = ComputeAltitudeInput(CurrentFeetZ, ComputeTargetFeetZ(Center, Ground.Z),
			AltitudeResponseDistance, MaxAltitudeInput);
		if (!FMath::IsNearlyZero(Input)) AddInputVector(FVector::UpVector * Input);
	}
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}
