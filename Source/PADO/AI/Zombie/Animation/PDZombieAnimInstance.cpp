#include "PDZombieAnimInstance.h"

#include "PADO/AI/Zombie/PDZombie.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"

namespace PDZombieAnimRules
{
	/** 스프링을 이 간격 이하로 나눠 적분해 프레임이 끊겨도 튀지 않게 한다. */
	constexpr float SpringStepSeconds = 1.0f / 120.0f;
	/** 한 프레임에서 처리하는 최대 시간(멈췄다 돌아올 때 큰 한 번에 튀지 않게). */
	constexpr float MaxDeltaSeconds = 0.1f;
	/** 이보다 느리게 움직이면 서 있는 것으로 보고 제자리 회전 걸음을 쓴다. */
	constexpr float TurnStepStoppedSpeed = 10.0f;
	/** 걷기 시작할 때 회전 동작을 푸는 시간. */
	constexpr float TurnMontageStopBlendSeconds = 0.2f;
}

float UPDZombieAnimInstance::ComputeLeanDegrees(const float YawRateDegreesPerSecond, const float SpeedRatio,
	const float MaxDegrees, const float DegreesPerYawRate)
{
	const float Raw = YawRateDegreesPerSecond * DegreesPerYawRate * FMath::Clamp(SpeedRatio, 0.0f, 1.0f);
	return FMath::Clamp(Raw, -MaxDegrees, MaxDegrees);
}

FQuat UPDZombieAnimInstance::MakeTilt(const FVector& Up, const FVector& Toward, const float Degrees)
{
	const FVector Direction = Toward.GetSafeNormal();
	if (FMath::Abs(Degrees) < KINDA_SMALL_NUMBER || Direction.IsNearlyZero()) return FQuat::Identity;
	const FVector Tilted = (Up + Direction * FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Degrees, -80.0f, 80.0f)))).GetSafeNormal();
	return FQuat::FindBetweenNormals(Up.GetSafeNormal(), Tilted);
}

bool UPDZombieAnimInstance::ComputeLookAngles(const FRotator& BodyRotation, const FVector& From, const FVector& Target,
	const float MaxYaw, const float MaxPitch, const float GiveUpYaw, float& OutYaw, float& OutPitch)
{
	const FVector ToTarget = Target - From;
	if (ToTarget.IsNearlyZero()) return false;
	const FRotator Direction = ToTarget.Rotation();
	const float Yaw = FRotator::NormalizeAxis(Direction.Yaw - BodyRotation.Yaw);
	if (FMath::Abs(Yaw) > GiveUpYaw) return false;
	OutYaw = FMath::Clamp(Yaw, -MaxYaw, MaxYaw);
	OutPitch = FMath::Clamp(FRotator::NormalizeAxis(Direction.Pitch), -MaxPitch, MaxPitch);
	return true;
}

void UPDZombieAnimInstance::StepHitSpring(FVector2D& Angle, FVector2D& Velocity, const float Stiffness,
	const float DampingRatio, const float DeltaSeconds)
{
	const float Damping = 2.0f * DampingRatio * FMath::Sqrt(FMath::Max(0.0f, Stiffness));
	float Remaining = FMath::Clamp(DeltaSeconds, 0.0f, PDZombieAnimRules::MaxDeltaSeconds);
	while (Remaining > KINDA_SMALL_NUMBER)
	{
		const float Step = FMath::Min(Remaining, PDZombieAnimRules::SpringStepSeconds);
		const FVector2D Acceleration = -Stiffness * Angle - Damping * Velocity;
		Velocity += Acceleration * Step;
		Angle += Velocity * Step;
		Remaining -= Step;
	}
}

FQuat UPDZombieAnimInstance::ToComponentSpace(const FQuat& WorldDelta, const FQuat& ComponentRotation)
{
	return ComponentRotation.Inverse() * WorldDelta * ComponentRotation;
}

void UPDZombieAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	Zombie = Cast<APDZombie>(TryGetPawnOwner());
	bHasPreviousYaw = false;
	bHasHitSequence = false;
}

