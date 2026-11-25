#include "PDZombieAnimInstance.h"

#include "PADO/AI/Zombie/PDZombie.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"

const FName UPDZombieAnimInstance::ThrownSnapshotName(TEXT("ThrownGetUp"));

namespace PDZombieAnimRules
{
	/** 스프링을 이 간격 이하로 나눠 적분해 프레임이 끊겨도 튀지 않게 한다. */
	constexpr float SpringStepSeconds = 1.0f / 120.0f;
	/** 한 프레임에서 처리하는 최대 시간(멈췄다 돌아올 때 큰 한 번에 튀지 않게). */
	constexpr float MaxDeltaSeconds = 0.1f;
	/** 상체 공격 동작 슬롯(달리기 상체 비율에서 이 슬롯 비중만큼 뺀다). */
	const FName UpperBodySlot(TEXT("UpperBody"));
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
	// 던지기는 시선(걸으며 던질 때 가슴 몫)·허리(UpdateLean)·골반(UpdateFeet) 값에 쓰이므로 먼저 계산한다.
	UpdateThrow(*Body, Delta);
	UpdateLook(*Body, ComponentRotation, Delta);
	// 피격은 허리·골반 값에 더해지므로 그보다 먼저 계산한다.
	UpdateHit(*Body, ComponentRotation, Delta);
	UpdateLean(*Body, ComponentRotation, Delta, DeltaSeconds);
	UpdateFeet(*Body, ComponentRotation, Delta);
	// 서 있으면 상체도 대기 동작, 움직이기 시작하면 고정 빠르기 Walk Slow 상체로 넘어간다(UpperFreeAlpha는 늘 1).
	// 걸쇠로 바꾼다: 수색 지점마다 잠깐 느려지거나 서도 대기로 돌아가지 않는다.
	const float Speed = Body->IsAlive() ? static_cast<float>(Body->GetVelocity().Size2D()) : 0.0f;
	UpdateLatch(bUpperMoving, UpperStoppedSeconds, Speed, UpperWalkFullSpeed * 0.5f, UpperStoppedSpeed, UpperStopHoldSeconds, Delta);
	if (!Body->IsAlive()) bUpperMoving = false;
	const bool bSweeping = Body->IsAlive() && Body->IsSweepingSearchArea();
	// 수색 지점 사이에서 잠시 멈춰도 상체를 같은 낮은 강도로 유지한다.
	const float TargetWalkAlpha = bSweeping ? SearchUpperWalkAlpha : (bUpperMoving ? 1.0f : 0.0f);
	UpperWalkAlpha = FMath::FInterpTo(UpperWalkAlpha, TargetWalkAlpha, Delta, UpperWalkBlendSpeed);
	// 달릴 때는 달리기 동작의 상체(앞 숙임·팔 흔들기)를 섞어 다리와 박자를 맞춘다. 상체 공격이 덮는 만큼은 바로 뺀다
	// (고르게 바꾸면 공격 시작 때 달리기 팔이 늦게 빠져 공격 동작이 묽어진다).
	const float RunTarget = Body->IsAlive() ? ComputeUpperRunAlpha(Speed, UpperRunStartSpeed, UpperRunFullSpeed, UpperRunMaxAlpha) : 0.0f;
	UpperRunSpeedAlpha = FMath::FInterpTo(UpperRunSpeedAlpha, RunTarget, Delta, UpperRunBlendSpeed);
	const float UpperSlotWeight = FMath::Clamp(GetSlotMontageGlobalWeight(PDZombieAnimRules::UpperBodySlot), 0.0f, 1.0f);
	// 좀비를 들고 있으면(엘리트) 다리·상체 모두 들고 이동 동작. 상체 슬롯(걸으며 던지기)이 재생될 때만 그만큼 상체를 덮는다.
	CarryAlpha = FMath::FInterpConstantTo(CarryAlpha, Body->IsAlive() && Body->IsCarryingZombie() ? 1.0f : 0.0f, Delta,
		1.0f / FMath::Max(0.01f, CarryBlendSeconds));
	CarryDirection = ComputeMoveDirection(Body->GetVelocity(), Body->GetActorForwardVector());
	// The montage's own weight, not the slot node's: the node is not evaluated while this layer weight is 0, so its
	// weight stayed 0 and the toss on the move never showed.
	float UpperMontageWeight = 0.0f;
	for (const FAnimMontageInstance* Instance : MontageInstances)
	{
		if (Instance && Instance->Montage && Instance->Montage->IsValidSlot(PDZombieAnimRules::UpperBodySlot))
			UpperMontageWeight = FMath::Max(UpperMontageWeight, Instance->GetWeight());
	}
	UpperLayerWeight = FMath::Lerp(1.0f, FMath::Clamp(UpperMontageWeight, 0.0f, 1.0f), CarryAlpha);
	UpperRunAlpha = UpperRunSpeedAlpha * (1.0f - UpperSlotWeight) * (1.0f - CarryAlpha);
	// 회전 동작(다리 슬롯)은 공격 동작이 아니다. 그 동작만 재생 중이면 반전을 붙잡아 두지 않는다.
	const UAnimMontage* TurnMontage = Body->GetTurnMontage();
	const bool bTurnMontagePlaying = TurnMontage && Montage_IsPlaying(TurnMontage);
	const bool bAttackMontagePlaying = IsAnyMontagePlaying() && !(bTurnMontagePlaying && GetCurrentActiveMontage() == TurnMontage);
	bMirrorAttack = ResolveMirrorAttack(bMirrorAttack, Body->IsAttacking(), Body->GetAttackState().bMirrored, bAttackMontagePlaying);
	// 들고 던지는 동작은 들고 있는 손(오른손) 그대로다. 앞선 공격의 반전이 남아 왼팔로 던지지 않게 한다.
	if (CarryAlpha > 0.0f) bMirrorAttack = false;
	// 걷기 시작하면 회전 동작의 마무리 자세를 풀어 다리가 이동 동작으로 넘어가게 한다.
	if (bTurnMontagePlaying && Speed >= UpperWalkFullSpeed * 0.5f) Montage_Stop(TurnMontageStopBlendSeconds, TurnMontage);
	// 제자리에서 도는 동안(던지기 전후, 배회 출발 전) 다리가 제자리걸음을 하게 한다.
	// 회전 동작이 다리를 움직이는 동안에는 쓰지 않는다.
	const float TurnStepTarget = Body->IsAlive() && !bTurnMontagePlaying
		? ComputeTurnStepSpeed(RawYawRate, Speed, TurnStepMinYawRate, TurnStepSpeedPerYawRate, TurnStepMaxSpeed, TurnStepStoppedSpeed) : 0.0f;
	TurnStepSpeed = FMath::FInterpTo(TurnStepSpeed, TurnStepTarget, Delta, TurnStepInterpSpeed);
}

