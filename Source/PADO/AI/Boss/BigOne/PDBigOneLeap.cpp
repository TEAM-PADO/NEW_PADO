// APDBigOne 구현 중 도약 내려찍기: 사전 검사·실행·비행·착지·피해·중단
#include "PDBigOne.h"

#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Character/PDCharacterBase.h"
#include "AI/NavigationSystemBase.h"
#include "AI/Navigation/NavigationDataInterface.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

namespace PDBigOneRules
{
	/** 착지점·시작점에서 캡슐을 바닥 위로 살짝 띄워 바닥과의 접촉을 장애물로 세지 않는다. */
	constexpr float LeapGroundClearance = 5.0f;
	/** 표적 발밑 지면을 찾을 때 캡슐 바닥 아래로 더 내려가 보는 거리. */
	constexpr float GroundSearchDepth = 300.0f;
	/** 착지 피해의 바닥 가림 검사 시작 높이(착지점 위). */
	constexpr float LeapLineOriginHeight = 50.0f;

	FVector ComputeArcPoint(const FVector& Start, const FVector& End, const float Height, const float Alpha)
	{
		FVector Point = FMath::Lerp(Start, End, Alpha);
		Point.Z += Height * 4.0f * Alpha * (1.0f - Alpha);
		return Point;
	}
}

// ---------------------------------------------------------------------------
// 도약 내려찍기 — 사전 검사

bool APDBigOne::FindGroundBelow(const AActor* Target, FVector& OutGround) const
{
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	Params.AddIgnoredActor(Target);

	const FVector Start = Target->GetActorLocation();
	const FVector End = Start - FVector(0.0f, 0.0f,
		Target->GetSimpleCollisionHalfHeight() + PDBigOneRules::GroundSearchDepth);
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, Channel, Params, Responses)) return false;
	// 걸을 수 있는 바닥만 착지점이 된다.
	if (Hit.ImpactNormal.Z < GetCharacterMovement()->GetWalkableFloorZ()) return false;
	OutGround = Hit.ImpactPoint;
	return true;
}

bool APDBigOne::IsLeapGoalValid(const FVector& Goal) const
{
	if (!IsInsideArena(Goal)) return false;

	// NavMesh와 가까운지만 확인한다. 투영한 위치로 착지점을 옮기지 않는다.
	const INavigationDataInterface* NavData = FNavigationSystem::GetNavDataForActor(*this);
	FNavLocation Projected;
	if (!NavData || !NavData->ProjectPoint(Goal, Projected, LeapNavMeshQueryExtent)) return false;

	// 보스의 실제 캡슐이 착지점에 들어갈 공간이 있는지 확인한다.
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const FVector LandingCenter = Goal + FVector(0.0f, 0.0f,
		Capsule->GetScaledCapsuleHalfHeight() + PDBigOneRules::LeapGroundClearance);
	return !GetWorld()->OverlapBlockingTestByChannel(LandingCenter, FQuat::Identity, Channel,
		Capsule->GetCollisionShape(), Params, Responses);
}

bool APDBigOne::HasClearLeapPath(const FVector& StartCenter, const FVector& Goal) const
{
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const FCollisionShape Shape = Capsule->GetCollisionShape();
	const FVector Lift(0.0f, 0.0f, PDBigOneRules::LeapGroundClearance);
	const FVector Start = StartCenter + Lift;
	const FVector End = Goal + FVector(0.0f, 0.0f, Capsule->GetScaledCapsuleHalfHeight()) + Lift;

	// 예정된 포물선을 구간으로 나눠 보스 캡슐 크기로 검사한다.
	const int32 Segments = FMath::Max(LeapPathCheckSegments, 1);
	FVector Previous = Start;
	for (int32 Index = 1; Index <= Segments; ++Index)
	{
		const FVector Next = PDBigOneRules::ComputeArcPoint(Start, End, LeapArcHeight,
			static_cast<float>(Index) / Segments);
		FHitResult Hit;
		if (GetWorld()->SweepSingleByChannel(Hit, Previous, Next, FQuat::Identity, Channel, Shape, Params, Responses))
		{
			return false;
		}
		Previous = Next;
	}
	return true;
}

FVector APDBigOne::GetLeapArcPoint(const float Alpha) const
{
	const FVector End = AttackState.LockedGoal + FVector(0.0f, 0.0f,
		GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + PDBigOneRules::LeapGroundClearance);
	return PDBigOneRules::ComputeArcPoint(LeapStartCenter, End, LeapArcHeight, Alpha);
}

// ---------------------------------------------------------------------------
// 도약 내려찍기 — 실행·비행·착지

void APDBigOne::ExecuteLeap()
{
	if (!HasAuthority() || !IsAlive() || AttackState.Pattern != EPDBigOneAttackPattern::Leap ||
		AttackState.Phase != EPDBigOneAttackPhase::Telegraph) return;
	const float Now = GetWorld()->GetTimeSeconds();

	// 예고가 끝난 직후 다시 검사한다. 실패하면 실행 전 중단: 재사용 대기는 시작하지 않는다.
	if (!IsLeapGoalValid(AttackState.LockedGoal) || !HasClearLeapPath(GetActorLocation(), AttackState.LockedGoal))
	{
		NextLeapRetryTime = Now + LeapRetryBlockSeconds;
		FinishAttack(LeapFailedRecoverySeconds);
		return;
	}

	NextLeapTime = Now + LeapCooldownSeconds;
	LeapStartCenter = GetActorLocation();
	LeapElapsed = 0.0f;
	bLeapFlying = true;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->StopMovementImmediately();
	// 중력 없이 서버가 정한 포물선 위치로만 움직인다.
	Movement->SetMovementMode(MOVE_Flying);
	SetPawnOverlapGrace(true);
	SetAttackState(EPDBigOneAttackPattern::Leap, EPDBigOneAttackPhase::Flight,
		AttackState.LockedDirection, AttackState.LockedGoal);
	SetActorTickEnabled(true);
}