void UPDZombieAnimInstance::NativeUpdateAnimation(const float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (!Zombie.IsValid()) Zombie = Cast<APDZombie>(TryGetPawnOwner());
	const APDZombie* Body = Zombie.Get();
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	// 미리보기(애님 BP 에디터)처럼 좀비가 없으면 보정 없이 원래 동작만 보인다.
	if (!Body || !Mesh) return;
	const float Delta = FMath::Clamp(DeltaSeconds, 0.0f, PDZombieAnimRules::MaxDeltaSeconds);
	const FQuat ComponentRotation = Mesh->GetComponentQuat();
	UpdateLook(*Body, ComponentRotation, Delta);
	UpdateLean(*Body, ComponentRotation, Delta, DeltaSeconds);
	UpdateHit(*Body, ComponentRotation, Delta);
	UpdateFeet(*Body, ComponentRotation, Delta);
	// 서 있으면 상체도 대기 동작, 움직이기 시작하면 고정 빠르기 Walk Slow 상체로 넘어간다(UpperFreeAlpha는 늘 1).
	// 걸쇠로 바꾼다: 수색 지점마다 잠깐 느려지거나 서도 대기로 돌아가지 않는다.
	const float Speed = Body->IsAlive() ? static_cast<float>(Body->GetVelocity().Size2D()) : 0.0f;
	constexpr float StoppedSpeed = 10.0f;
	UpdateLatch(bUpperMoving, UpperStoppedSeconds, Speed, UpperWalkFullSpeed * 0.5f, StoppedSpeed, UpperStopHoldSeconds, Delta);
	if (!Body->IsAlive()) bUpperMoving = false;
	const bool bSweeping = Body->IsAlive() && Body->IsSweepingSearchArea();
	// 수색 지점 사이에서 잠시 멈춰도 상체를 같은 낮은 강도로 유지한다.
	const float TargetWalkAlpha = bSweeping ? SearchUpperWalkAlpha : (bUpperMoving ? 1.0f : 0.0f);
	UpperWalkAlpha = FMath::FInterpTo(UpperWalkAlpha, TargetWalkAlpha, Delta, UpperWalkBlendSpeed);
	// 회전 동작(다리 슬롯)은 공격 동작이 아니다. 그 동작만 재생 중이면 반전을 붙잡아 두지 않는다.
	const UAnimMontage* TurnMontage = Body->GetTurnMontage();
	const bool bTurnMontagePlaying = TurnMontage && Montage_IsPlaying(TurnMontage);
	const bool bAttackMontagePlaying = IsAnyMontagePlaying() && !(bTurnMontagePlaying && GetCurrentActiveMontage() == TurnMontage);
	bMirrorAttack = ResolveMirrorAttack(bMirrorAttack, Body->IsAttacking(), Body->GetAttackState().bMirrored, bAttackMontagePlaying);
	// 걷기 시작하면 회전 동작의 마무리 자세를 풀어 다리가 이동 동작으로 넘어가게 한다.
	if (bTurnMontagePlaying && Speed >= UpperWalkFullSpeed * 0.5f) Montage_Stop(PDZombieAnimRules::TurnMontageStopBlendSeconds, TurnMontage);
	// 제자리에서 도는 동안(던지기 전후, 배회 출발 전) 다리가 제자리걸음을 하게 한다.
	// 회전 동작이 다리를 움직이는 동안에는 쓰지 않는다.
	const float TurnStepTarget = Body->IsAlive() && !bTurnMontagePlaying
		? ComputeTurnStepSpeed(RawYawRate, Speed, TurnStepMinYawRate, TurnStepSpeedPerYawRate, TurnStepMaxSpeed) : 0.0f;
	TurnStepSpeed = FMath::FInterpTo(TurnStepSpeed, TurnStepTarget, Delta, TurnStepInterpSpeed);
}

float UPDZombieAnimInstance::ComputeTurnStepSpeed(const float YawRateDegreesPerSecond, const float MoveSpeed, const float MinYawRate,
	const float SpeedPerYawRate, const float MaxSpeed)
{
	const float Rate = FMath::Abs(YawRateDegreesPerSecond);
	// 걷는 중에는 이동 속도가 다리를 움직인다. 서서 도는 동안에만 쓴다.
	if (MoveSpeed >= PDZombieAnimRules::TurnStepStoppedSpeed || Rate < MinYawRate) return 0.0f;
	return FMath::Min(MaxSpeed, Rate * SpeedPerYawRate);
}

bool UPDZombieAnimInstance::ResolveMirrorAttack(const bool bCurrent, const bool bAttacking, const bool bAttackMirrored,
	const bool bMontagePlaying)
{
	if (bAttacking) return bAttackMirrored;
	return bMontagePlaying && bCurrent;
}

void UPDZombieAnimInstance::UpdateLatch(bool& bLatch, float& BelowSeconds, const float Value, const float OnValue,
	const float OffValue, const float HoldSeconds, const float DeltaSeconds)
{
	if (Value >= OnValue)
	{
		bLatch = true;
		BelowSeconds = 0.0f;
		return;
	}
	if (Value < OffValue)
	{
		BelowSeconds += DeltaSeconds;
		if (BelowSeconds >= HoldSeconds) bLatch = false;
		return;
	}
	BelowSeconds = 0.0f;
}

