#include "PDAIStateTreeTasks.h"
#include "PDRangedEnemyController.h"
#include "PDRangedEnemy.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeAsyncExecutionContext.h"
#include "Components/SplineComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"

EStateTreeRunStatus FPDAIObserveTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.bHasVisibleTarget = Data.Controller->HasVisibleTarget();
	Data.bHasNoise = Data.Controller->HasNoiseToInvestigate();
	Data.NoiseLocation = Data.Controller->GetInvestigateLocation();
	Data.bHasLastSeenLocation = Data.Controller->HasLastSeenLocationToInvestigate();
	Data.LastSeenLocation = Data.Controller->GetLastSeenLocation();
	Data.bHasHitDirection = Data.Controller->HasHitDirectionToInvestigate();
	Data.HitDirectionLocation = Data.Controller->GetHitDirectionLocation();
	Data.bHitCoverSearchPending = Data.Controller->IsHitCoverSearchPending();
	Data.bHasHitCover = Data.Controller->HasSelectedHitCover();
	Data.bHitCoverSearchFailed = Data.Controller->HasHitCoverSearchFailed();
	Data.ListenerHandle = Data.Controller->OnDecisionChanged.AddLambda([WeakContext = Context.MakeWeakExecutionContext()]()
	{
		const FStateTreeStrongExecutionContext StrongContext = WeakContext.MakeStrongExecutionContext();
		if (FInstanceDataType* Current = StrongContext.GetInstanceDataPtr<FInstanceDataType>())
		{
			Current->bHasVisibleTarget = Current->Controller->HasVisibleTarget();
			Current->bHasNoise = Current->Controller->HasNoiseToInvestigate();
			Current->NoiseLocation = Current->Controller->GetInvestigateLocation();
			Current->bHasLastSeenLocation = Current->Controller->HasLastSeenLocationToInvestigate();
			Current->LastSeenLocation = Current->Controller->GetLastSeenLocation();
			Current->bHasHitDirection = Current->Controller->HasHitDirectionToInvestigate();
			Current->HitDirectionLocation = Current->Controller->GetHitDirectionLocation();
			Current->bHitCoverSearchPending = Current->Controller->IsHitCoverSearchPending();
			Current->bHasHitCover = Current->Controller->HasSelectedHitCover();
			Current->bHitCoverSearchFailed = Current->Controller->HasHitCoverSearchFailed();
			StrongContext.BroadcastDelegate(Current->OnDecisionChanged);
		}
	});
	return EStateTreeRunStatus::Running;
}

void FPDAIObserveTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->OnDecisionChanged.Remove(Data.ListenerHandle);
}

EStateTreeRunStatus FPDAIPatrolTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy) || !Data.Controller->HasAuthority() || Data.Controller->GetPawn() != Data.Enemy.Get())
	{
		return EStateTreeRunStatus::Failed;
	}
	// 순찰로 돌아왔으면 교전이 완전히 끝났다. 다음 발견에서 경고사격을 다시 허용한다.
	Data.Enemy->EndEngagement();

	AActor* Route = Data.Enemy->GetPatrolRoute();
	Data.bWandering = !IsValid(Route);
	if (Data.bWandering)
	{
		// 경로가 없는 적은 배치 위치 주변에서 쉬고 이동하기를 반복한다.
		Data.Controller->StopMovement();
		StartWanderWait(Data);
		return EStateTreeRunStatus::Running;
	}

	USplineComponent* Spline = IsValid(Route) ? Route->FindComponentByClass<USplineComponent>() : nullptr;
	if (!IsValid(Spline) || Spline->GetNumberOfSplinePoints() < 2)
	{
		return EStateTreeRunStatus::Failed;
	}

	Data.PatrolSpline = Spline;
	Data.Direction = 1;
	Data.ConsecutiveMoveFailures = 0;
	Data.RemainingWaitSeconds = 0.0f;
	Data.bWaitingAtEndpoint = false;
	Data.PointIndex = 0;
	float NearestDistanceSquared = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < Spline->GetNumberOfSplinePoints(); ++Index)
	{
		const float DistanceSquared = FVector::DistSquared2D(Data.Enemy->GetActorLocation(), Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World));
		if (DistanceSquared < NearestDistanceSquared)
		{
			NearestDistanceSquared = DistanceSquared;
			Data.PointIndex = Index;
		}
	}

	if (NearestDistanceSquared <= FMath::Square(FMath::Max(Data.AcceptanceRadius, 1.0f)))
	{
		AdvancePoint(Data, Spline->GetNumberOfSplinePoints());
	}
	return RequestMove(Data);
}

