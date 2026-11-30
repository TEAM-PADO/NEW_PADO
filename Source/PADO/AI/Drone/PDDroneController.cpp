#include "PDDroneController.h"

#include "PDDrone.h"
#include "PDDroneMovementComponent.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "StateTree.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDDrone, Log, All);

APDDroneController::APDDroneController()
{
	SearchSweep = CreateDefaultSubobject<UPDAISearchSweepComponent>(TEXT("SearchSweep"));
	SearchSweep->Radius = 600.0f;
	SearchSweep->MinDistance = 300.0f;
	SearchSweep->AcceptanceRadius = 100.0f;
	StateTreeAsset = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/Game/PADO/AI/StateTree/ST_Drone.ST_Drone")));
}

// ---------------------------------------------------------------------------
// 빙의·종료

void APDDroneController::OnPossess(APawn* InPawn)
{
	// 공용 빙의가 첫 상태(순찰)를 시작하기 전에 드론을 알아야 한다.
	Drone = Cast<APDDrone>(InPawn);
	Super::OnPossess(InPawn);
}

void APDDroneController::BeginInitialBehavior()
{
	Behavior = EPDDroneBehavior::Patrol;
	BeginPatrol();
}

void APDDroneController::OnBehaviorStopped()
{
	Behavior = EPDDroneBehavior::Stopped;
	SearchSweep->EndSearch();
	StopPathMove();
	bSteering = false;
	bRecovering = false;
	bHasRecoveryGoal = false;
}

// ---------------------------------------------------------------------------
// StateTree 상태 태스크

bool APDDroneController::EnterStateTreeBehavior(const EPDDroneBehavior State)
{
	if (!HasAuthority() || !Drone.IsValid() || IsBehaviorStopped() || State == EPDDroneBehavior::Stopped) return false;
	const EPDDroneBehavior Previous = Behavior;
	AActor* RequestTarget = bCombatRequested && IsEligibleTarget(CombatRequestTarget.Get()) ? CombatRequestTarget.Get() : nullptr;
	ClearTransitionSignals();
	// 시작 상태 진입(이미 순찰)과 같은 상태 재선택은 시작 동작을 다시 하지 않는다.
	if (State == Previous) return true;
	// 이전 상태의 이동을 정리한다. 다음 상태의 이동 요청보다 먼저라 그 이동을 멈추지 않는다.
	if (Previous == EPDDroneBehavior::Search) SearchSweep->EndSearch();
	if (Previous == EPDDroneBehavior::Patrol && bPatrolMoving) StopPathMove();
	bPatrolMoving = false;

	switch (State)
	{
	case EPDDroneBehavior::Patrol:
		BeginPatrol();
		return true;
	case EPDDroneBehavior::Combat:
		// 요청 표적이 그 사이 무효가 됐어도 교전에 들어간다. 첫 판단이 보이는 표적을 고르거나 표적 상실로 수색을 정한다.
		BeginCombat(RequestTarget);
		return true;
	case EPDDroneBehavior::Search:
		// 교전에서 오면 마지막 목격 위치, 순찰에서 오면 들은 소음 위치다.
		BeginSearch(Previous == EPDDroneBehavior::Combat || !TargetSensing->HasNoise()
			? TargetSensing->GetLastSeenLocation() : TargetSensing->GetNoiseLocation());
		return true;
	default:
		return false;
	}
}

void APDDroneController::TickStateTreeBehavior(const EPDDroneBehavior State, const float DeltaSeconds)
{
	// 판단은 현재 상태의 태스크 하나만 한다.
	if (State != Behavior) return;
	RunDecisionStep(DeltaSeconds);
}

bool APDDroneController::HasTransitionSignal(const EPDDroneTransitionSignal Signal) const
{
	if (!Drone.IsValid() || IsBehaviorStopped()) return false;
	switch (Signal)
	{
	case EPDDroneTransitionSignal::CombatRequested:
		return Behavior != EPDDroneBehavior::Combat && bCombatRequested && IsEligibleTarget(CombatRequestTarget.Get());
	case EPDDroneTransitionSignal::TargetLost:
		return Behavior == EPDDroneBehavior::Combat && bTargetLostSignal;
	case EPDDroneTransitionSignal::InvestigateRequested:
		return Behavior == EPDDroneBehavior::Patrol && bInvestigateSignal;
	case EPDDroneTransitionSignal::SearchFinished:
		return Behavior == EPDDroneBehavior::Search && bSearchFinishedSignal;
	default:
		return false;
	}
}