void UPDZombieAnimInstance::UpdateLook(const APDZombie& Body, const FQuat& ComponentRotation, const float DeltaSeconds)
{
	FVector Target;
	float Yaw = 0.0f;
	float Pitch = 0.0f;
	const FRotator BodyRotation(0.0f, Body.GetActorRotation().Yaw, 0.0f);
	const FVector Eyes = Body.GetPawnViewLocation();
	const bool bHasTarget = Body.IsAlive() && Body.GetLookAtLocation(Target);
	// Let the chest and head keep the elevated target in view while the legs walk along the orbit.
	const float MaxYaw = bHasTarget && Body.GetStats().bCanThrow && !Body.IsAttacking() &&
		Target.Z - Eyes.Z > Body.GetStats().MaxAttackHeightDifference ? FMath::Max(90.0f, LookMaxYawDegrees) : LookMaxYawDegrees;
	const bool bLook = bHasTarget &&
		ComputeLookAngles(BodyRotation, Eyes, Target, MaxYaw, LookMaxPitchDegrees,
			LookGiveUpYawDegrees, Yaw, Pitch);
	// 대상이 사라지거나 등 뒤로 가면 마지막 각도를 유지한 채 서서히 풀어 고개가 툭 돌아가지 않게 한다.
	if (bLook) LookAngles = FMath::RInterpTo(LookAngles, FRotator(Pitch, Yaw, 0.0f), DeltaSeconds, LookInterpSpeed);
	LookAlpha = FMath::FInterpTo(LookAlpha, bLook ? 1.0f : 0.0f, DeltaSeconds, LookInterpSpeed);
	if (LookAlpha < KINDA_SMALL_NUMBER)
	{
		LookSpineRotation = FRotator::ZeroRotator;
		LookHeadRotation = FRotator::ZeroRotator;
		return;
	}
	const FVector Forward = BodyRotation.Vector();
	const FVector LookDirection = (BodyRotation + LookAngles).Vector();
	const FQuat WorldDelta = FQuat::FindBetweenNormals(Forward, LookDirection);
	// 윗가슴이 일부를 돌고, 머리는 그 위에서 나머지를 돈다(머리는 윗가슴의 회전을 물려받는다).
	const FQuat Spine = FQuat::Slerp(FQuat::Identity, WorldDelta, LookSpineShare * LookAlpha);
	const FQuat Head = FQuat::Slerp(FQuat::Identity, WorldDelta, (1.0f - LookSpineShare) * LookAlpha);
	LookSpineRotation = ToComponentSpace(Spine, ComponentRotation).Rotator();
	LookHeadRotation = ToComponentSpace(Head, ComponentRotation).Rotator();
}

void UPDZombieAnimInstance::UpdateLean(const APDZombie& Body, const FQuat& ComponentRotation, const float DeltaSeconds,
	const float RawDeltaSeconds)
{
	const float Yaw = Body.GetActorRotation().Yaw;
	float YawRate = 0.0f;
	// 회전 속도는 실제 지난 시간으로 잰다(갱신 간격이 길 때 잘린 시간으로 나누면 과하게 기운다).
	if (bHasPreviousYaw && RawDeltaSeconds > KINDA_SMALL_NUMBER)
	{
		YawRate = FMath::FindDeltaAngleDegrees(PreviousYaw, Yaw) / RawDeltaSeconds;
	}
	PreviousYaw = Yaw;
	bHasPreviousYaw = true;
	RawYawRate = YawRate;
	const float Blend = 1.0f - FMath::Exp(-RawDeltaSeconds / FMath::Max(0.01f, LeanYawRateSmoothingSeconds));
	SmoothedYawRate = FMath::Lerp(SmoothedYawRate, YawRate, FMath::Clamp(Blend, 0.0f, 1.0f));
	// 작은 방향 보정은 무시하고, 넘는 만큼만 기울기로 쓴다(경계에서 툭 튀지 않게).
	const float EffectiveRate = FMath::Sign(SmoothedYawRate) * FMath::Max(0.0f, FMath::Abs(SmoothedYawRate) - LeanYawRateDeadZone);
	const float SpeedRatio = Body.GetVelocity().Size2D() / FMath::Max(1.0f, LeanFullSpeed);
	const float Target = Body.IsAlive() ? ComputeLeanDegrees(EffectiveRate, SpeedRatio, LeanMaxDegrees, LeanDegreesPerYawRate) : 0.0f;
	LeanDegrees = FMath::FInterpTo(LeanDegrees, Target, DeltaSeconds, LeanInterpSpeed);
	// 도는 쪽(오른쪽 회전이면 오른쪽)으로 상체를 기울인다.
	const FQuat WorldDelta = MakeTilt(FVector::UpVector, Body.GetActorRightVector(), LeanDegrees);
	LeanRotation = ToComponentSpace(WorldDelta, ComponentRotation).Rotator();
}