EStateTreeRunStatus FPDAIPatrolTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy) || Data.Controller->GetPawn() != Data.Enemy.Get())
	{
		return EStateTreeRunStatus::Failed;
	}
	if (Data.bWandering)
	{
		if (Data.bWaitingToWander)
		{
			Data.WanderWaitRemaining -= DeltaTime;
			if (Data.WanderWaitRemaining <= 0.0f)
			{
				return RequestWanderMove(Data);
			}
			return EStateTreeRunStatus::Running;
		}
		if (FVector::DistSquared(Data.Enemy->GetActorLocation(), Data.GoalLocation)
			<= FMath::Square(FMath::Max(Data.AcceptanceRadius, 1.0f))
			|| Data.Controller->GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			Data.Controller->StopMovement();
			StartWanderWait(Data);
		}
		return EStateTreeRunStatus::Running;
	}
	if (!Data.PatrolSpline.IsValid())
	{
		return EStateTreeRunStatus::Failed;
	}

	const int32 PointCount = Data.PatrolSpline->GetNumberOfSplinePoints();
	if (PointCount < 2)
	{
		return EStateTreeRunStatus::Failed;
	}
	if (Data.bWaitingAtEndpoint)
	{
		Data.RemainingWaitSeconds -= DeltaTime;
		if (Data.RemainingWaitSeconds > 0.0f)
		{
			return EStateTreeRunStatus::Running;
		}
		Data.bWaitingAtEndpoint = false;
		AdvancePoint(Data, PointCount);
		return RequestMove(Data);
	}

	// 스플라인 점과 캐릭터 캡슐 중심의 높이가 달라도 NavMesh 이동의 도착을 인정한다.
	const float DistanceSquared = FVector::DistSquared2D(Data.Enemy->GetActorLocation(), Data.GoalLocation);
	if (DistanceSquared <= FMath::Square(FMath::Max(Data.AcceptanceRadius, 1.0f)))
	{
		Data.ConsecutiveMoveFailures = 0;
		if ((Data.PointIndex == 0 || Data.PointIndex == PointCount - 1) && Data.EndpointWaitSeconds > 0.0f)
		{
			Data.Controller->StopMovement();
			Data.Controller->BeginInvestigationScan();
			Data.RemainingWaitSeconds = Data.EndpointWaitSeconds;
			Data.bWaitingAtEndpoint = true;
			return EStateTreeRunStatus::Running;
		}
	}
	else if (Data.Controller->GetMoveStatus() != EPathFollowingStatus::Idle)
	{
		return EStateTreeRunStatus::Running;
	}
	else if (++Data.ConsecutiveMoveFailures >= PointCount)
	{
		return EStateTreeRunStatus::Failed;
	}

	AdvancePoint(Data, PointCount);
	return RequestMove(Data);
}

void FPDAIPatrolTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller) && Data.Controller->GetPawn() == Data.Enemy.Get())
	{
		Data.Controller->EndInvestigationScan();
		Data.Controller->StopMovement();
	}
	Data.PatrolSpline.Reset();
	Data.bWandering = false;
}

void FPDAIPatrolTask::AdvancePoint(FInstanceDataType& Data, const int32 PointCount)
{
	if (Data.PatrolSpline->IsClosedLoop())
	{
		Data.PointIndex = (Data.PointIndex + 1) % PointCount;
		return;
	}
	if (Data.PointIndex + Data.Direction >= PointCount || Data.PointIndex + Data.Direction < 0)
	{
		Data.Direction *= -1;
	}
	Data.PointIndex += Data.Direction;
}

EStateTreeRunStatus FPDAIPatrolTask::RequestMove(FInstanceDataType& Data)
{
	USplineComponent* Spline = Data.PatrolSpline.Get();
	if (!IsValid(Spline) || !IsValid(Data.Controller) || Spline->GetNumberOfSplinePoints() < 2)
	{
		return EStateTreeRunStatus::Failed;
	}
	Data.Controller->EndInvestigationScan();

	const int32 PointCount = Spline->GetNumberOfSplinePoints();
	for (int32 Attempt = 0; Attempt < PointCount; ++Attempt)
	{
		Data.GoalLocation = Spline->GetLocationAtSplinePoint(Data.PointIndex, ESplineCoordinateSpace::World);
		const EPathFollowingRequestResult::Type Result = Data.Controller->MoveToLocation(
			Data.GoalLocation, FMath::Max(Data.AcceptanceRadius, 1.0f), false, true, false, true, {}, false);
		if (Result == EPathFollowingRequestResult::RequestSuccessful || Result == EPathFollowingRequestResult::AlreadyAtGoal)
		{
			return EStateTreeRunStatus::Running;
		}
		AdvancePoint(Data, PointCount);
	}
	return EStateTreeRunStatus::Failed;
}

