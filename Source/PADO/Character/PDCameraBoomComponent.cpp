#include "PADO/Character/PDCameraBoomComponent.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace PDCameraBoom
{
	/** 이보다 작은 거리 차이는 같다고 본다(cm). */
	constexpr float Tolerance = 0.1f;
	/** 검사 구를 벽면에서 띄우는 거리다(cm). 벽에 닿은 채 나란히 검사하면 시작부터 막힌 것으로 나온다. */
	constexpr float SkinWidth = 1.f;
	/** 한 프레임에 이보다 멀리 옮겨지면 순간 이동으로 보고 보간하지 않는다(cm). */
	constexpr float TeleportDistance = 500.f;
	/** 뒤 거리가 막혔을 때 어깨 간격을 나누어 살펴보는 단계 수와, 고른 뒤 경계를 좁히는 횟수다. */
	constexpr int32 SideSteps = 4;
	constexpr int32 SideRefinements = 3;
	/** 어깨 간격을 고를 때 뒤 거리(비중 1)에 비해 어깨 간격을 얼마나 중요하게 볼지 정한다. */
	constexpr float SideWeight = 0.4f;
	/** 어깨 간격을 넓혀도 뒤 거리가 이만큼까지 짧아지는 것은 같은 거리로 본다(cm). */
	constexpr float RoomTolerance = 2.f;
	/** 어깨 간격을 부드럽게 줄이는 동안 뒤 거리를 이보다 많이 잃으면 어깨 간격을 바로 맞춘다(cm). */
	constexpr float SideSnapLoss = 20.f;
	/** 예측 자리의 수다. 중간의 기둥처럼 얇은 것을 놓치지 않게 나누어 본다. */
	constexpr int32 PredictionSteps = 2;
	/** 이보다 느린 이동(cm/초)과 작은 회전(도)은 예측하지 않는다. */
	constexpr float MinPredictionSpeed = 10.f;
	constexpr float MinPredictionYaw = 1.f;
	/** 마우스 입력의 프레임별 흔들림을 덜어내는 회전 속도 보간이다(1/초). */
	constexpr float YawRateInterpSpeed = 15.f;
}

float FPDCameraBoomLimit::Update(
	float Desired,
	float Target,
	float Hard,
	float DeltaTime,
	float PullInSpeed,
	float ReturnSpeed,
	float ReturnDelay)
{
	Hard = FMath::Min(Hard, Desired);
	Target = FMath::Min(Target, Hard);
	if (!bInitialized)
	{
		bInitialized = true;
		Value = Target;
		HoldTime = ReturnDelay;
	}
	else
	{
		// 막혀 있지 않으면 조준 전환 등으로 바뀌는 원래 거리를 지연 없이 그대로 쓴다.
		// 원래 거리가 제한보다 짧아진 경우(조준하며 다가옴)도 같다.
		if (!bLimited || Value > Desired)
		{
			Value = Desired;
		}
		if (Target <= Value + PDCameraBoom::Tolerance)
		{
			Value = FMath::FInterpTo(Value, Target, DeltaTime, PullInSpeed);
			HoldTime = ReturnDelay;
		}
		else if (HoldTime > 0.f)
		{
			HoldTime -= DeltaTime;
		}
		else
		{
			Value = FMath::FInterpTo(Value, Target, DeltaTime, ReturnSpeed);
		}
		PullTo(Hard, ReturnDelay);
	}
	bLimited = Value < Desired - PDCameraBoom::Tolerance;
	return Value;
}

void FPDCameraBoomLimit::PullTo(float NewValue, float ReturnDelay)
{
	if (NewValue < Value)
	{
		Value = NewValue;
		HoldTime = ReturnDelay;
		bLimited = true;
	}
}