void APDDroneController::ClearTransitionSignals()
{
	Super::ClearTransitionSignals();
	bInvestigateSignal = false;
	bSearchFinishedSignal = false;
}

// ---------------------------------------------------------------------------
// 판단

void APDDroneController::UpdateBehavior(const TArray<AActor*>& EligibleVisible, const float StepSeconds)
{
	if (!Drone.IsValid()) return;
	UpdateNavigationState();
	switch (Behavior)
	{
	case EPDDroneBehavior::Patrol: UpdatePatrol(EligibleVisible, StepSeconds); break;
	case EPDDroneBehavior::Combat: UpdateCombat(EligibleVisible); break;
	case EPDDroneBehavior::Search: UpdateSearch(EligibleVisible, StepSeconds); break;
	default: break;
	}
}

void APDDroneController::UpdatePatrol(const TArray<AActor*>& EligibleVisible, const float StepSeconds)
{
	if (bCombatRequested || bInvestigateSignal) return;
	// 발견: 발견 거리 안의 가장 가까운 플레이어를 이어서 본 시간을 센다. 다른 사람으로 바뀌면 새로 센다.
	TArray<AActor*> InRange;
	for (AActor* Actor : EligibleVisible)
	{
		if (FVector::DistSquared(Drone->GetActorLocation(), Actor->GetActorLocation()) <= FMath::Square(DetectionRange))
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
	if (TargetSensing->HasNoise())
	{
		bInvestigateSignal = true;
		return;
	}
	if (!bOnNavMesh)
	{
		ContinueRecovery();
		return;
	}

	if (bPatrolMoving)
	{
		if (!bMoveEnded) return;
		bPatrolMoving = false;
		NextPatrolTime = BehaviorTime + FMath::FRandRange(PatrolWaitMinSeconds, FMath::Max(PatrolWaitMinSeconds, PatrolWaitMaxSeconds));
		return;
	}
	if (BehaviorTime < NextPatrolTime) return;
	FVector Goal;
	if (!FindPatrolGoal(Goal))
	{
		NextPatrolTime = BehaviorTime + PatrolRetrySeconds;
		return;
	}
	MoveToGoal(Goal, PatrolAcceptanceRadius);
	if (bMoveEnded)
	{
		// 경로를 만들지 못했거나 이미 도착했다.
		NextPatrolTime = BehaviorTime + PatrolRetrySeconds;
		return;
	}
	bPatrolMoving = true;
}

bool APDDroneController::FindPatrolGoal(FVector& OutGoal)
{
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const AActor* Route = Drone->GetPatrolRoute();
	const USplineComponent* Spline = IsValid(Route) ? Route->FindComponentByClass<USplineComponent>() : nullptr;
	if (Spline && Spline->GetNumberOfSplinePoints() > 0)
	{
		const int32 Count = Spline->GetNumberOfSplinePoints();
		PatrolPointIndex = (PatrolPointIndex + 1) % Count;
		const FVector Point = Spline->GetLocationAtSplinePoint(PatrolPointIndex, ESplineCoordinateSpace::World);
		// 경로 점을 공중에 찍어도 된다. 아래 NavMesh로 내려 경로를 찾는다.
		FNavLocation Projected;
		const float Down = Drone->GetDroneMovement() ? Drone->GetDroneMovement()->HoverHeight + 500.0f : 1000.0f;
		if (NavSys && NavSys->ProjectPointToNavigation(Point - FVector::UpVector * Down * 0.5f, Projected, FVector(100.0f, 100.0f, Down)))
		{
			OutGoal = Projected.Location;
			return true;
		}
		OutGoal = Point;
		return true;
	}
	if (!NavSys) return false;
	const FVector Home = Drone->GetHomeLocation();
	const FVector Feet = Drone->GetNavAgentLocation();
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		FNavLocation Candidate;
		if (!NavSys->GetRandomReachablePointInRadius(Home, PatrolRadius, Candidate)) continue;
		if (FVector::Dist2D(Candidate.Location, Feet) < PatrolMinDistance) continue;
		OutGoal = Candidate.Location;
		return true;
	}
	return false;
}