void FPDAIPatrolTask::StartWanderWait(FInstanceDataType& Data)
{
	Data.bWaitingToWander = true;
	Data.WanderWaitRemaining = FMath::FRandRange(
		FMath::Max(0.0f, Data.MinWanderWaitSeconds),
		FMath::Max(Data.MinWanderWaitSeconds, Data.MaxWanderWaitSeconds));
	if (Data.WanderWaitRemaining > 0.0f) Data.Controller->BeginInvestigationScan();
}

EStateTreeRunStatus FPDAIPatrolTask::RequestWanderMove(FInstanceDataType& Data)
{
	Data.Controller->EndInvestigationScan();
	Data.bWaitingToWander = false;
	const UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(Data.Enemy->GetWorld());
	if (NavigationSystem)
	{
		const float Radius = FMath::Max(Data.WanderRadius, 100.0f);
		const float MinimumDistance = FMath::Min(
			FMath::Max(Data.MinWanderDistance, Data.AcceptanceRadius * 2.0f), Radius * 0.75f);
		for (int32 Attempt = 0; Attempt < 6; ++Attempt)
		{
			FNavLocation Candidate;
			if (!NavigationSystem->GetRandomReachablePointInRadius(Data.Enemy->GetPatrolOrigin(), Radius, Candidate)
				|| FVector::DistSquared2D(Data.Enemy->GetActorLocation(), Candidate.Location) < FMath::Square(MinimumDistance))
			{
				continue;
			}
			const EPathFollowingRequestResult::Type Result = Data.Controller->MoveToLocation(
				Candidate.Location, FMath::Max(Data.AcceptanceRadius, 1.0f), false, true, false, true, {}, false);
			if (Result == EPathFollowingRequestResult::RequestSuccessful)
			{
				Data.GoalLocation = Candidate.Location;
				return EStateTreeRunStatus::Running;
			}
		}
	}
	// NavMesh가 없거나 목적지 이동에 실패해도 매 프레임 재시도하지 않는다.
	StartWanderWait(Data);
	Data.WanderWaitRemaining = FMath::Max(Data.WanderWaitRemaining, 2.0f);
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDAIAttackTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy)) return EStateTreeRunStatus::Failed;
	if (!Data.Enemy->StartAttack(Data.Controller->GetCurrentTarget())) return EStateTreeRunStatus::Failed;
	Data.Controller->BeginCombatFocus();
	return EStateTreeRunStatus::Running;
}

void FPDAIAttackTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->EndCombatFocus();
	if (IsValid(Data.Enemy)) Data.Enemy->StopAttack();
}

bool FPDAIHasCoverPointCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const APDRangedEnemyController* Controller = IsValid(Data.Enemy)
		? Cast<APDRangedEnemyController>(Data.Enemy->GetController()) : nullptr;
	return IsValid(Controller) && Controller->HasSelectedCover();
}

bool FPDAICoverSearchPendingCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const APDRangedEnemyController* Controller = IsValid(Data.Enemy)
		? Cast<APDRangedEnemyController>(Data.Enemy->GetController()) : nullptr;
	return IsValid(Controller) && Controller->GetCoverSearchStatus() == EPDAICoverSearchStatus::Searching;
}

bool FPDAICoverSearchFailedCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const APDRangedEnemyController* Controller = IsValid(Data.Enemy)
		? Cast<APDRangedEnemyController>(Data.Enemy->GetController()) : nullptr;
	return IsValid(Controller) && Controller->GetCoverSearchStatus() == EPDAICoverSearchStatus::Failed;
}

EStateTreeRunStatus FPDAICoverCycleTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.bStarted = false;
	APDRangedEnemyController* Controller = IsValid(Data.Enemy)
		? Cast<APDRangedEnemyController>(Data.Enemy->GetController()) : nullptr;
	if (!IsValid(Controller) || !Controller->HasSelectedCover() || !Data.Enemy->HasAuthority()) return EStateTreeRunStatus::Failed;
	Data.CoverRevision = Controller->BeginCoverCycle();
	Data.CoverController = Controller;
	Data.bStarted = true;
	Data.HideLocation = Controller->GetCoverHideLocation();
	Data.FireLocation = Controller->GetCoverFireLocation();
	Data.HidePosture = Controller->GetSelectedCover().HidePosture;
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDAICoverCycleTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const APDRangedEnemyController* Controller = Data.CoverController.Get();
	return Data.bStarted && IsValid(Data.Enemy) && Controller && Controller->GetPawn() == Data.Enemy.Get()
		&& Data.Enemy->IsAlive() && Controller->IsCoverCycleCurrent(Data.CoverRevision)
		? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

void FPDAICoverCycleTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	// 하위 상태가 먼저 나간 뒤 불린다. 제자리 교전으로 돌아가면 사격 능력이 준비부터 다시 한다.
	if (!Data.bStarted) return;
	Data.bStarted = false;
	APDRangedEnemyController* Controller = Data.CoverController.Get();
	if (IsValid(Data.Enemy) && Controller && Controller->GetPawn() == Data.Enemy.Get())
	{
		Controller->FinishCoverCycle(Data.CoverRevision);
		Data.Enemy->RequestCoverPosture(EPDAICoverPosture::Standing);
		Data.Enemy->SetCoverHold(false);
		Data.Enemy->SetCoverFallbackActive(true);
	}
}

EStateTreeRunStatus FPDAICoverPostureTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.ElapsedSeconds = 0.0f;
	if (!IsValid(Data.Enemy) || !Data.Enemy->HasAuthority() || !Data.Enemy->IsAlive()) return EStateTreeRunStatus::Failed;
	Data.Enemy->SetCoverHold(true);
	Data.Enemy->RequestCoverPosture(Data.Posture);
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDAICoverPostureTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Enemy) || !Data.Enemy->IsAlive()) return EStateTreeRunStatus::Failed;
	if (Data.Enemy->HasCoverPosture(Data.Posture)) return EStateTreeRunStatus::Succeeded;
	Data.ElapsedSeconds += DeltaTime;
	return Data.ElapsedSeconds >= FMath::Max(0.1f, Data.TimeoutSeconds)
		? EStateTreeRunStatus::Failed : EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDAICoverRunSpeedTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.SavedMovement.Reset();
	if (!IsValid(Data.Enemy) || !Data.Enemy->HasAuthority()) return EStateTreeRunStatus::Failed;
	UCharacterMovementComponent* Movement = Data.Enemy->GetCharacterMovement();
	if (!IsValid(Movement)) return EStateTreeRunStatus::Failed;
	Data.PreviousMaxWalkSpeed = Movement->MaxWalkSpeed / Data.Enemy->GetMoveSpeedScale();
	Data.SavedMovement = Movement;
	const APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Data.Enemy->GetController());
	const float Speed = Controller ? FMath::Min(FMath::Max(1.0f, Data.RunSpeed), Controller->GetCoverMoveSpeed()) : 500.0f;
	Movement->MaxWalkSpeed = Speed * Data.Enemy->GetMoveSpeedScale();
	return EStateTreeRunStatus::Running;
}

void FPDAICoverRunSpeedTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (UCharacterMovementComponent* Movement = Data.SavedMovement.Get())
	{
		const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(Movement->GetOwner());
		Movement->MaxWalkSpeed = Data.PreviousMaxWalkSpeed * (Enemy ? Enemy->GetMoveSpeedScale() : 1.0f);
	}
	Data.SavedMovement.Reset();
}

static UPDWeaponMagazineComponent* GetEnemyMagazine(const APDRangedEnemy* Enemy);

