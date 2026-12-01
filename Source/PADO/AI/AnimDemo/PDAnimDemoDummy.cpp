#include "PDAnimDemoDummy.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAnimDemo, Log, All);

namespace PDAnimDemo
{
	// 착지 알림을 받지 못해도 단계가 멈추지 않도록 예상 체공 시간에 더하는 여유.
	constexpr double JumpSafetyMargin = 2.0;

	// 떨어질 곳이 뛰는 곳보다 높을 때 최고점을 그보다 이만큼 더 올린다.
	constexpr double JumpMinClearance = 50.0;
}

APDAnimDemoDummy::APDAnimDemoDummy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;

	// 회전은 이 클래스가 직접 정한다. 컨트롤러 회전이 덮어쓰지 않게 한다.
	bUseControllerRotationYaw = false;

	// 컨트롤러가 없으면 이동 컴포넌트가 중력과 루트 모션을 처리하지 않는다. 배치든 스폰이든 기본 AI 컨트롤러가 빙의하게 한다.
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void APDAnimDemoDummy::BeginPlay()
{
	Super::BeginPlay();

	ActionReadyTimes.Init(0.0, Actions.Num());

	GetWorldTimerManager().SetTimer(CheckTimer, this, &APDAnimDemoDummy::CheckActions, CheckInterval, true);
}

void APDAnimDemoDummy::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(CheckTimer);
	EndStepMovement();

	Super::EndPlay(EndPlayReason);
}

void APDAnimDemoDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 회전은 서버(단독 플레이 포함)만 한다. 클라이언트는 복제된 회전을 받는다.
	const bool bAuthority = HasAuthority();
	const APawn* Target = FacingTarget.Get();

	if (const FPDAnimDemoStep* Step = GetActiveStep())
	{
		if (bAuthority && Step->bRotateDuringStep)
		{
			RotateToward(Target, DeltaSeconds, Step->TurnRate);
		}

		if (bStepMovementActive)
		{
			TickStepMovement(*Step);
		}
		return;
	}

	if (bAuthority && bFacePlayer)
	{
		RotateToward(Target, DeltaSeconds, TurnRate);
	}
}

void APDAnimDemoDummy::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	const FPDAnimDemoStep* Step = GetActiveStep();
	if (bStepMovementActive && Step && Step->MoveType == EPDAnimDemoMoveType::JumpCharge)
	{
		AdvanceStep(true);
	}
}

void APDAnimDemoDummy::RotateToward(const APawn* Target, float DeltaSeconds, float Rate)
{
	if (!Target)
	{
		return;
	}

	FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	ToTarget.Z = 0.0;
	if (ToTarget.IsNearlyZero())
	{
		return;
	}

	const FRotator Current = GetActorRotation();
	const FRotator Desired(Current.Pitch, ToTarget.Rotation().Yaw, Current.Roll);
	SetActorRotation(FMath::RInterpConstantTo(Current, Desired, DeltaSeconds, Rate));
}

void APDAnimDemoDummy::CheckActions()
{
	double Distance = 0.0;
	APawn* Target = FindClosestPlayerPawn(Distance);
	FacingTarget = Target;

	// 진행 중인 행동은 마지막 단계가 끝날 때까지 기다린다.
	if (!Target || ActiveActionIndex != INDEX_NONE)
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextActionTime)
	{
		return;
	}

	// 플레이 중에 배열 길이가 바뀌어도 기존 대기 시각은 유지하고 새 항목만 0으로 둔다.
	if (ActionReadyTimes.Num() != Actions.Num())
	{
		ActionReadyTimes.SetNumZeroed(Actions.Num());
	}

	for (int32 Index = 0; Index < Actions.Num(); ++Index)
	{
		const FPDAnimDemoAction& Action = Actions[Index];
		if (Distance > Action.MaxDistance || Now < ActionReadyTimes[Index] || FailedActionIndices.Contains(Index) || !IsActionPlayable(Action))
		{
			continue;
		}

		ActiveActionIndex = Index;
		if (StartStep(0))
		{
			return;
		}

		FailedActionIndices.Add(Index);
		ActiveActionIndex = INDEX_NONE;
		ActiveStepIndex = INDEX_NONE;
	}
}

bool APDAnimDemoDummy::IsActionPlayable(const FPDAnimDemoAction& Action) const
{
	if (Action.Steps.IsEmpty())
	{
		return false;
	}

	for (const FPDAnimDemoStep& Step : Action.Steps)
	{
		if (!Step.Montage)
		{
			return false;
		}
	}
	return true;
}