void APDDroneController::UpdateCombat(const TArray<AActor*>& EligibleVisible)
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
		// 가려진 표적은 유예 동안 마지막 목격 위치 쪽에서 기다린다. 유예가 지나면 보이는 다른 플레이어로 바꾸거나 수색한다.
		const bool bGraceOver = !Target || BehaviorTime - TargetSeenTime >= LostSightGraceSeconds;
		if (bGraceOver)
		{
			if (AActor* Next = SelectNearestTarget(EligibleVisible))
			{
				SwitchTarget(Next);
				Target = Next;
				bTargetVisible = true;
			}
			else
			{
				bTargetLostSignal = true;
				StopAttack();
				bSteering = false;
				return;
			}
		}
	}
	if (bTargetVisible)
	{
		TargetSensing->RememberVisibleTarget(*Target);
		TargetSeenTime = BehaviorTime;
		SetFocus(Target);
		if (UPDAIWeaponControlComponent* Control = Drone->GetWeaponControlComponent())
		{
			Control->ActivateAttackAbility(Drone->GetAttackAbilityClass());
		}
	}

	if (BehaviorTime >= NextOrbitFlipTime)
	{
		OrbitSign = -OrbitSign;
		NextOrbitFlipTime = BehaviorTime + FMath::FRandRange(OrbitFlipMinSeconds, FMath::Max(OrbitFlipMinSeconds, OrbitFlipMaxSeconds));
	}
	const FVector Clue = bTargetVisible ? Target->GetActorLocation() : TargetSensing->GetLastSeenLocation();
	const float Distance = FVector::Dist2D(Drone->GetActorLocation(), Clue);
	if (bTargetVisible && Distance <= CombatPathMoveDistance)
	{
		// 가까이 보이면 직접 비행한다(내비메시 밖도 허용). 진행 중인 경로 이동과 복귀 비행은 멈춘다.
		if (!bSteering) StopPathMove();
		bSteering = true;
		bRecovering = false;
		UpdateSteeringContext();
		return;
	}
	// 멀거나 가려졌으면 경로로 다가간다. 표적이 움직이므로 주기마다 다시 정한다. 내비메시 밖이면 먼저 돌아온다.
	bSteering = false;
	if (!bOnNavMesh)
	{
		ContinueRecovery();
		return;
	}
	if (BehaviorTime < NextCombatRepathTime) return;
	NextCombatRepathTime = BehaviorTime + CombatRepathSeconds;
	MoveToGoal(Clue, PreferredDistanceMax * 0.8f, bTargetVisible ? Target : nullptr);
}

void APDDroneController::UpdateSearch(const TArray<AActor*>& EligibleVisible, const float StepSeconds)
{
	if (bCombatRequested || bSearchFinishedSignal) return;
	// 경계 중이라 발견 시간을 기다리지 않는다.
	if (AActor* Found = SelectNearestTarget(EligibleVisible))
	{
		RequestCombat(Found);
		return;
	}
	// 수색 중 새로 들은 소음 쪽으로 다시 수색한다.
	if (TargetSensing->HasNoise())
	{
		BeginSearch(TargetSensing->GetNoiseLocation());
		return;
	}
	// 내비메시 밖에서는 경로 요청이 바로 실패해 도착으로 잘못 보인다. 돌아온 뒤 단서로 다시 간다.
	if (!bOnNavMesh)
	{
		ContinueRecovery();
		return;
	}
	if (!bSearchApproachDone)
	{
		const bool bArrived = bMoveEnded
			|| FVector::Dist2D(Drone->GetNavAgentLocation(), SearchClue) <= SearchAcceptanceRadius;
		if (!bArrived) return;
		bSearchApproachDone = true;
		SearchSweep->BeginSearch(Drone->GetNavAgentLocation());
	}
	SearchElapsed += StepSeconds;
	if (SearchElapsed >= SearchSeconds)
	{
		bSearchFinishedSignal = true;
		return;
	}
	SearchSweep->UpdateSearch(StepSeconds, true);
}

// ---------------------------------------------------------------------------
// 상태 시작

void APDDroneController::BeginPatrol()
{
	Behavior = EPDDroneBehavior::Patrol;
	ClearTarget();
	TargetSensing->ClearLastSeenInvestigation();
	TargetSensing->ClearNoise();
	DiscoveryCandidate.Reset();
	DiscoverySeconds = 0.0f;
	bSteering = false;
	bPatrolMoving = false;
	NextPatrolTime = BehaviorTime + FMath::FRandRange(PatrolWaitMinSeconds, FMath::Max(PatrolWaitMinSeconds, PatrolWaitMaxSeconds));
	if (Drone.IsValid()) Drone->SetWeaponDeployed(false);
}