void UPDCameraBoomComponent::UpdateDesiredArmLocation(
	bool bDoTrace,
	bool bDoLocationLag,
	bool bDoRotationLag,
	float DeltaTime)
{
	if (!bDoTrace || TargetArmLength == 0.f || !IsViewedByLocalPlayer())
	{
		bCollisionInitialized = false;
		Super::UpdateDesiredArmLocation(bDoTrace, bDoLocationLag, bDoRotationLag, DeltaTime);
		return;
	}

	// 지연과 막히지 않은 위치는 엔진이 계산한다. 위치는 UnfixedCameraPosition, 회전은 PreviousDesiredRot에 남는다.
	const FVector LastOrigin = PreviousArmOrigin;
	const float LastYaw = PreviousDesiredRot.Yaw;
	Super::UpdateDesiredArmLocation(false, bDoLocationLag, bDoRotationLag, DeltaTime);

	const FVector Origin = PreviousArmOrigin;
	const FRotator Rotation = PreviousDesiredRot;
	if (!bCollisionInitialized
		|| FVector::DistSquared(Origin, LastOrigin) > FMath::Square(PDCameraBoom::TeleportDistance))
	{
		bCollisionInitialized = true;
		HeightLimit = FPDCameraBoomLimit();
		SideLimit = FPDCameraBoomLimit();
		LengthLimit = FPDCameraBoomLimit();
		YawRate = 0.f;
	}
	else if (DeltaTime > UE_KINDA_SMALL_NUMBER)
	{
		const float RawYawRate = FRotator::NormalizeAxis(Rotation.Yaw - LastYaw) / DeltaTime;
		YawRate = FMath::FInterpTo(YawRate, RawYawRate, DeltaTime, PDCameraBoom::YawRateInterpSpeed);
	}

	// 1. 위: 몸 중심에서 어깨 높이까지. 몸 안을 지나므로 앉은 채 낮은 곳을 지날 때만 막힌다.
	const FVector DesiredTop = PreviousDesiredLoc + FVector::UpVector * SocketOffset.Z;
	const FVector HeightVector = DesiredTop - Origin;
	const FVector HeightDirection = HeightVector.GetSafeNormal();
	const float DesiredHeight = HeightVector.Size();
	const float HardHeight = SweepDistance(Origin, HeightDirection, DesiredHeight);
	const float Height = HeightLimit.Update(
		DesiredHeight, HardHeight, HardHeight, DeltaTime, PullInSpeed, ReturnSpeed, ReturnDelay);
	const FVector Top = Origin + HeightDirection * Height;

	FPose Pose;
	Pose.Side = FMath::Abs(SocketOffset.Y);
	Pose.Right = FRotationMatrix(Rotation).GetScaledAxis(EAxis::Y) * (SocketOffset.Y < 0.f ? -1.f : 1.f);
	const FVector BackVector = UnfixedCameraPosition - (DesiredTop + Pose.Right * Pose.Side);
	Pose.Back = BackVector.GetSafeNormal();
	Pose.Length = BackVector.Size();

	const FRoom Room = MeasureRoom(Top, Pose);
	const FRoom PredictedRoom = MeasurePredictedRoom(Top, Pose);

	// 2. 옆: 어깨 간격.
	float Side = SideLimit.Update(
		Pose.Side,
		FMath::Min(Room.Side, PredictedRoom.Side),
		Room.ClearSide,
		DeltaTime,
		PullInSpeed,
		ReturnSpeed,
		ReturnDelay);
	float ClearLength = SweepDistance(Top + Pose.Right * Side, Pose.Back, Pose.Length);
	if (Room.Side < Side
		&& ClearLength + PDCameraBoom::SideSnapLoss < FMath::Min(Room.Length, LengthLimit.Value))
	{
		// 어깨 간격이 천천히 줄어드는 동안 뒤 거리가 크게 튀는 것보다 어깨를 바로 좁히는 편이 덜 흔들린다.
		SideLimit.PullTo(Room.Side, ReturnDelay);
		Side = Room.Side;
		ClearLength = Room.Length;
	}

	// 3. 뒤: 시선 방향의 거리.
	const float Length = LengthLimit.Update(
		Pose.Length,
		FMath::Min(ClearLength, PredictedRoom.Length),
		ClearLength,
		DeltaTime,
		PullInSpeed,
		ReturnSpeed,
		ReturnDelay);

	const FVector ResultLocation = Top + Pose.Right * Side + Pose.Back * Length;
	bIsCameraFixed = !ResultLocation.Equals(UnfixedCameraPosition, PDCameraBoom::Tolerance);
	const FTransform RelativeCamera =
		FTransform(Rotation, ResultLocation).GetRelativeTransform(GetComponentTransform());
	RelativeSocketLocation = RelativeCamera.GetLocation();
	RelativeSocketRotation = RelativeCamera.GetRotation();
	UpdateChildTransforms();
}

bool UPDCameraBoomComponent::IsViewedByLocalPlayer() const
{
	const UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return false;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (Controller && Controller->IsLocalController() && Controller->GetViewTarget() == GetOwner())
		{
			return true;
		}
	}
	return false;
}

float UPDCameraBoomComponent::SweepDistance(const FVector& Start, const FVector& Direction, float Distance) const
{
	if (Distance <= UE_KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	FHitResult Hit;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(PDCameraBoomSweep), false, GetOwner());
	if (!GetWorld()->SweepSingleByChannel(
		Hit,
		Start,
		Start + Direction * Distance,
		FQuat::Identity,
		ProbeChannel,
		FCollisionShape::MakeSphere(ProbeSize),
		Query))
	{
		return Distance;
	}
	return FMath::Max(0.f, Hit.Distance - PDCameraBoom::SkinWidth);
}

