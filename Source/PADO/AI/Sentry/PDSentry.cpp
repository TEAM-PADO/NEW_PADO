#include "PDSentry.h"

#include "PDSentryController.h"
#include "PADO/AI/GunAI/PDSearchLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"

APDSentry::APDSentry(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AIControllerClass = APDSentryController::StaticClass();
	GetCapsuleComponent()->InitCapsuleSize(40.0f, 40.0f);
	// 몸은 돌지 않는다. 포탑 방향은 컨트롤러가 준 목표를 이 클래스가 속도 한계로 따라간다.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		// 놓인 자리에 그대로 둔다. 이동 모드가 없으면 중력·충돌 밀림·쌓인 힘을 적용하지 않는다.
		Movement->DefaultLandMovementMode = MOVE_None;
		Movement->GravityScale = 0.0f;
		Movement->MaxWalkSpeed = 0.0f;
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = false;
		Movement->NavAgentProps.bCanSwim = false;
		// 클라이언트 위치 보정이 메시 상대 변환을 덮어쓰지 않게 한다(임시 외형은 메시를 포탑과 함께 돌린다).
		Movement->NetworkSmoothingMode = ENetworkSmoothingMode::Disabled;
	}
	// 포탑 자체가 좌우로 훑으므로 탐조등 자체 훑기는 끈다. 포탑 상하 한계보다 넓게 둔다.
	SearchLight->SweepYaw = 0.0f;
	SearchLight->MinPitch = -80.0f;
	SearchLight->MaxPitch = 60.0f;
}

void APDSentry::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDSentry, ReplicatedTurretRotation);
	DOREPLIFETIME(APDSentry, bAlerted);
}

FRotator APDSentry::ClampTurretRotation(const FRotator& LocalRotation, const float YawArcDegrees, const float MinPitchDegrees,
	const float MaxPitchDegrees)
{
	FRotator Result(FMath::Clamp(FRotator::NormalizeAxis(LocalRotation.Pitch), FMath::Min(MinPitchDegrees, MaxPitchDegrees),
		FMath::Max(MinPitchDegrees, MaxPitchDegrees)), FRotator::NormalizeAxis(LocalRotation.Yaw), 0.0f);
	if (YawArcDegrees < 359.9f)
	{
		const float HalfArc = FMath::Max(YawArcDegrees, 0.0f) * 0.5f;
		Result.Yaw = FMath::Clamp(Result.Yaw, -HalfArc, HalfArc);
	}
	return Result;
}

FRotator APDSentry::StepTurretRotation(const FRotator& Current, const FRotator& Target, const float YawSpeed,
	const float PitchSpeed, const float DeltaSeconds, const bool bWrapYaw)
{
	const float MaxYawStep = FMath::Max(YawSpeed, 0.0f) * FMath::Max(DeltaSeconds, 0.0f);
	const float MaxPitchStep = FMath::Max(PitchSpeed, 0.0f) * FMath::Max(DeltaSeconds, 0.0f);
	// 제한 폭이 있으면 두 값이 모두 허용 범위(-180~180 안쪽)에 있어 곧장 빼면 뒤쪽 금지 구역을 지나지 않는다.
	const float YawDelta = bWrapYaw
		? FRotator::NormalizeAxis(Target.Yaw - Current.Yaw)
		: FRotator::NormalizeAxis(Target.Yaw) - FRotator::NormalizeAxis(Current.Yaw);
	return FRotator(Current.Pitch + FMath::Clamp(Target.Pitch - Current.Pitch, -MaxPitchStep, MaxPitchStep),
		FRotator::NormalizeAxis(Current.Yaw + FMath::Clamp(YawDelta, -MaxYawStep, MaxYawStep)), 0.0f);
}

FRotator APDSentry::GetLookRotation() const
{
	return FRotator(TurretRotation.Pitch, FRotator::NormalizeAxis(GetActorRotation().Yaw + TurretRotation.Yaw), 0.0f);
}