const FPDAnimDemoStep* APDAnimDemoDummy::GetActiveStep() const
{
	if (!Actions.IsValidIndex(ActiveActionIndex))
	{
		return nullptr;
	}

	const TArray<FPDAnimDemoStep>& Steps = Actions[ActiveActionIndex].Steps;
	return Steps.IsValidIndex(ActiveStepIndex) ? &Steps[ActiveStepIndex] : nullptr;
}

bool APDAnimDemoDummy::StartStep(int32 StepIndex)
{
	ActiveStepIndex = StepIndex;
	if (!PlayStepMontage())
	{
		return false;
	}

	if (const FPDAnimDemoStep* Step = GetActiveStep())
	{
		BeginStepMovement(*Step);
	}
	return true;
}

bool APDAnimDemoDummy::PlayStepMontage()
{
	const FPDAnimDemoStep* Step = GetActiveStep();
	UAnimMontage* Montage = Step ? Step->Montage.Get() : nullptr;
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;

	// 재생 전에 늘려서, 새 몽타주에 밀려 끝나는 이전 몽타주의 알림을 걸러낸다.
	const int32 PlaySerial = ++MontagePlaySerial;

	float Duration = 0.0f;
	if (Montage && AnimInstance)
	{
		// 같은 그룹이면 엔진이 새 몽타주의 블렌드 인으로 이전 몽타주를 내보낸다. 다른 그룹이면 그대로 남으므로 같은 시간으로 직접 내보낸다.
		UAnimMontage* PreviousMontage = ActiveStepMontage.Get();
		if (PreviousMontage && PreviousMontage != Montage && PreviousMontage->GetGroupName() != Montage->GetGroupName())
		{
			AnimInstance->Montage_Stop(Montage->GetDefaultBlendInTime(), PreviousMontage);
		}

		Duration = PlayAnimMontage(Montage);
	}

	if (Duration <= 0.0f)
	{
		UE_LOG(LogPDAnimDemo, Warning,
			TEXT("%s: Action %d step %d could not play montage %s. Check that the mesh has an Anim Blueprint with the montage's slot and shares the montage's skeleton. The action is skipped from now on."),
			*GetName(), ActiveActionIndex, ActiveStepIndex, *GetNameSafe(Montage));
		ActiveStepMontage = nullptr;
		return false;
	}

	ActiveStepMontage = Montage;

	FOnMontageBlendingOutStarted BlendingOutDelegate = FOnMontageBlendingOutStarted::CreateUObject(this, &APDAnimDemoDummy::OnStepMontageBlendingOut, PlaySerial);
	AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, Montage);
	return true;
}