UPDCameraBoomComponent::FRoom UPDCameraBoomComponent::MeasureRoom(const FVector& Top, const FPose& Pose) const
{
	const auto MeasureLength = [this, &Top, &Pose](float Side)
	{
		return SweepDistance(Top + Pose.Right * Side, Pose.Back, Pose.Length);
	};

	FRoom Room;
	Room.ClearSide = SweepDistance(Top, Pose.Right, Pose.Side);
	Room.Side = Room.ClearSide;
	Room.Length = MeasureLength(Room.Side);
	const float MinSide = FMath::Min(Room.ClearSide, MinSideOffset);
	if (Room.Length >= Pose.Length - PDCameraBoom::Tolerance || MinSide >= Room.ClearSide)
	{
		return Room;
	}

	// 뒤가 막혔다. 어깨를 좁히면 뒤가 트이는지 보고, 잃는 어깨 간격보다 얻는 뒤 거리가 클 때만 좁힌다.
	const auto Score = [&Pose](float Side, float Length)
	{
		return Length / Pose.Length + PDCameraBoom::SideWeight * Side / Pose.Side;
	};
	float BestScore = Score(Room.Side, Room.Length);
	float BlockedSide = Room.Side;
	for (int32 Step = PDCameraBoom::SideSteps - 1; Step >= 0; --Step)
	{
		const float StepAlpha = 1.f / PDCameraBoom::SideSteps;
		const float Side = FMath::Lerp(MinSide, Room.ClearSide, Step * StepAlpha);
		const float Length = MeasureLength(Side);
		const float StepScore = Score(Side, Length);
		if (StepScore > BestScore)
		{
			BestScore = StepScore;
			Room.Side = Side;
			Room.Length = Length;
			BlockedSide = FMath::Lerp(MinSide, Room.ClearSide, (Step + 1) * StepAlpha);
		}
	}

	// 고른 간격과 그 바로 위 단계 사이에서 같은 뒤 거리를 지키는 가장 넓은 어깨 간격을 찾는다.
	for (int32 Index = 0; Index < PDCameraBoom::SideRefinements && BlockedSide > Room.Side; ++Index)
	{
		const float Side = 0.5f * (Room.Side + BlockedSide);
		const float Length = MeasureLength(Side);
		if (Length >= Room.Length - PDCameraBoom::RoomTolerance)
		{
			Room.Side = Side;
			Room.Length = Length;
		}
		else
		{
			BlockedSide = Side;
		}
	}
	return Room;
}

UPDCameraBoomComponent::FRoom UPDCameraBoomComponent::MeasurePredictedRoom(const FVector& Top, const FPose& Pose) const
{
	FRoom Narrowest;
	Narrowest.ClearSide = Pose.Side;
	Narrowest.Side = Pose.Side;
	Narrowest.Length = Pose.Length;

	const FVector Velocity = GetOwner() ? GetOwner()->GetVelocity() : FVector::ZeroVector;
	const FVector MoveDirection = Velocity.GetSafeNormal2D();
	const float MoveSpeed = Velocity.Size2D();
	const bool bMoving = MoveSpeed >= PDCameraBoom::MinPredictionSpeed;
	const bool bTurning = FMath::Abs(YawRate) * PredictionTime >= PDCameraBoom::MinPredictionYaw;
	if (PredictionTime <= 0.f || (!bMoving && !bTurning))
	{
		return Narrowest;
	}

	for (int32 Step = 1; Step <= PDCameraBoom::PredictionSteps; ++Step)
	{
		const float Time = PredictionTime * Step / PDCameraBoom::PredictionSteps;
		FVector PredictedTop = Top;
		if (bMoving)
		{
			// 몸도 벽을 지나가지 못하므로 막힌 곳까지만 옮긴다.
			PredictedTop += MoveDirection * SweepDistance(Top, MoveDirection, MoveSpeed * Time);
		}
		FPose PredictedPose = Pose;
		if (bTurning)
		{
			const float Yaw = FMath::Clamp(YawRate * Time, -MaxPredictionYaw, MaxPredictionYaw);
			PredictedPose.Right = Pose.Right.RotateAngleAxis(Yaw, FVector::UpVector);
			PredictedPose.Back = Pose.Back.RotateAngleAxis(Yaw, FVector::UpVector);
		}
		const FRoom Room = MeasureRoom(PredictedTop, PredictedPose);
		Narrowest.Side = FMath::Min(Narrowest.Side, Room.Side);
		Narrowest.Length = FMath::Min(Narrowest.Length, Room.Length);
	}
	return Narrowest;
}