void APDBigOne::UpdateLeapFlight(const float DeltaSeconds)
{
	if (IsDead())
	{
		// 사망은 체력 컴포넌트가 이동과 캡슐 충돌을 이미 멈췄다. 이동 모드를 바꾸지 않고 비행·겹침 확인만 끝낸다.
		// 공격 상태 정리는 공통 기반의 사망 처리가 호출하는 StopBossActions가 맡는다.
		bLeapFlying = false;
		SetActorTickEnabled(false);
		EndPawnOverlapGrace();
		return;
	}
	if (!IsAlive())
	{
		AbortLeapInFlight();
		return;
	}
	LeapElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp(LeapElapsed / LeapFlightSeconds, 0.0f, 1.0f);

	// 다음 위치까지 충돌 Sweep으로 이동한다. 벽을 통과하거나 목적지로 순간이동하지 않는다.
	FHitResult Hit;
	SetActorLocation(GetLeapArcPoint(Alpha), true, &Hit);
	if (Hit.bBlockingHit)
	{
		AbortLeapInFlight();
		return;
	}
	if (Alpha >= 1.0f) CompleteLeapLanding();
}

void APDBigOne::CompleteLeapLanding()
{
	bLeapFlying = false;
	SetActorTickEnabled(false);

	// 고정 착지점에서 허용 거리 안이고 발밑에 걸을 수 있는 바닥이 있어야 착지 성공이다.
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	FFindFloorResult Floor;
	Movement->FindFloor(Movement->UpdatedComponent->GetComponentLocation(), Floor, false);
	const bool bNearGoal = FVector::DistSquared2D(GetNavAgentLocation(), AttackState.LockedGoal) <=
		FMath::Square(LeapLandingTolerance);
	if (!bNearGoal || !Floor.IsWalkableFloor())
	{
		AbortLeapInFlight();
		return;
	}

	Movement->SetMovementMode(MOVE_Walking);
	ApplyLeapDamage();
	FinishAttack(LeapRecoverySeconds);
	BeginPawnOverlapGraceCheck();
}

void APDBigOne::AbortLeapInFlight()
{
	// 피해 없이 중단하고 중력을 복귀시킨다. 실제 지면에 내려온 뒤(Landed) 회복을 시작한다.
	bLeapFlying = false;
	SetActorTickEnabled(false);
	NextLeapRetryTime = GetWorld()->GetTimeSeconds() + LeapRetryBlockSeconds;
	LastAttackRecoverySeconds = LeapFailedRecoverySeconds;
	bWaitingForAbortLanding = true;
	GetWorldTimerManager().ClearTimer(AttackTimer);
	SetAttackState(EPDBigOneAttackPattern::None, EPDBigOneAttackPhase::Telegraph,
		AttackState.LockedDirection, AttackState.LockedGoal);
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	// 복구는 낙하가 끝난 뒤에만 일어난다. Landed가 오지 않는 경우에도 확인이 이어진다.
	BeginPawnOverlapGraceCheck();
}

void APDBigOne::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	if (!HasAuthority()) return;
	// 중단 후 지면에 내려왔다. IsAttacking이 거짓이 되면 StateTree가 1초 회복을 시작한다.
	bWaitingForAbortLanding = false;
	BeginPawnOverlapGraceCheck();
}

void APDBigOne::StopLeap(const bool bDead)
{
	NextLeapTime = 0.0f;
	NextLeapRetryTime = 0.0f;
	bWaitingForAbortLanding = false;
	if (bLeapFlying)
	{
		bLeapFlying = false;
		SetActorTickEnabled(false);
		// 레이드 종료는 중력을 복귀시킨다. 사망은 체력 컴포넌트가 이동을 이미 멈췄으므로 이동 모드를 바꾸지 않는다.
		if (!bDead) GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	}
}

void APDBigOne::ApplyLeapDamage()
{
	UPDAbilitySystemComponent* SourceASC = GetPDAbilitySystemComponent();
	if (!SourceASC) return;
	TArray<APDCharacterBase*> Candidates;
	TArray<AActor*> IgnoredActors;
	GatherDamageCandidates(Candidates, IgnoredActors);

	const FVector Goal = AttackState.LockedGoal;
	const FVector LineOrigin = Goal + FVector(0.0f, 0.0f, PDBigOneRules::LeapLineOriginHeight);
	// 후보마다 한 번만 검사하므로 한 착지에서 플레이어별 피해는 최대 1회다.
	for (APDCharacterBase* Candidate : Candidates)
	{
		// 착지점 중심부터 플레이어 캡슐 표면까지의 수평 거리.
		const float Distance = FVector::Dist2D(Goal, Candidate->GetActorLocation()) - Candidate->GetSimpleCollisionRadius();
		if (Distance > LeapRadius) continue;
		// 다른 층 대상 제외: 발 높이 차이와 바닥·천장 가림을 함께 본다.
		if (FMath::Abs(Candidate->GetNavAgentLocation().Z - Goal.Z) > LeapDamageHeightTolerance) continue;
		if (!HasClearLine(LineOrigin, Candidate, IgnoredActors)) continue;
		if (UPDAbilitySystemComponent* TargetASC = Candidate->GetPDAbilitySystemComponent())
		{
			UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, LeapDamage, this);
		}
	}
}
