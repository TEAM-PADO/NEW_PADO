#include "PADO/Character/PDFirstPersonAimAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"

namespace PDFirstPersonAimAnimation
{
	/** 대기·이동을 바꾸는 속도다(1/초). 걷기 시작과 멈춤이 끊기지 않을 만큼만 부드럽게 한다. */
	constexpr float MoveWeightInterpSpeed = 8.0f;

	/** 사격 동작이 끝나기 전 반복 동작으로 돌아가는 시간이다(초). */
	constexpr float FireBlendOutTime = 0.1f;

	float AdvanceLooping(float Time, float DeltaSeconds, const UAnimSequenceBase* Animation)
	{
		const float Length = Animation ? Animation->GetPlayLength() : 0.0f;
		return Length > UE_SMALL_NUMBER ? FMath::Fmod(Time + DeltaSeconds, Length) : 0.0f;
	}
}

/** 평가 스레드에서 세 동작을 샘플링해 섞는다. 게임 스레드가 매 프레임 재생 상태를 넣어 준다. */
struct FPDFirstPersonAimAnimInstanceProxy : public FAnimInstanceProxy
{
	FPDFirstPersonAimAnimInstanceProxy() = default;

	explicit FPDFirstPersonAimAnimInstanceProxy(UAnimInstance* InAnimInstance)
		: FAnimInstanceProxy(InAnimInstance)
	{
	}

	const UAnimSequenceBase* Idle = nullptr;
	const UAnimSequenceBase* Move = nullptr;
	const UAnimSequenceBase* Fire = nullptr;
	float IdleTime = 0.0f;
	float MoveTime = 0.0f;
	float FireTime = 0.0f;
	float MoveWeight = 0.0f;
	float FireWeight = 0.0f;

protected:
	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!Idle)
		{
			Output.ResetToRefPose();
			return true;
		}

		Sample(*Idle, IdleTime, Output);
		BlendOver(Output, Move, MoveTime, MoveWeight);
		BlendOver(Output, Fire, FireTime, FireWeight);
		return true;
	}

private:
	static void Sample(const UAnimSequenceBase& Animation, float Time, FPoseContext& Pose)
	{
		FAnimationPoseData PoseData(Pose);
		Animation.GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(Time)));
	}

	/** Output 위에 Animation을 Weight만큼 덮는다. */
	static void BlendOver(FPoseContext& Output, const UAnimSequenceBase* Animation, float Time, float Weight)
	{
		if (!Animation || Weight <= UE_KINDA_SMALL_NUMBER)
		{
			return;
		}

		FPoseContext Other(Output);
		Sample(*Animation, Time, Other);
		FAnimationPoseData OutputData(Output);
		FAnimationPoseData OtherData(Other);
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(OutputData, OtherData, 1.0f - FMath::Min(Weight, 1.0f));
	}
};

FAnimInstanceProxy* UPDFirstPersonAimAnimInstance::CreateAnimInstanceProxy()
{
	return new FPDFirstPersonAimAnimInstanceProxy(this);
}

void UPDFirstPersonAimAnimInstance::SetAnimations(
	UAnimSequenceBase* InIdle,
	UAnimSequenceBase* InMove,
	UAnimSequenceBase* InFire)
{
	IdleAnimation = InIdle;
	MoveAnimation = InMove;
	FireAnimation = InFire;
	IdleTime = 0.0f;
	MoveTime = 0.0f;
	FireTime = 0.0f;
	FireWeight = 0.0f;
	bFirePlaying = false;
	PushToProxy();
}

void UPDFirstPersonAimAnimInstance::PlayFire()
{
	if (!FireAnimation)
	{
		return;
	}

	// 연사는 발마다 처음부터 다시 재생한다. 사격 동작은 조준 자세에서 시작한다.
	FireTime = 0.0f;
	FireWeight = 1.0f;
	bFirePlaying = true;
	PushToProxy();
}

void UPDFirstPersonAimAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	using namespace PDFirstPersonAimAnimation;

	// 이동 비율은 지금 이동 방식의 최대 속도 대비 실제 수평 속도다. 조준 이동은 걷기 속도다.
	float TargetMoveWeight = 0.0f;
	if (const APawn* Pawn = TryGetPawnOwner())
	{
		const UPawnMovementComponent* Movement = Pawn->GetMovementComponent();
		const float MaxSpeed = Movement ? Movement->GetMaxSpeed() : 0.0f;
		if (MoveAnimation && MaxSpeed > UE_SMALL_NUMBER)
		{
			TargetMoveWeight = FMath::Clamp(Pawn->GetVelocity().Size2D() / MaxSpeed, 0.0f, 1.0f);
		}
	}
	MoveWeight = FMath::FInterpTo(MoveWeight, TargetMoveWeight, DeltaSeconds, MoveWeightInterpSpeed);

	IdleTime = AdvanceLooping(IdleTime, DeltaSeconds, IdleAnimation);
	MoveTime = AdvanceLooping(MoveTime, DeltaSeconds, MoveAnimation);

	if (bFirePlaying && FireAnimation)
	{
		FireTime += DeltaSeconds;
		const float Remaining = FireAnimation->GetPlayLength() - FireTime;
		if (Remaining <= 0.0f)
		{
			bFirePlaying = false;
			FireWeight = 0.0f;
		}
		else
		{
			FireWeight = FMath::Clamp(Remaining / FireBlendOutTime, 0.0f, 1.0f);
		}
	}
	else
	{
		bFirePlaying = false;
		FireWeight = 0.0f;
	}

	PushToProxy();
}

void UPDFirstPersonAimAnimInstance::PushToProxy()
{
	FPDFirstPersonAimAnimInstanceProxy& Proxy = GetProxyOnGameThread<FPDFirstPersonAimAnimInstanceProxy>();
	Proxy.Idle = IdleAnimation;
	Proxy.Move = MoveAnimation;
	Proxy.Fire = FireAnimation;
	Proxy.IdleTime = IdleTime;
	Proxy.MoveTime = MoveTime;
	Proxy.FireTime = FireTime;
	Proxy.MoveWeight = MoveWeight;
	Proxy.FireWeight = FireWeight;
}