float UPDZombieAnimInstance::ComputeMoveDirection(const FVector& Velocity, const FVector& Forward)
{
	const FVector Flat(Velocity.X, Velocity.Y, 0.0);
	const FVector Ahead = FVector(Forward.X, Forward.Y, 0.0).GetSafeNormal();
	if (Flat.SizeSquared() < 1.0 || Ahead.IsNearlyZero()) return 0.0f;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Ahead);
	return FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Flat, Right), FVector::DotProduct(Flat, Ahead)));
}

float UPDZombieAnimInstance::ComputeUpperRunAlpha(const float Speed, const float StartSpeed, const float FullSpeed, const float MaxAlpha)
{
	if (MaxAlpha <= 0.0f || Speed <= StartSpeed) return 0.0f;
	if (FullSpeed <= StartSpeed) return MaxAlpha;
	return MaxAlpha * FMath::Clamp((Speed - StartSpeed) / (FullSpeed - StartSpeed), 0.0f, 1.0f);
}

float UPDZombieAnimInstance::ComputeTurnStepSpeed(const float YawRateDegreesPerSecond, const float MoveSpeed, const float MinYawRate,
	const float SpeedPerYawRate, const float MaxSpeed, const float StoppedSpeed)
{
	const float Rate = FMath::Abs(YawRateDegreesPerSecond);
	// 걷는 중에는 이동 속도가 다리를 움직인다. 서서 도는 동안에만 쓴다.
	if (MoveSpeed >= StoppedSpeed || Rate < MinYawRate) return 0.0f;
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
	FVector Target = FVector::ZeroVector;
	float Yaw = 0.0f;
	float Pitch = 0.0f;
	const FRotator BodyRotation(0.0f, Body.GetActorRotation().Yaw, 0.0f);
	const FVector Eyes = Body.GetPawnViewLocation();
	const bool bHasTarget = Body.IsAlive() && Body.GetLookAtLocation(Target);
	// Let the chest and head keep the elevated target in view while the legs walk along the orbit, and turn the chest to
	// the target while throwing on the move (the body itself turns only part of the way).
	const bool bWideLook = bHasTarget && Body.GetStats().bCanThrow && (Body.IsThrowingWhileMoving() ||
		(!Body.IsAttacking() && Target.Z - Eyes.Z > Body.GetStats().MaxAttackHeightDifference));
	const float MaxYaw = bWideLook ? FMath::Max(90.0f, LookMaxYawDegrees) : LookMaxYawDegrees;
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
	const float SpineShare = FMath::Lerp(LookSpineShare, ThrowLookSpineShare, ThrowLookWeight);
	const FQuat Spine = FQuat::Slerp(FQuat::Identity, WorldDelta, SpineShare * LookAlpha);
	const FQuat Head = FQuat::Slerp(FQuat::Identity, WorldDelta, (1.0f - SpineShare) * LookAlpha);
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
	// 도는 쪽(오른쪽 회전이면 오른쪽)으로 상체를 기울인다. 던지기 앞뒤 기울기와 피격 꺾임의 허리 몫도 같은 뼈에 더한다.
	const FQuat Turn = MakeTilt(FVector::UpVector, Body.GetActorRightVector(), LeanDegrees);
	const FQuat Throw = MakeTilt(FVector::UpVector, Body.GetActorForwardVector(), ThrowLeanDegrees);
	LeanRotation = ToComponentSpace(HitLowerBack * Throw * Turn, ComponentRotation).Rotator();
}