FRotator APDSentry::GetAimReferenceRotation() const
{
	const float MeshYaw = bRotateMeshWithTurret ? TurretRotation.Yaw : 0.0f;
	return FRotator(0.0f, FRotator::NormalizeAxis(GetActorRotation().Yaw + MeshYaw), 0.0f);
}

void APDSentry::SetTurretTargetLocal(const FRotator& LocalRotation, const float SpeedScale)
{
	if (!HasAuthority()) return;
	TurretTarget = ClampTurretRotation(LocalRotation, YawArc, MinTurretPitch, MaxTurretPitch);
	TurretSpeedScale = FMath::Clamp(SpeedScale, 0.05f, 1.0f);
}

void APDSentry::SetTurretTargetWorld(const FRotator& WorldRotation, const float SpeedScale)
{
	SetTurretTargetLocal(FRotator(WorldRotation.Pitch, WorldRotation.Yaw - GetActorRotation().Yaw, 0.0f), SpeedScale);
}

bool APDSentry::HasTurretReachedTarget(const float ToleranceDegrees) const
{
	return FMath::Abs(FRotator::NormalizeAxis(TurretTarget.Yaw - TurretRotation.Yaw)) <= ToleranceDegrees
		&& FMath::Abs(TurretTarget.Pitch - TurretRotation.Pitch) <= ToleranceDegrees;
}

void APDSentry::SetAlerted(const bool bInAlerted)
{
	if (!HasAuthority() || bAlerted == bInAlerted) return;
	bAlerted = bInAlerted;
	ForceNetUpdate();
}

void APDSentry::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (const USkeletalMeshComponent* Body = GetMesh())
	{
		MeshBaseTransform = Body->GetRelativeTransform();
		bMeshBaseCached = true;
	}
}

void APDSentry::BeginPlay()
{
	Super::BeginPlay();
	if (UCharacterMovementComponent* Movement = GetCharacterMovement()) Movement->DisableMovement();
	if (!HasAuthority()) return;
	// 임시 외형(드론 메시)은 총 팔을 펼친 자세로 둔다.
	SetWeaponDeployed(true);
	TurretTarget = ClampTurretRotation(TurretTarget, YawArc, MinTurretPitch, MaxTurretPitch);
}

void APDSentry::UpdateTurret(const float DeltaSeconds)
{
	if (!IsAlive()) return;
	const bool bWrap = CanTurretTurnFreely();
	if (HasAuthority())
	{
		TurretRotation = StepTurretRotation(TurretRotation, TurretTarget, TraverseSpeed * TurretSpeedScale,
			ElevationSpeed * TurretSpeedScale, DeltaSeconds, bWrap);
		ReplicatedTurretRotation = TurretRotation;
	}
	else
	{
		// 복제 간격 사이를 같은 방식으로 메운다. 늦게 받은 만큼 따라잡도록 한계를 조금 넉넉히 둔다.
		TurretRotation = StepTurretRotation(TurretRotation, ReplicatedTurretRotation, TraverseSpeed * 1.5f,
			ElevationSpeed * 1.5f, DeltaSeconds, bWrap);
	}
	ApplyMeshTurretRotation();
}

void APDSentry::ApplyMeshTurretRotation()
{
	USkeletalMeshComponent* Body = GetMesh();
	// 죽으면 래그돌이 메시를 맡는다.
	if (!bRotateMeshWithTurret || !bMeshBaseCached || !Body || !IsAlive()) return;
	// 캡슐 중심을 축으로 돌려 메시 중심이 제자리에 남는다.
	const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(TurretRotation.Yaw));
	Body->SetRelativeLocationAndRotation(Yaw.RotateVector(MeshBaseTransform.GetLocation()), Yaw * MeshBaseTransform.GetRotation());
}

void APDSentry::Tick(const float DeltaSeconds)
{
	// 탐조등(공용 Tick)이 이번 프레임 포탑 방향을 비추도록 먼저 돌린다.
	UpdateTurret(DeltaSeconds);
	Super::Tick(DeltaSeconds);
}