void APDAnimDemoDummy::BeginStepMovement(const FPDAnimDemoStep& Step)
{
	StepStartTime = GetWorld()->GetTimeSeconds();
	StepStartLocation = GetActorLocation();

	bStepMovementActive = Step.MoveType != EPDAnimDemoMoveType::None;
	if (!bStepMovementActive)
	{
		return;
	}

	// 이동은 코드가 맡으므로 그동안 몽타주 루트 모션은 뽑아내기만 하고 버린다. 뽑아내지 않으면 메시가 캡슐에서 벗어난다.
	if (UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
	{
		if (!bRootMotionModeOverridden)
		{
			SavedRootMotionMode = AnimInstance->RootMotionMode;
			bRootMotionModeOverridden = true;
		}
		AnimInstance->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
	}

	switch (Step.MoveType)
	{
	case EPDAnimDemoMoveType::RunCharge:
		ChargeDirection = GetActorForwardVector().GetSafeNormal2D();
		if (UCharacterMovementComponent* Movement = GetCharacterMovement(); Movement && HasAuthority())
		{
			if (!bWalkSpeedOverridden)
			{
				SavedMaxWalkSpeed = Movement->MaxWalkSpeed;
				bWalkSpeedOverridden = true;
			}
			Movement->MaxWalkSpeed = Step.RunSpeed;
		}
		break;

	case EPDAnimDemoMoveType::JumpCharge:
		LaunchJump(Step);
		break;

	default:
		break;
	}
}

void APDAnimDemoDummy::LaunchJump(const FPDAnimDemoStep& Step)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const double CurrentGravity = Movement ? FMath::Abs(static_cast<double>(Movement->GetGravityZ())) : 0.0;
	if (CurrentGravity <= UE_KINDA_SMALL_NUMBER)
	{
		UE_LOG(LogPDAnimDemo, Warning, TEXT("%s: Jump charge needs gravity. The step ends when its montage ends."), *GetName());
		bStepMovementActive = false;
		return;
	}

	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const double HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const double StartFeetZ = GetActorLocation().Z - HalfHeight;

	FVector Horizontal = GetActorForwardVector().GetSafeNormal2D() * Step.JumpDistance;
	double TargetRise = 0.0;

	const APawn* Target = FacingTarget.Get();
	if (Step.JumpTarget == EPDAnimDemoJumpTarget::PlayerLocation && Target)
	{
		float TargetRadius = 0.0f;
		float TargetHalfHeight = 0.0f;
		Target->GetSimpleCollisionCylinder(TargetRadius, TargetHalfHeight);

		// 플레이어 위에 올라타지 않도록 두 캡슐이 맞닿는 곳에 떨어진다.
		FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
		ToTarget.Z = 0.0;
		const double StopDistance = Capsule->GetScaledCapsuleRadius() + TargetRadius;
		Horizontal = ToTarget.GetSafeNormal() * FMath::Max(ToTarget.Size() - StopDistance, 0.0);
		TargetRise = (Target->GetActorLocation().Z - TargetHalfHeight) - StartFeetZ;
	}

	// 떨어질 곳이 최고점보다 높으면 닿지 못하므로 최고점을 그보다 올린다.
	const double Apex = FMath::Max(static_cast<double>(Step.JumpHeight), TargetRise + PDAnimDemo::JumpMinClearance);

	double Gravity = CurrentGravity;
	double AirTime = 0.0;
	if (Step.JumpTiming == EPDAnimDemoJumpTiming::HeightAndArrivalTime)
	{
		// 올라가는 시간 √(2·Apex/g)와 내려오는 시간 √(2·(Apex−Rise)/g)를 더한 값이 도착 시간이 되는 중력을 구한다.
		AirTime = Step.JumpArrivalTime;
		const double RootSum = FMath::Sqrt(2.0 * Apex) + FMath::Sqrt(2.0 * (Apex - TargetRise));
		Gravity = FMath::Square(RootSum / AirTime);

		// 현재 배율을 뺀 기본 중력 대비 배율로 바꿔 점프 동안만 적용한다. 단계가 끝나면 EndStepMovement가 되돌린다.
		if (!bGravityScaleOverridden)
		{
			SavedGravityScale = Movement->GravityScale;
			bGravityScaleOverridden = true;
		}
		const double BaseGravity = CurrentGravity / FMath::Abs(static_cast<double>(SavedGravityScale));
		Movement->GravityScale = static_cast<float>(Gravity / BaseGravity);
	}

	const double UpSpeed = FMath::Sqrt(2.0 * Gravity * Apex);

	// 도착 시간을 정하지 않았으면 높이와 중력으로 정해진다.
	if (AirTime <= 0.0)
	{
		AirTime = UpSpeed / Gravity + FMath::Sqrt(2.0 * (Apex - TargetRise) / Gravity);
	}

	JumpSafetyEndTime = GetWorld()->GetTimeSeconds() + AirTime + PDAnimDemo::JumpSafetyMargin;

	if (HasAuthority())
	{
		LaunchCharacter(Horizontal / AirTime + FVector(0.0, 0.0, UpSpeed), true, true);
	}
}

void APDAnimDemoDummy::TickStepMovement(const FPDAnimDemoStep& Step)
{
	const double Elapsed = GetWorld()->GetTimeSeconds() - StepStartTime;

	switch (Step.MoveType)
	{
	case EPDAnimDemoMoveType::RunCharge:
	{
		if (HasAuthority())
		{
			// 회전을 켜면 도는 대로 따라 꺾이고, 끄면 시작할 때 방향으로 직진한다.
			const FVector Direction = Step.bRotateDuringStep ? GetActorForwardVector().GetSafeNormal2D() : ChargeDirection;
			AddMovementInput(Direction, 1.0f);
		}

		// 클라이언트는 복제된 위치로 같은 조건을 판단한다.
		const double Traveled = FVector::Dist2D(StepStartLocation, GetActorLocation());
		if (Traveled >= Step.RunMaxDistance || Elapsed >= Step.RunMaxTime)
		{
			AdvanceStep(true);
		}
		break;
	}

	case EPDAnimDemoMoveType::JumpCharge:
		if (GetWorld()->GetTimeSeconds() >= JumpSafetyEndTime)
		{
			UE_LOG(LogPDAnimDemo, Log, TEXT("%s: Jump charge did not land in time. Moving to the next step."), *GetName());
			AdvanceStep(true);
		}
		break;

	default:
		break;
	}
}