void UPDZombieAnimInstance::ComputeThrowPose(const float Position, const float StrikeSeconds, const float EndSeconds,
	float& OutLean, float& OutDip, const float PeakAfterStrike)
{
	OutLean = 0.0f;
	OutDip = 0.0f;
	if (StrikeSeconds <= 0.0f || Position <= 0.0f) return;
	const float Peak = StrikeSeconds + PeakAfterStrike;
	const float End = FMath::Max(EndSeconds, Peak + 0.05f);
	// 시각, 기울기, 골반 낮춤. 구간 사이는 부드럽게(SmoothStep) 잇는다. 마지막 값은 동작이 풀릴 때까지 유지(몽타주 비중이 0으로 줄인다).
	const float Keys[][3] = {
		{0.0f, 0.0f, 0.0f},
		{StrikeSeconds * 0.55f, -1.0f, 0.35f},
		{StrikeSeconds, 0.6f, 0.8f},
		{Peak, 1.0f, 1.0f},
		{End, 0.6f, 0.7f},
	};
	constexpr int32 Count = UE_ARRAY_COUNT(Keys);
	if (Position >= Keys[Count - 1][0])
	{
		OutLean = Keys[Count - 1][1];
		OutDip = Keys[Count - 1][2];
		return;
	}
	for (int32 Index = 1; Index < Count; ++Index)
	{
		if (Position > Keys[Index][0]) continue;
		const float Span = FMath::Max(KINDA_SMALL_NUMBER, Keys[Index][0] - Keys[Index - 1][0]);
		const float Alpha = FMath::SmoothStep(0.0f, 1.0f, (Position - Keys[Index - 1][0]) / Span);
		OutLean = FMath::Lerp(Keys[Index - 1][1], Keys[Index][1], Alpha);
		OutDip = FMath::Lerp(Keys[Index - 1][2], Keys[Index][2], Alpha);
		return;
	}
}