void UPDZombieAnimInstance::UpdateHit(const APDZombie& Body, const FQuat& ComponentRotation, const float DeltaSeconds)
{
	const FPDZombieHitReaction& Hit = Body.GetHitReaction();
	if (!bHasHitSequence)
	{
		// 처음 보는 좀비의 예전 피격은 연출하지 않는다.
		LastHitSequence = Hit.Sequence;
		bHasHitSequence = true;
	}
	else if (Hit.Sequence != LastHitSequence)
	{
		LastHitSequence = Hit.Sequence;
		const UWorld* World = GetWorld();
		const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
		const float Now = GameState ? GameState->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0f);
		if (Body.IsAlive() && Hit.ServerTime >= 0.0f && Now - Hit.ServerTime <= HitMaxAgeSeconds)
		{
			HitVelocity += FVector2D(Hit.Direction.X, Hit.Direction.Y).GetSafeNormal() * HitKickDegreesPerSecond;
		}
	}
	StepHitSpring(HitAngle, HitVelocity, HitStiffness, HitDampingRatio, DeltaSeconds);
	if (HitAngle.Size() > HitMaxDegrees) HitAngle = HitAngle.GetSafeNormal() * HitMaxDegrees;
	const float Degrees = HitAngle.Size();
	if (Degrees < 0.01f)
	{
		HitChestRotation = FRotator::ZeroRotator;
		HitHeadRotation = FRotator::ZeroRotator;
		return;
	}
	// 밀리는 쪽으로 윗가슴이 꺾였다가 스프링처럼 돌아온다. 머리는 조금 더 늦게 따라 흔들리는 느낌으로 일부만.
	const FQuat WorldDelta = MakeTilt(FVector::UpVector, FVector(HitAngle.X, HitAngle.Y, 0.0f), Degrees);
	HitChestRotation = ToComponentSpace(WorldDelta, ComponentRotation).Rotator();
	HitHeadRotation = ToComponentSpace(FQuat::Slerp(FQuat::Identity, WorldDelta, HitHeadShare), ComponentRotation).Rotator();
}

void UPDZombieAnimInstance::UpdateFeet(const APDZombie& Body, const FQuat& ComponentRotation, const float DeltaSeconds)
{
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const UCharacterMovementComponent* Movement = Body.GetCharacterMovement();
	const UCapsuleComponent* Capsule = Body.GetCapsuleComponent();
	// 가까이 보이는 좀비만 발밑을 추적한다(멀거나 화면 밖이면 보정을 서서히 푼다).
	const bool bEnabled = Body.IsAlive() && Mesh && Movement && Capsule && Movement->IsMovingOnGround() &&
		Mesh->WasRecentlyRendered(0.25f) && Mesh->GetPredictedLODLevel() <= FootMaxLOD;
	float TargetL = 0.0f;
	float TargetR = 0.0f;
	if (bEnabled)
	{
		const float SoleZ = Body.GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
		TargetL = TraceFootGround(Body, FootBoneL, SoleZ);
		TargetR = TraceFootGround(Body, FootBoneR, SoleZ);
	}
	FootGroundL = FMath::FInterpTo(FootGroundL, TargetL, DeltaSeconds, FootInterpSpeed);
	FootGroundR = FMath::FInterpTo(FootGroundR, TargetR, DeltaSeconds, FootInterpSpeed);
	// 한 발이 더 낮은 곳을 디디면 골반을 그만큼 내려 다리가 닿게 한다(높은 쪽 발은 무릎을 굽혀 올린다).
	PelvisGround = FMath::FInterpTo(PelvisGround, FMath::Min(0.0f, FMath::Min(TargetL, TargetR)), DeltaSeconds, FootInterpSpeed);
	const float Scale = Mesh ? FMath::Max(KINDA_SMALL_NUMBER, static_cast<float>(Mesh->GetComponentScale().Z)) : 1.0f;
	const FVector UpInComponent = ComponentRotation.Inverse().RotateVector(FVector::UpVector) / Scale;
	FootOffsetL = UpInComponent * FootGroundL;
	FootOffsetR = UpInComponent * FootGroundR;
	PelvisOffset = UpInComponent * PelvisGround;
}

float UPDZombieAnimInstance::TraceFootGround(const APDZombie& Body, const FName FootBone, const float SoleZ) const
{
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	UWorld* World = GetWorld();
	if (!Mesh || !World || !Mesh->DoesSocketExist(FootBone)) return 0.0f;
	const FVector Foot = Mesh->GetSocketLocation(FootBone);
	const FVector Start(Foot.X, Foot.Y, SoleZ + FootTraceUp);
	const FVector End(Foot.X, Foot.Y, SoleZ - FootTraceDown);
	// 바닥·구조물만 본다(다른 좀비·플레이어 몸은 제외).
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieFootTrace), false, &Body);
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, Start, End, Objects, Params) || Hit.bStartPenetrating) return 0.0f;
	return FMath::Clamp(static_cast<float>(Hit.ImpactPoint.Z - SoleZ), -FootMaxOffset, FootMaxOffset);
}