void APDDroneController::BeginCombat(AActor* Target)
{
	Behavior = EPDDroneBehavior::Combat;
	StopPathMove();
	TargetSensing->ClearNoise();
	if (Target) SwitchTarget(Target);
	OrbitSign = FMath::RandBool() ? 1.0f : -1.0f;
	NextOrbitFlipTime = BehaviorTime + FMath::FRandRange(OrbitFlipMinSeconds, FMath::Max(OrbitFlipMinSeconds, OrbitFlipMaxSeconds));
	NextCombatRepathTime = 0.0f;
	bSteering = false;
	if (Drone.IsValid()) Drone->SetWeaponDeployed(true);
}

void APDDroneController::BeginSearch(const FVector& Clue)
{
	Behavior = EPDDroneBehavior::Search;
	StopAttack();
	bSteering = false;
	bTargetVisible = false;
	ClearFocus(EAIFocusPriority::Gameplay);
	TargetSensing->MarkTargetLost();
	TargetSensing->ClearNoise();
	SearchSweep->EndSearch();
	SearchClue = Clue;
	bSearchApproachDone = false;
	SearchElapsed = 0.0f;
	MoveToGoal(SearchClue, SearchAcceptanceRadius);
}

// ---------------------------------------------------------------------------
// 교전 비행

void APDDroneController::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APDDrone* Body = Drone.Get();
	if (!HasAuthority() || !Body || IsBehaviorStopped() || !Body->IsAlive()) return;
	if (bRecovering && bHasRecoveryGoal)
	{
		// 돌아갈 자리로 곧장 난다. 앞을 막는 벽은 교전 비행과 같은 회피 방향을 더한다. 높이는 이동 컴포넌트가 맞춘다.
		FVector ToGoal = RecoveryGoal - Body->GetActorLocation();
		ToGoal.Z = 0.0;
		const FVector Direction = (ToGoal.GetSafeNormal() + AvoidanceVector * AvoidanceWeight).GetClampedToMaxSize(1.0);
		if (!Direction.IsNearlyZero()) Body->AddMovementInput(Direction, RecoveryMoveInputScale);
		return;
	}
	if (Behavior != EPDDroneBehavior::Combat || !bSteering) return;
	const AActor* Target = CurrentTarget.Get();
	FPDDroneSteeringInput Input;
	Input.DroneLocation = Body->GetActorLocation();
	Input.TargetLocation = bTargetVisible && Target ? Target->GetActorLocation() : TargetSensing->GetLastSeenLocation();
	Input.MinDistance = PreferredDistanceMin;
	Input.MaxDistance = FMath::Max(PreferredDistanceMin, PreferredDistanceMax);
	Input.OrbitSign = OrbitSign;
	Input.RadialWeight = RadialWeight;
	Input.OrbitWeight = OrbitWeight;
	Input.Separation = SeparationVector;
	Input.SeparationWeight = SeparationWeight;
	Input.Avoidance = AvoidanceVector;
	Input.AvoidanceWeight = AvoidanceWeight;
	const FVector Direction = ComputeCombatSteering(Input);
	if (!Direction.IsNearlyZero()) Body->AddMovementInput(Direction, CombatMoveInputScale);
}

FVector APDDroneController::ComputeCombatSteering(const FPDDroneSteeringInput& Input)
{
	FVector Away = Input.DroneLocation - Input.TargetLocation;
	Away.Z = 0.0;
	const float Distance = static_cast<float>(Away.Size());
	Away = Distance > UE_KINDA_SMALL_NUMBER ? Away / Distance : FVector::ForwardVector;
	// 범위 밖이면 범위의 1/4만큼 벗어났을 때 최대로 다가가거나 물러난다.
	float Radial = 0.0f;
	if (Distance < Input.MinDistance)
		Radial = FMath::Clamp((Input.MinDistance - Distance) / FMath::Max(Input.MinDistance * 0.25f, 1.0f), 0.0f, 1.0f);
	else if (Distance > Input.MaxDistance)
		Radial = -FMath::Clamp((Distance - Input.MaxDistance) / FMath::Max(Input.MaxDistance * 0.25f, 1.0f), 0.0f, 1.0f);
	const FVector Tangent = FVector::CrossProduct(FVector::UpVector, Away) * Input.OrbitSign;
	FVector Move = Away * Radial * Input.RadialWeight + Tangent * Input.OrbitWeight
		+ Input.Separation * Input.SeparationWeight + Input.Avoidance * Input.AvoidanceWeight;
	Move.Z = 0.0;
	return Move.GetClampedToMaxSize(1.0);
}