EStateTreeRunStatus FPDAICoverFireTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Enemy)) return EStateTreeRunStatus::Failed;
	// InPlace에서 이미 첫 연발을 마친 뒤 자동 탐색이 끝났다면 중복 사격을 건너뛴다.
	if (Data.Enemy->HasCompletedOpeningBurst() && !Data.Enemy->IsCoverHoldActive())
	{
		Data.Enemy->SetCoverHold(true);
		return EStateTreeRunStatus::Succeeded;
	}
	// 빈 탄창으로 시작한 경우 사격 구간을 건너뛰고 숨는 위치로 이동한다.
	const UPDWeaponMagazineComponent* Magazine = GetEnemyMagazine(Data.Enemy);
	if (IsValid(Magazine) && Magazine->GetCurrentMagazineAmmo() <= 0)
	{
		Data.Enemy->SetCoverHold(true);
		return EStateTreeRunStatus::Succeeded;
	}
	Data.bHoldReleased = false;
	Data.ReadyWaitSeconds = 0.0f;
	Data.ReadyCheckRemainingSeconds = 0.0f;
	Data.bHasReadyCheck = false;
	Data.bCachedCanFire = false;
	Data.ReadyCheckTarget.Reset();
	Data.Enemy->SetCoverHold(true);
	Data.Enemy->RequestCoverPosture(EPDAICoverPosture::Standing);
	Data.BurstEndedHandle = Data.Enemy->OnBurstEnded.AddLambda([WeakContext = Context.MakeWeakExecutionContext()]()
	{
		WeakContext.FinishTask(EStateTreeFinishTaskType::Succeeded);
	});
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDAICoverFireTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Enemy) || !Data.Enemy->IsAlive()) return EStateTreeRunStatus::Failed;
	// 준비 중 무기 교체 등으로 탄창이 비어도 여기서 사격 구간을 끝내 숨으러 간다.
	const UPDWeaponMagazineComponent* Magazine = GetEnemyMagazine(Data.Enemy);
	if (IsValid(Magazine) && Magazine->GetCurrentMagazineAmmo() <= 0)
	{
		Data.Enemy->SetCoverHold(true);
		return EStateTreeRunStatus::Succeeded;
	}
	APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Data.Enemy->GetController());
	const bool bSettled = Data.Enemy->HasCoverPosture(EPDAICoverPosture::Standing)
		&& Data.Enemy->GetVelocity().SizeSquared2D() <= FMath::Square(Data.StoppedSpeed);
	const bool bCanCheck = Controller && bSettled && !Controller->IsMovingToFirePosition();
	Data.ReadyCheckRemainingSeconds = FMath::Max(0.0f, Data.ReadyCheckRemainingSeconds - FMath::Max(0.0f, DeltaTime));
	if (!bCanCheck)
	{
		// 이동·자세 변경은 매 프레임 반영하고, 정지 후에는 이전 성공 결과 대신 즉시 다시 검사한다.
		Data.bHasReadyCheck = false;
		Data.bCachedCanFire = false;
		Data.ReadyCheckRemainingSeconds = 0.0f;
		Data.ReadyCheckTarget.Reset();
	}
	else if (!Data.bHasReadyCheck || Data.ReadyCheckRemainingSeconds <= 0.0f
		|| Data.ReadyCheckTarget.Get() != Controller->GetCurrentTarget())
	{
		Data.bCachedCanFire = Controller->CanFireFromCurrentPosition();
		Data.bHasReadyCheck = true;
		Data.ReadyCheckTarget = Controller->GetCurrentTarget();
		Data.ReadyCheckRemainingSeconds = FMath::Max(0.02f, Data.ReadyCheckIntervalSeconds);
	}
	const bool bReady = bCanCheck && Data.bCachedCanFire;
	if (!bReady)
	{
		Data.Enemy->SetCoverHold(true);
		Data.bHoldReleased = false;
		if (Controller && bSettled && !Controller->IsMovingToFirePosition())
		{
			Controller->TryMoveToFirePosition();
		}
		Data.ReadyWaitSeconds += DeltaTime;
		return Data.ReadyWaitSeconds >= FMath::Max(0.1f, Data.ReadyTimeoutSeconds)
			? EStateTreeRunStatus::Failed : EStateTreeRunStatus::Running;
	}
	Data.ReadyWaitSeconds = 0.0f;
	if (!Data.bHoldReleased)
	{
		Data.bHoldReleased = true;
		Data.Enemy->SetCoverHold(false);
	}
	return EStateTreeRunStatus::Running;
}

void FPDAICoverFireTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Enemy)) return;
	if (auto* Controller = Cast<APDRangedEnemyController>(Data.Enemy->GetController()))
	{
		Controller->StopFirePositionMove();
	}
	Data.Enemy->OnBurstEnded.Remove(Data.BurstEndedHandle);
	Data.BurstEndedHandle.Reset();
	// 연발이 끝나 숨으러 가는 동안 쏘지 않는다. 엄폐 주기를 벗어나는 경우는 부모 태스크가 다시 푼다.
	Data.Enemy->SetCoverHold(true);
}

static UPDWeaponMagazineComponent* GetEnemyMagazine(const APDRangedEnemy* Enemy)
{
	const UPDHeldItemComponent* HeldItems = IsValid(Enemy) ? Enemy->GetHeldItemComponent() : nullptr;
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	return IsValid(Item) ? Item->GetMagazineComponent() : nullptr;
}

bool FPDAIEmptyMagazineCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UPDWeaponMagazineComponent* Magazine = GetEnemyMagazine(Data.Enemy);
	return IsValid(Magazine) && Magazine->GetCurrentMagazineAmmo() <= 0;
}

EStateTreeRunStatus FPDAICoverReloadTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Enemy) || !Data.Enemy->HasAuthority() || !Data.Enemy->IsCoverHoldActive()) return EStateTreeRunStatus::Failed;
	if (!IsValid(GetEnemyMagazine(Data.Enemy))) return EStateTreeRunStatus::Failed;
	Data.Enemy->RequestCoverReload();
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDAICoverReloadTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Enemy) || !Data.Enemy->IsAlive() || !Data.Enemy->IsCoverHoldActive()) return EStateTreeRunStatus::Failed;
	const UPDWeaponMagazineComponent* Magazine = GetEnemyMagazine(Data.Enemy);
	if (!IsValid(Magazine)) return EStateTreeRunStatus::Failed;
	return Magazine->GetCurrentMagazineAmmo() > 0 && !Magazine->IsReloading()
		? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDAIClearNoiseTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.Controller->ClearInvestigateNoise();
	return EStateTreeRunStatus::Succeeded;
}

bool FPDAINewInvestigationNoiseCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	return IsValid(Data.Controller) && Data.Controller->HasNewInvestigationNoise();
}

EStateTreeRunStatus FPDAIClearLastSeenTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.Controller->ClearLastSeenInvestigation();
	return EStateTreeRunStatus::Succeeded;
}

EStateTreeRunStatus FPDAISearchAroundClueTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.bStarted = false;
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy) || !Data.Controller->HasAuthority() ||
		Data.Controller->GetPawn() != Data.Enemy.Get() || !Data.Enemy->IsAlive()) return EStateTreeRunStatus::Failed;
	// 중심은 단서 접근을 마친 발밑이다. 수색 중 도착한 지점으로 옮기지 않는다.
	Data.Controller->BeginSearchSweep(Data.Enemy->GetNavAgentLocation());
	Data.bStarted = true;
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDAISearchAroundClueTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	// 수색 시간은 같은 상태의 Delay가 센다. 이 태스크는 이동만 맡고 실패해도 상태를 끝내지 않는다.
	if (Data.bStarted && IsValid(Data.Controller) && Data.Controller->GetPawn() == Data.Enemy.Get())
	{
		Data.Controller->UpdateSearchSweep(DeltaTime);
	}
	return EStateTreeRunStatus::Running;
}

void FPDAISearchAroundClueTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (Data.bStarted && IsValid(Data.Controller)) Data.Controller->EndSearchSweep();
	Data.bStarted = false;
}

void FPDAIHitCoverTask::ContinueApproach(FInstanceDataType& Data)
{
	Data.Controller->EndSearchSweep();
	Data.Controller->EndInvestigationScan();
	Data.Controller->ClearFocus(EAIFocusPriority::Gameplay);
	Data.Enemy->RequestCoverPosture(EPDAICoverPosture::Standing);
	if (UCharacterMovementComponent* Movement = Data.SavedMovement.Get())
	{
		Movement->bOrientRotationToMovement = Data.bPreviousOrientRotationToMovement;
		Movement->bUseControllerDesiredRotation = Data.bPreviousUseControllerDesiredRotation;
	}
	Data.Controller->ContinueHitApproach();
	Data.Phase = EPDAIHitCoverPhase::WaitingForSearch;
	Data.ElapsedSeconds = 0.0f;
}

void FPDAIHitCoverTask::BeginSearch(FInstanceDataType& Data)
{
	// 단서 접근(이 태스크의 이동)을 마친 자리에서 주변 이동 수색을 시작한다.
	Data.Controller->StopMovement();
	Data.Enemy->RequestCoverPosture(EPDAICoverPosture::Standing);
	// 이동 중에는 몸이 이동 방향을 따른다. 피격 방향 주시는 수색 시간이 끝난 뒤 경계 단계에서 한다.
	Data.Controller->ClearFocus(EAIFocusPriority::Gameplay);
	if (UCharacterMovementComponent* Movement = Data.SavedMovement.Get())
	{
		Movement->bOrientRotationToMovement = Data.bPreviousOrientRotationToMovement;
		Movement->bUseControllerDesiredRotation = Data.bPreviousUseControllerDesiredRotation;
	}
	Data.Controller->BeginInvestigationScan();
	Data.Controller->BeginSearchSweep(Data.Enemy->GetNavAgentLocation());
	Data.Phase = EPDAIHitCoverPhase::Searching;
	Data.ElapsedSeconds = 0.0f;
}

void FPDAIHitCoverTask::BeginAlert(FInstanceDataType& Data)
{
	// 수색 시간이 끝나면 주변 이동을 멈추고 기존처럼 피격 방향을 주시하며 경계한다.
	Data.Controller->EndSearchSweep();
	Data.Enemy->GetCharacterMovement()->bOrientRotationToMovement = false;
	Data.Enemy->GetCharacterMovement()->bUseControllerDesiredRotation = true;
	Data.Controller->SetFocalPoint(Data.Controller->GetHitDirectionLocation());
	Data.Phase = EPDAIHitCoverPhase::Alerting;
	Data.ElapsedSeconds = 0.0f;
}

