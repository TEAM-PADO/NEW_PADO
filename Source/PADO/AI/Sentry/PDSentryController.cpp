#include "PDSentryController.h"

#include "PDSentry.h"
#include "PADO/AI/PDAIAim.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "StateTree.h"

APDSentryController::APDSentryController()
{
	// 시야는 포탑 방향이다. 탐조등보다 조금 넓게 본다.
	SightHalfAngle = 50.0f;
	StateTreeAsset = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/Game/PADO/AI/StateTree/ST_Sentry.ST_Sentry")));
}

void APDSentryController::OnPossess(APawn* InPawn)
{
	// 공용 빙의가 첫 상태(경계 훑기)를 시작하기 전에 센트리를 알아야 한다.
	Sentry = Cast<APDSentry>(InPawn);
	Super::OnPossess(InPawn);
}

void APDSentryController::BeginInitialBehavior()
{
	Behavior = EPDSentryBehavior::Idle;
	BeginIdle();
}

void APDSentryController::OnBehaviorStopped()
{
	Behavior = EPDSentryBehavior::Stopped;
}

// ---------------------------------------------------------------------------
// StateTree 상태 태스크

bool APDSentryController::EnterStateTreeBehavior(const EPDSentryBehavior State)
{
	if (!HasAuthority() || !Sentry.IsValid() || IsBehaviorStopped() || State == EPDSentryBehavior::Stopped) return false;
	const EPDSentryBehavior Previous = Behavior;
	AActor* RequestTarget = bCombatRequested && IsEligibleTarget(CombatRequestTarget.Get()) ? CombatRequestTarget.Get() : nullptr;
	ClearTransitionSignals();
	// 시작 상태 진입(이미 경계 훑기)과 같은 상태 재선택은 시작 동작을 다시 하지 않는다.
	if (State == Previous) return true;
	switch (State)
	{
	case EPDSentryBehavior::Idle:
		BeginIdle();
		return true;
	case EPDSentryBehavior::Combat:
		// 요청 표적이 그 사이 무효가 됐어도 교전에 들어간다. 첫 판단이 보이는 표적을 고르거나 표적 상실을 정한다.
		BeginCombat(RequestTarget);
		return true;
	case EPDSentryBehavior::Alert:
		// 교전에서 오면 마지막 목격 위치, 경계 훑기에서 오면 들은 소음 위치다.
		BeginAlert(Previous == EPDSentryBehavior::Combat || !TargetSensing->HasNoise()
			? TargetSensing->GetLastSeenLocation() : TargetSensing->GetNoiseLocation());
		return true;
	default:
		return false;
	}
}

void APDSentryController::TickStateTreeBehavior(const EPDSentryBehavior State, const float DeltaSeconds)
{
	// 판단은 현재 상태의 태스크 하나만 한다.
	if (State != Behavior) return;
	RunDecisionStep(DeltaSeconds);
}

bool APDSentryController::HasTransitionSignal(const EPDSentryTransitionSignal Signal) const
{
	if (!Sentry.IsValid() || IsBehaviorStopped()) return false;
	switch (Signal)
	{
	case EPDSentryTransitionSignal::CombatRequested:
		return Behavior != EPDSentryBehavior::Combat && bCombatRequested && IsEligibleTarget(CombatRequestTarget.Get());
	case EPDSentryTransitionSignal::TargetLost:
		return Behavior == EPDSentryBehavior::Combat && bTargetLostSignal;
	case EPDSentryTransitionSignal::AlertRequested:
		return Behavior == EPDSentryBehavior::Idle && bAlertSignal;
	case EPDSentryTransitionSignal::AlertFinished:
		return Behavior == EPDSentryBehavior::Alert && bAlertFinishedSignal;
	default:
		return false;
	}
}

void APDSentryController::ClearTransitionSignals()
{
	Super::ClearTransitionSignals();
	bAlertSignal = false;
	bAlertFinishedSignal = false;
}

// ---------------------------------------------------------------------------
// 판단

void APDSentryController::UpdateBehavior(const TArray<AActor*>& EligibleVisible, const float StepSeconds)
{
	if (!Sentry.IsValid()) return;
	switch (Behavior)
	{
	case EPDSentryBehavior::Idle: UpdateIdle(EligibleVisible, StepSeconds); break;
	case EPDSentryBehavior::Combat: UpdateCombat(EligibleVisible); break;
	case EPDSentryBehavior::Alert: UpdateAlert(EligibleVisible, StepSeconds); break;
	default: break;
	}
}