void APDDroneController::UpdateSteeringContext()
{
	APDDrone* Body = Drone.Get();
	UWorld* World = GetWorld();
	if (!Body || !World) return;
	const FVector Location = Body->GetActorLocation();

	// 드론끼리 겹치지 않게 가까운 드론에서 멀어진다. 가까울수록 세다.
	SeparationVector = FVector::ZeroVector;
	if (SeparationRadius > 0.0f)
	{
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDDroneSeparation), false, Body);
		World->OverlapMultiByObjectType(Overlaps, Location, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
			FCollisionShape::MakeSphere(SeparationRadius), Params);
		TSet<const AActor*> Counted;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			const APDDrone* Other = Cast<APDDrone>(Overlap.GetActor());
			if (!Other || Other == Body || !Other->IsAlive() || Counted.Contains(Other)) continue;
			Counted.Add(Other);
			FVector Away = Location - Other->GetActorLocation();
			Away.Z = 0.0;
			const float Distance = static_cast<float>(Away.Size());
			if (Distance >= SeparationRadius) continue;
			const FVector Direction = Distance > UE_KINDA_SMALL_NUMBER ? Away / Distance : FVector::RightVector;
			SeparationVector += Direction * (1.0f - Distance / SeparationRadius);
		}
		SeparationVector = SeparationVector.GetClampedToMaxSize(1.0);
	}

	// 지금 속도로 곧 닿을 벽이 있으면 벽에서 멀어진다. 선회하던 쪽이 막히면 반대로 돈다.
	AvoidanceVector = FVector::ZeroVector;
	FVector Velocity = Body->GetVelocity();
	Velocity.Z = 0.0;
	const float Speed = static_cast<float>(Velocity.Size());
	if (AvoidancePredictionSeconds > 0.0f && Speed > 10.0f)
	{
		const float Radius = Body->GetCapsuleComponent() ? Body->GetCapsuleComponent()->GetScaledCapsuleRadius() : 40.0f;
		const float Length = FMath::Max(Speed * AvoidancePredictionSeconds, Radius * 2.0f);
		const FVector Direction = Velocity / Speed;
		FCollisionObjectQueryParams Objects;
		Objects.AddObjectTypesToQuery(ECC_WorldStatic);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDDroneAvoidance), false, Body);
		TArray<AActor*> Attached;
		Body->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
		FHitResult Hit;
		if (World->SweepSingleByObjectType(Hit, Location, Location + Direction * Length, FQuat::Identity, Objects,
			FCollisionShape::MakeSphere(Radius), Params))
		{
			FVector Normal = Hit.ImpactNormal;
			Normal.Z = 0.0;
			AvoidanceVector = Normal.GetSafeNormal() * (1.0f - Hit.Time);
			const AActor* Target = CurrentTarget.Get();
			if (Target)
			{
				FVector Away = Location - Target->GetActorLocation();
				Away.Z = 0.0;
				const FVector Tangent = FVector::CrossProduct(FVector::UpVector, Away.GetSafeNormal()) * OrbitSign;
				if (FVector::DotProduct(Tangent, Direction) > 0.5f)
				{
					OrbitSign = -OrbitSign;
					NextOrbitFlipTime = BehaviorTime + FMath::FRandRange(OrbitFlipMinSeconds, FMath::Max(OrbitFlipMinSeconds, OrbitFlipMaxSeconds));
				}
			}
		}
	}
}

// ---------------------------------------------------------------------------
// 복귀 비행

bool APDDroneController::ProjectToNavigation(const FVector& Point, const FVector& Extent, FVector& OutLocation,
	bool& bOutNavigationAvailable) const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (NavProjectionForTests)
	{
		bOutNavigationAvailable = true;
		return NavProjectionForTests(Point, Extent, OutLocation);
	}
#endif
	bOutNavigationAvailable = false;
	const APDDrone* Body = Drone.Get();
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const ANavigationData* NavData = NavSys && Body ? NavSys->GetNavDataForProps(Body->GetNavAgentPropertiesRef()) : nullptr;
	if (!NavData) return false;
	bOutNavigationAvailable = true;
	FNavLocation Projected;
	if (!NavSys->ProjectPointToNavigation(Point, Projected, Extent, NavData)) return false;
	OutLocation = Projected.Location;
	return true;
}