void UPDZombieAnimInstance::UpdateThrow(const APDZombie& Body, const float DeltaSeconds)
{
	float Lean = 0.0f;
	float Dip = 0.0f;
	float Weight = 0.0f;
	// 던지기 동작이 재생(풀리는 중 포함)되는 동안만, 그 비중만큼 자세를 더한다.
	const FPDZombieAttackAnim* Anim = Body.IsAlive() && Body.GetAttackState().bThrow ? Body.GetCurrentAttackAnim() : nullptr;
	const FAnimMontageInstance* Instance = Anim && IsValid(Anim->Montage) ? GetInstanceForMontage(Anim->Montage) : nullptr;
	if (Instance)
	{
		Weight = Instance->GetWeight();
		ComputeThrowPose(Instance->GetPosition(), Anim->StrikeSeconds, Anim->EndSeconds, Lean, Dip, ThrowPosePeakAfterStrikeSeconds);
	}
	const bool bWhileMoving = Body.GetAttackState().bWhileMoving;
	ThrowLookWeight = bWhileMoving ? Weight : 0.0f;
	if (bWhileMoving)
	{
		// 걸으며 던질 때는 다리가 걸음을 이어 가므로 체중 이동을 걷는 만큼 줄인다.
		const float Walk = FMath::Clamp(static_cast<float>(Body.GetVelocity().Size2D()) / ThrowWalkingFullSpeed, 0.0f, 1.0f);
		Weight *= FMath::Lerp(1.0f, ThrowWalkingPoseScale, Walk);
	}
	const float TargetLean = Weight * Lean * (Lean < 0.0f ? ThrowLeanBackDegrees : ThrowLeanForwardDegrees);
	ThrowLeanDegrees = FMath::FInterpTo(ThrowLeanDegrees, TargetLean, DeltaSeconds, ThrowPoseInterpSpeed);
	ThrowDip = FMath::FInterpTo(ThrowDip, Weight * Dip * ThrowPelvisDip, DeltaSeconds, ThrowPoseInterpSpeed);
	ThrowForward = FMath::FInterpTo(ThrowForward, Weight * FMath::Max(0.0f, Lean) * ThrowPelvisForward, DeltaSeconds, ThrowPoseInterpSpeed);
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
		HitLowerBack = FQuat::Identity;
		HitPelvisPush = FVector::ZeroVector;
		return;
	}
	// 밀리는 쪽으로 허리·윗가슴이 꺾였다가 스프링처럼 돌아온다(윗가슴은 허리 회전을 물려받아 합이 Degrees).
	// 머리는 그 위에 일부 더 꺾여 늦게 따라 흔들리는 느낌. 골반도 같은 쪽으로 조금 밀린다.
	const FQuat WorldDelta = MakeTilt(FVector::UpVector, FVector(HitAngle.X, HitAngle.Y, 0.0f), Degrees);
	const float LowerShare = FMath::Clamp(HitLowerBackShare, 0.0f, 1.0f);
	HitLowerBack = FQuat::Slerp(FQuat::Identity, WorldDelta, LowerShare);
	HitChestRotation = ToComponentSpace(FQuat::Slerp(FQuat::Identity, WorldDelta, 1.0f - LowerShare), ComponentRotation).Rotator();
	HitHeadRotation = ToComponentSpace(FQuat::Slerp(FQuat::Identity, WorldDelta, HitHeadShare), ComponentRotation).Rotator();
	HitPelvisPush = FVector(HitAngle.X, HitAngle.Y, 0.0f) * HitPelvisPushPerDegree;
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
		// 성능: 추적은 FootTraceIntervalSeconds마다만 하고, 그 사이에는 마지막 지면 높이를 지금 발바닥 높이 기준으로 다시 쓴다.
		FootTraceElapsed += DeltaSeconds;
		if (!bHasFootTrace || FootTraceElapsed >= FootTraceIntervalSeconds)
		{
			FootTraceElapsed = 0.0f;
			bHasFootTrace = true;
			bFootHitL = TraceFootGround(Body, FootBoneL, SoleZ, FootHitZL);
			bFootHitR = TraceFootGround(Body, FootBoneR, SoleZ, FootHitZR);
		}
		TargetL = bFootHitL ? FMath::Clamp(FootHitZL - SoleZ, -FootMaxOffset, FootMaxOffset) : 0.0f;
		TargetR = bFootHitR ? FMath::Clamp(FootHitZR - SoleZ, -FootMaxOffset, FootMaxOffset) : 0.0f;
	}
	else
	{
		// 다시 켜지면 바로 추적한다(꺼져 있던 동안의 결과를 쓰지 않음).
		bHasFootTrace = false;
	}
	FootGroundL = FMath::FInterpTo(FootGroundL, TargetL, DeltaSeconds, FootInterpSpeed);
	FootGroundR = FMath::FInterpTo(FootGroundR, TargetR, DeltaSeconds, FootInterpSpeed);
	// 한 발이 더 낮은 곳을 디디면 골반을 그만큼 내려 다리가 닿게 한다(높은 쪽 발은 무릎을 굽혀 올린다).
	PelvisGround = FMath::FInterpTo(PelvisGround, FMath::Min(0.0f, FMath::Min(TargetL, TargetR)), DeltaSeconds, FootInterpSpeed);
	const float Scale = Mesh ? FMath::Max(KINDA_SMALL_NUMBER, static_cast<float>(Mesh->GetComponentScale().Z)) : 1.0f;
	const FVector UpInComponent = ComponentRotation.Inverse().RotateVector(FVector::UpVector) / Scale;
	FootOffsetL = UpInComponent * FootGroundL;
	FootOffsetR = UpInComponent * FootGroundR;
	// 던지기 때 골반을 낮추고 앞으로, 피격 때 밀리는 쪽으로 옮긴다(발은 ik_foot에 남아 무릎이 굽는다).
	const FVector Shift = Body.GetActorForwardVector() * ThrowForward + HitPelvisPush;
	PelvisOffset = UpInComponent * (PelvisGround - ThrowDip) + ComponentRotation.Inverse().RotateVector(Shift) / Scale;
}

bool UPDZombieAnimInstance::TraceFootGround(const APDZombie& Body, const FName FootBone, const float SoleZ, float& OutGroundZ) const
{
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	UWorld* World = GetWorld();
	if (!Mesh || !World || !Mesh->DoesSocketExist(FootBone)) return false;
	const FVector Foot = Mesh->GetSocketLocation(FootBone);
	const FVector Start(Foot.X, Foot.Y, SoleZ + FootTraceUp);
	const FVector End(Foot.X, Foot.Y, SoleZ - FootTraceDown);
	// 바닥·구조물만 본다(다른 좀비·플레이어 몸은 제외).
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieFootTrace), false, &Body);
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, Start, End, Objects, Params) || Hit.bStartPenetrating) return false;
	OutGroundZ = static_cast<float>(Hit.ImpactPoint.Z);
	return true;
}