void APDSentryController::UpdateIdle(const TArray<AActor*>& EligibleVisible, const float StepSeconds)
{
	if (bCombatRequested || bAlertSignal) return;
	// 발견: 발견 거리 안의 가장 가까운 플레이어를 이어서 본 시간을 센다. 다른 사람으로 바뀌면 새로 센다.
	TArray<AActor*> InRange;
	for (AActor* Actor : EligibleVisible)
	{
		if (FVector::DistSquared(Sentry->GetActorLocation(), Actor->GetActorLocation()) <= FMath::Square(DetectionRange))
			InRange.Add(Actor);
	}
	if (AActor* Seen = SelectNearestTarget(InRange))
	{
		DiscoverySeconds = DiscoveryCandidate.Get() == Seen ? DiscoverySeconds + StepSeconds : StepSeconds;
		DiscoveryCandidate = Seen;
		if (DiscoverySeconds >= DetectionSeconds)
		{
			RequestCombat(Seen);
			return;
		}
	}
	else
	{
		DiscoveryCandidate.Reset();
		DiscoverySeconds = 0.0f;
	}
	if (TargetSensing->HasNoise()) bAlertSignal = true;
}

void APDSentryController::UpdateCombat(const TArray<AActor*>& EligibleVisible)
{
	AActor* Target = CurrentTarget.Get();
	// 기절·사망·탈출·접속 종료한 표적은 바로 놓는다.
	if (Target && !IsEligibleTarget(Target))
	{
		ClearTarget();
		Target = nullptr;
	}
	bTargetVisible = Target && EligibleVisible.Contains(Target);
	if (!bTargetVisible)
	{
		// 가려진 표적은 유예 동안 마지막 목격 위치를 겨눈다. 유예가 지나면 보이는 다른 플레이어로 바꾸거나 경계로 넘어간다.
		const bool bGraceOver = !Target || BehaviorTime - TargetSeenTime >= LostSightGraceSeconds;
		if (!bGraceOver) return;
		AActor* Next = SelectNearestTarget(EligibleVisible);
		if (!Next)
		{
			bTargetLostSignal = true;
			StopAttack();
			return;
		}
		SwitchTarget(Next);
		Target = Next;
		bTargetVisible = true;
	}
	TargetSensing->RememberVisibleTarget(*Target);
	TargetSeenTime = BehaviorTime;
	SetFocus(Target);
	if (UPDAIWeaponControlComponent* Control = Sentry->GetWeaponControlComponent())
	{
		Control->ActivateAttackAbility(Sentry->GetAttackAbilityClass());
	}
}

void APDSentryController::UpdateAlert(const TArray<AActor*>& EligibleVisible, const float StepSeconds)
{
	if (bCombatRequested || bAlertFinishedSignal) return;
	// 경계 중이라 발견 시간을 기다리지 않는다.
	if (AActor* Found = SelectNearestTarget(EligibleVisible))
	{
		RequestCombat(Found);
		return;
	}
	// 경계 중 새로 들은 소음 쪽을 다시 살핀다.
	if (TargetSensing->HasNoise())
	{
		BeginAlert(TargetSensing->GetNoiseLocation());
		return;
	}
	AlertElapsed += StepSeconds;
	if (AlertElapsed >= AlertSeconds) bAlertFinishedSignal = true;
}

// ---------------------------------------------------------------------------
// 상태 시작

void APDSentryController::BeginIdle()
{
	Behavior = EPDSentryBehavior::Idle;
	ClearTarget();
	TargetSensing->ClearLastSeenInvestigation();
	TargetSensing->ClearNoise();
	DiscoveryCandidate.Reset();
	DiscoverySeconds = 0.0f;
	ScanPauseRemaining = 0.0f;
	if (Sentry.IsValid()) Sentry->SetAlerted(false);
}

void APDSentryController::BeginCombat(AActor* Target)
{
	Behavior = EPDSentryBehavior::Combat;
	TargetSensing->ClearNoise();
	if (Target) SwitchTarget(Target);
	if (Sentry.IsValid()) Sentry->SetAlerted(true);
}