EStateTreeRunStatus FPDAIHitCoverTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.bStarted = false;
	Data.bOwnsFocus = false;
	Data.bRunSpeedApplied = false;
	Data.Phase = EPDAIHitCoverPhase::WaitingForSearch;
	Data.ElapsedSeconds = 0.0f;
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy) || !Data.Enemy->HasAuthority() ||
		!Data.Enemy->IsAlive() || Data.Controller->GetPawn() != Data.Enemy.Get() ||
		Data.Controller->HasVisibleTarget() || !Data.Controller->HasHitDirectionToInvestigate())
		return EStateTreeRunStatus::Failed;
	Data.HitRevision = Data.Controller->GetHitRevision();
	Data.bStarted = true;
	Data.Controller->StopMovement();
	Data.Controller->EndInvestigationScan();
	Data.Enemy->StopAttack();
	Data.Enemy->SetCoverHold(true);
	Data.Enemy->RequestCoverPosture(EPDAICoverPosture::Standing);
	UCharacterMovementComponent* Movement = Data.Enemy->GetCharacterMovement();
	Data.SavedMovement = Movement;
	Data.PreviousMaxWalkSpeed = Movement->MaxWalkSpeed / Data.Enemy->GetMoveSpeedScale();
	Data.bPreviousOrientRotationToMovement = Movement->bOrientRotationToMovement;
	Data.bPreviousUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
	Movement->MaxWalkSpeed = Data.Controller->GetCoverMoveSpeed() * Data.Enemy->GetMoveSpeedScale();
	Data.bRunSpeedApplied = true;
	Data.bOwnsFocus = true;
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDAIHitCoverTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy) || !Data.Enemy->IsAlive() ||
		Data.Controller->GetPawn() != Data.Enemy.Get()) return EStateTreeRunStatus::Failed;
	if (Data.Controller->HasVisibleTarget() || !Data.Controller->HasHitDirectionToInvestigate())
		return EStateTreeRunStatus::Failed;

	// 재피격은 현재 이동·수색을 취소하고 새 스냅샷의 초기 방어부터 다시 판단한다.
	if (Data.HitRevision != Data.Controller->GetHitRevision())
	{
		Data.HitRevision = Data.Controller->GetHitRevision();
		Data.Controller->EndSearchSweep();
		Data.Controller->StopMovement();
		Data.Controller->EndInvestigationScan();
		Data.Controller->ClearFocus(EAIFocusPriority::Gameplay);
		Data.Enemy->RequestCoverPosture(EPDAICoverPosture::Standing);
		if (UCharacterMovementComponent* Movement = Data.SavedMovement.Get())
		{
			Movement->bOrientRotationToMovement = Data.bPreviousOrientRotationToMovement;
			Movement->bUseControllerDesiredRotation = Data.bPreviousUseControllerDesiredRotation;
		}
		Data.Phase = EPDAIHitCoverPhase::WaitingForSearch;
		Data.ElapsedSeconds = 0.0f;
	}
	Data.ElapsedSeconds += DeltaTime;
	if (((Data.Phase == EPDAIHitCoverPhase::Moving && Data.bMovingToCover)
		|| Data.Phase == EPDAIHitCoverPhase::ChangingPosture || Data.Phase == EPDAIHitCoverPhase::Guarding)
		&& !Data.Controller->HasSelectedHitCover())
	{
		Data.Controller->StopMovement();
		ContinueApproach(Data);
		return EStateTreeRunStatus::Running;
	}
	const FVector Feet = Data.Enemy->GetNavAgentLocation();
	switch (Data.Phase)
	{
	case EPDAIHitCoverPhase::WaitingForSearch:
		if (!Data.Enemy->HasCoverPosture(EPDAICoverPosture::Standing))
		{
			if (Data.ElapsedSeconds >= Data.PostureTimeoutSeconds) BeginSearch(Data);
			return EStateTreeRunStatus::Running;
		}
		if (Data.Controller->IsHitCoverSearchPending())
		{
			if (Data.ElapsedSeconds < Data.SearchTimeoutSeconds) return EStateTreeRunStatus::Running;
			Data.Controller->FailHitCoverResponse(false);
		}
		Data.bMovingToCover = Data.Controller->HasSelectedHitCover();
		Data.bEvading = !Data.bMovingToCover && !Data.Controller->HasStartedHitApproach();
		if (Data.bMovingToCover)
		{
			Data.Cover = Data.Controller->GetSelectedHitCover();
		}
		else if (!Data.Controller->FindHitApproachGoal(Data.Cover.HideLocation, Data.bEvading))
		{
			if (Data.bEvading) ContinueApproach(Data);
			else BeginSearch(Data);
			return EStateTreeRunStatus::Running;
		}
		if (Data.Controller->MoveToLocation(Data.Cover.HideLocation, Data.AcceptanceRadius,
			false, true, false, true, {}, false) == EPathFollowingRequestResult::Failed)
		{
			if (Data.bMovingToCover || Data.bEvading) ContinueApproach(Data);
			else BeginSearch(Data);
			return EStateTreeRunStatus::Running;
		}
		Data.Phase = EPDAIHitCoverPhase::Moving;
		Data.ElapsedSeconds = 0.0f;
		return EStateTreeRunStatus::Running;

	case EPDAIHitCoverPhase::Moving:
		if (FVector::Dist2D(Feet, Data.Cover.HideLocation) <= Data.AcceptanceRadius + 1.0f &&
			FMath::Abs(Feet.Z - Data.Cover.HideLocation.Z) <= Data.Enemy->GetCharacterMovement()->MaxStepHeight)
		{
			Data.Controller->StopMovement();
			Data.ElapsedSeconds = 0.0f;
			if (Data.bMovingToCover)
			{
				Data.Enemy->RequestCoverPosture(Data.Cover.HidePosture);
				Data.Phase = EPDAIHitCoverPhase::ChangingPosture;
			}
			else if (Data.bEvading) ContinueApproach(Data);
			else BeginSearch(Data);
		}
		else if (Data.ElapsedSeconds >= Data.MoveTimeoutSeconds ||
			Data.Controller->GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			if (Data.bMovingToCover || Data.bEvading) ContinueApproach(Data);
			else BeginSearch(Data);
		}
		return EStateTreeRunStatus::Running;

	case EPDAIHitCoverPhase::ChangingPosture:
		if (!Data.Enemy->HasCoverPosture(Data.Cover.HidePosture))
		{
			if (Data.ElapsedSeconds >= Data.PostureTimeoutSeconds) ContinueApproach(Data);
			return EStateTreeRunStatus::Running;
		}
		Data.Enemy->GetCharacterMovement()->bOrientRotationToMovement = false;
		Data.Enemy->GetCharacterMovement()->bUseControllerDesiredRotation = true;
		Data.Controller->SetFocalPoint(Data.Controller->GetHitDirectionLocation());
		Data.Controller->BeginInvestigationScan();
		Data.Phase = EPDAIHitCoverPhase::Guarding;
		Data.ElapsedSeconds = 0.0f;
		return EStateTreeRunStatus::Running;

	case EPDAIHitCoverPhase::Guarding:
		if (Data.ElapsedSeconds >= Data.GuardSeconds) ContinueApproach(Data);
		return EStateTreeRunStatus::Running;

	case EPDAIHitCoverPhase::Searching:
		// 수색 시간은 이동·실패·재시도와 관계없이 흐른다. 새 지점을 골라도 다시 세지 않는다.
		if (Data.ElapsedSeconds >= Data.Controller->GetHitSearchSeconds())
		{
			BeginAlert(Data);
			return EStateTreeRunStatus::Running;
		}
		Data.Controller->UpdateSearchSweep(DeltaTime);
		return EStateTreeRunStatus::Running;

	case EPDAIHitCoverPhase::Alerting:
		if (Data.ElapsedSeconds < Data.Controller->GetHitAlertSeconds()) return EStateTreeRunStatus::Running;
		Data.Controller->ClearHitDirectionInvestigation();
		return EStateTreeRunStatus::Succeeded;
	}
	return EStateTreeRunStatus::Failed;
}