void APDDroneController::UpdateNavigationState()
{
	FVector Projected;
	bool bNavigationAvailable = false;
	if (ProjectToNavigation(Drone->GetNavAgentLocation(), INVALID_NAVEXTENT, Projected, bNavigationAvailable))
	{
		LastNavigableLocation = Projected;
		bHasLastNavigable = true;
		bOnNavMesh = true;
		if (bRecovering) EndRecovery();
		return;
	}
	// 내비메시가 없는 레벨에서는 돌아갈 곳도 없다. 기존처럼 경로 요청만 실패한다.
	bOnNavMesh = !bNavigationAvailable;
}

bool APDDroneController::ChooseRecoveryGoal()
{
	bHasRecoveryGoal = false;
	if (bHasLastNavigable)
	{
		RecoveryGoal = LastNavigableLocation;
		bHasRecoveryGoal = true;
		return true;
	}
	FVector Nearest;
	bool bNavigationAvailable = false;
	if (ProjectToNavigation(Drone->GetNavAgentLocation(), FVector(RecoverySearchExtent), Nearest, bNavigationAvailable))
	{
		RecoveryGoal = Nearest;
		bHasRecoveryGoal = true;
		return true;
	}
	if (!bRecoveryGoalMissingLogged)
	{
		bRecoveryGoalMissingLogged = true;
		UE_LOG(LogPDDrone, Warning, TEXT("%s: Off the navmesh and no navmesh within %.0f cm. The drone holds its place."),
			*GetNameSafe(Drone.Get()), RecoverySearchExtent);
	}
	return false;
}

void APDDroneController::ContinueRecovery()
{
	if (!bRecovering)
	{
		bRecovering = true;
		bSteering = false;
		bPatrolMoving = false;
		StopPathMove();
		ChooseRecoveryGoal();
	}
	else if (!bHasRecoveryGoal || FVector::Dist2D(Drone->GetActorLocation(), RecoveryGoal) <= RecoveryAcceptanceRadius)
	{
		// 기억한 자리에 와도 아래가 내비메시가 아니면(위에 지붕·차 등) 그 기억은 버리고 가장 가까운 내비메시를 찾는다.
		if (bHasRecoveryGoal) bHasLastNavigable = false;
		ChooseRecoveryGoal();
	}
	UpdateSteeringContext();
}

void APDDroneController::EndRecovery()
{
	bRecovering = false;
	bHasRecoveryGoal = false;
	bRecoveryGoalMissingLogged = false;
	switch (Behavior)
	{
	case EPDDroneBehavior::Patrol:
		bPatrolMoving = false;
		NextPatrolTime = BehaviorTime;
		break;
	case EPDDroneBehavior::Search:
		if (!bSearchApproachDone) MoveToGoal(SearchClue, SearchAcceptanceRadius);
		break;
	case EPDDroneBehavior::Combat:
		NextCombatRepathTime = 0.0f;
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------------------
// 경로 이동

void APDDroneController::MoveToGoal(const FVector& Goal, const float AcceptanceRadius, AActor* GoalActor)
{
	MoveGoalActor = GoalActor;
	// 새 요청이 이전 요청을 중단시키며 보내는 완료 알림이 새 요청의 상태를 덮지 않게 먼저 비운다.
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	bMoveEnded = false;
	const EPathFollowingRequestResult::Type Result = GoalActor
		? MoveToActor(GoalActor, AcceptanceRadius)
		: MoveToLocation(Goal, AcceptanceRadius, false, true, true, true, TSubclassOf<UNavigationQueryFilter>(), true);
	if (Result == EPathFollowingRequestResult::RequestSuccessful)
	{
		ActiveMoveRequestID = GetCurrentMoveRequestID();
		return;
	}
	// 경로를 만들 수 없거나 이미 도착했으면 요청 즉시 끝난 것으로 본다.
	bMoveEnded = true;
}

void APDDroneController::StopPathMove()
{
	if (ActiveMoveRequestID.IsValid()) StopMovement();
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	MoveGoalActor.Reset();
	bMoveEnded = true;
}

void APDDroneController::OnMoveCompleted(const FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	// 새 요청으로 교체된 이전 이동과 수색 컴포넌트의 이동 종료는 무시한다.
	if (!RequestID.IsEquivalent(ActiveMoveRequestID)) return;
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	MoveGoalActor.Reset();
	bMoveEnded = true;
}