void APDSentryController::BeginAlert(const FVector& Clue)
{
	Behavior = EPDSentryBehavior::Alert;
	StopAttack();
	bTargetVisible = false;
	ClearFocus(EAIFocusPriority::Gameplay);
	TargetSensing->MarkTargetLost();
	TargetSensing->ClearNoise();
	AlertLocation = Clue;
	AlertElapsed = 0.0f;
	AlertSweepTime = 0.0f;
	if (Sentry.IsValid()) Sentry->SetAlerted(true);
}

// ---------------------------------------------------------------------------
// 포탑

void APDSentryController::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APDSentry* Body = Sentry.Get();
	if (!HasAuthority() || !Body || IsBehaviorStopped() || !Body->IsAlive()) return;
	UpdateTurretGoal(DeltaSeconds);
}

void APDSentryController::UpdateTurretGoal(const float DeltaSeconds)
{
	APDSentry* Body = Sentry.Get();
	FVector Eye;
	FRotator EyeRotation;
	Body->GetActorEyesViewPoint(Eye, EyeRotation);
	switch (Behavior)
	{
	case EPDSentryBehavior::Combat:
	{
		// 보이면 사격 능력이 고른 부위를, 가려졌으면 마지막 목격 위치를 겨눈다.
		const AActor* Target = CurrentTarget.Get();
		const FVector Point = Target && bTargetVisible
			? PDAIAim::GetPoint(*Target, Target == ShotAimTarget.Get() ? ShotAimBone : NAME_None)
			: TargetSensing->GetLastSeenLocation();
		Body->SetTurretTargetWorld((Point - Eye).Rotation(), 1.0f);
		break;
	}
	case EPDSentryBehavior::Alert:
	{
		AlertSweepTime += DeltaSeconds;
		FRotator Aim = (AlertLocation - Eye).Rotation();
		Aim.Yaw += FMath::Sin(AlertSweepTime * AlertSweepFrequency * UE_TWO_PI) * AlertSweepYaw;
		Body->SetTurretTargetWorld(Aim, 1.0f);
		break;
	}
	case EPDSentryBehavior::Idle:
		UpdateScan(DeltaSeconds);
		break;
	default:
		break;
	}
}

void APDSentryController::UpdateScan(const float DeltaSeconds)
{
	APDSentry* Body = Sentry.Get();
	if (ScanHalfAngle >= 179.9f && Body->CanTurretTurnFreely())
	{
		// 막힘 없는 포탑의 전방위 훑기. 늘 앞쪽 목표를 줘 한 방향으로 계속 돈다.
		Body->SetTurretTargetLocal(FRotator(ScanPitch, Body->GetTurretLocalRotation().Yaw + 90.0f * ScanSide, 0.0f), ScanSpeedScale);
		return;
	}
	const float HalfArc = Body->CanTurretTurnFreely() ? 180.0f : Body->GetYawArc() * 0.5f;
	Body->SetTurretTargetLocal(FRotator(ScanPitch, FMath::Min(ScanHalfAngle, HalfArc) * ScanSide, 0.0f), ScanSpeedScale);
	if (ScanPauseRemaining > 0.0f)
	{
		ScanPauseRemaining -= DeltaSeconds;
		if (ScanPauseRemaining <= 0.0f) ScanSide = -ScanSide;
		return;
	}
	if (!Body->HasTurretReachedTarget(1.0f)) return;
	if (ScanPauseSeconds <= 0.0f) ScanSide = -ScanSide;
	else ScanPauseRemaining = ScanPauseSeconds;
}

// ---------------------------------------------------------------------------
// 사격

bool APDSentryController::IsFacingCurrentTarget(const float MaxErrorDegrees) const
{
	const AActor* Target = CurrentTarget.Get();
	const APDSentry* Body = Sentry.Get();
	if (!Target || !Body) return false;
	FVector Eye;
	FRotator EyeRotation;
	Body->GetActorEyesViewPoint(Eye, EyeRotation);
	const FVector ToAim = PDAIAim::GetPoint(*Target, NAME_None) - Eye;
	if (ToAim.IsNearlyZero()) return true;
	return FVector::DotProduct(EyeRotation.Vector(), ToAim.GetSafeNormal()) >= FMath::Cos(FMath::DegreesToRadians(MaxErrorDegrees));
}

FRotator APDSentryController::ComputeShotRotation(const FVector& Origin, const FRotator& EyeRotation, const AActor& Target) const
{
	return EyeRotation;
}