void APDAnimDemoDummy::OnStepMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 PlaySerial)
{
	if (PlaySerial != MontagePlaySerial || ActiveActionIndex == INDEX_NONE)
	{
		return;
	}

	// 이동이 아직 끝나지 않았으면 같은 몽타주를 다시 재생해 이동이 끝날 때까지 이어 간다.
	if (bStepMovementActive)
	{
		if (!PlayStepMontage())
		{
			FailedActionIndices.Add(ActiveActionIndex);
			FinishAction(false);
		}
		return;
	}

	AdvanceStep(false);
}

void APDAnimDemoDummy::AdvanceStep(bool bMontageStillPlaying)
{
	EndStepMovement();

	const int32 NextStepIndex = ActiveStepIndex + 1;
	if (Actions.IsValidIndex(ActiveActionIndex) && Actions[ActiveActionIndex].Steps.IsValidIndex(NextStepIndex))
	{
		if (StartStep(NextStepIndex))
		{
			return;
		}
		FailedActionIndices.Add(ActiveActionIndex);
	}

	// 이동 조건으로 끝난 몽타주는 아직 재생 중이므로 블렌드 아웃으로 내보낸다.
	FinishAction(bMontageStillPlaying);
}

void APDAnimDemoDummy::FinishAction(bool bStopMontage)
{
	EndStepMovement();

	const int32 FinishedIndex = ActiveActionIndex;
	ActiveActionIndex = INDEX_NONE;
	ActiveStepIndex = INDEX_NONE;

	// 남은 몽타주 알림을 무시하게 한다.
	++MontagePlaySerial;

	UAnimMontage* Montage = ActiveStepMontage.Get();
	ActiveStepMontage = nullptr;
	if (bStopMontage && Montage)
	{
		StopAnimMontage(Montage);
	}

	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	NextActionTime = Now + DelayBetweenActions;

	if (Actions.IsValidIndex(FinishedIndex) && ActionReadyTimes.IsValidIndex(FinishedIndex))
	{
		ActionReadyTimes[FinishedIndex] = Now + Actions[FinishedIndex].Cooldown;
	}
}

void APDAnimDemoDummy::EndStepMovement()
{
	bStepMovementActive = false;

	if (bWalkSpeedOverridden)
	{
		if (UCharacterMovementComponent* Movement = GetCharacterMovement())
		{
			Movement->MaxWalkSpeed = SavedMaxWalkSpeed;
		}
		bWalkSpeedOverridden = false;
	}

	if (bGravityScaleOverridden)
	{
		if (UCharacterMovementComponent* Movement = GetCharacterMovement())
		{
			Movement->GravityScale = SavedGravityScale;
		}
		bGravityScaleOverridden = false;
	}

	if (bRootMotionModeOverridden)
	{
		if (UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
		{
			AnimInstance->SetRootMotionMode(SavedRootMotionMode);
		}
		bRootMotionModeOverridden = false;
	}
}

APawn* APDAnimDemoDummy::FindClosestPlayerPawn(double& OutDistance) const
{
	APawn* Closest = nullptr;
	double ClosestDistanceSquared = TNumericLimits<double>::Max();
	const FVector MyLocation = GetActorLocation();

	// 클라이언트에서도 다른 플레이어의 Pawn을 찾도록 컨트롤러 대신 PlayerState가 있는 Pawn을 본다.
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* Pawn = *It;
		if (Pawn == this || !Pawn->IsPlayerControlled())
		{
			continue;
		}

		const double DistanceSquared = FVector::DistSquared(MyLocation, Pawn->GetActorLocation());
		if (DistanceSquared < ClosestDistanceSquared)
		{
			ClosestDistanceSquared = DistanceSquared;
			Closest = Pawn;
		}
	}

	OutDistance = Closest ? FMath::Sqrt(ClosestDistanceSquared) : 0.0;
	return Closest;
}