void FPDAIHitCoverTask::ExitState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.bStarted) return;
	if (IsValid(Data.Controller))
	{
		// 수색 속도를 먼저 되돌린 뒤 아래에서 이 태스크가 적용한 이동 속도를 복원한다.
		Data.Controller->EndSearchSweep();
		Data.Controller->StopMovement();
		if (Data.bOwnsFocus)
		{
			Data.Controller->EndInvestigationScan();
			Data.Controller->ClearFocus(EAIFocusPriority::Gameplay);
		}
		// 외부 전이로 중단되면 관측 출력도 갱신해 취소된 엄폐를 다시 선택하지 않게 한다.
		Data.Controller->FailHitCoverResponse();
	}
	if (UCharacterMovementComponent* Movement = Data.SavedMovement.Get())
	{
		if (Data.bRunSpeedApplied)
			Movement->MaxWalkSpeed = Data.PreviousMaxWalkSpeed * (IsValid(Data.Enemy) ? Data.Enemy->GetMoveSpeedScale() : 1.0f);
		if (Data.bOwnsFocus)
		{
			Movement->bOrientRotationToMovement = Data.bPreviousOrientRotationToMovement;
			Movement->bUseControllerDesiredRotation = Data.bPreviousUseControllerDesiredRotation;
		}
	}
	if (IsValid(Data.Enemy))
	{
		if (Data.Enemy->IsAlive()) Data.Enemy->RequestCoverPosture(EPDAICoverPosture::Standing);
		Data.Enemy->SetCoverHold(false);
	}
	Data.bStarted = false;
}
