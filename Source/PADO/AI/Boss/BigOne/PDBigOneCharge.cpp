// APDBigOne 구현 중 돌진: 종료점 고정·직선 경로 사전 검사·걷기 이동·전방 장애물 정상 종료·구간 Sweep 피해·실패·정리
#include "PDBigOne.h"

#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Character/PDCharacterBase.h"
#include "AI/NavigationSystemBase.h"
#include "AI/Navigation/NavigationDataInterface.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace PDBigOneRules
{
	/** 출발 공간 검사에서 캡슐을 바닥 위로 살짝 띄워 바닥과의 접촉을 장애물로 세지 않는다. */
	constexpr float ChargeGroundClearance = 5.0f;
	/** 마지막 목격 위치(표적 캡슐 중심)에서 아래로 지면을 찾는 거리. */
	constexpr float ChargeGroundSearchDepth = 500.0f;
	/** 사전 경로 검사에서 지면을 다시 찾는 수평 간격. */
	constexpr float ChargePathCheckStep = 100.0f;
	/** 한 구간 안에서 걸을 수 있는 면을 넘어 이어서 검사하는 최대 횟수. */
	constexpr int32 ChargeSegmentSweepAttempts = 4;
}

// ---------------------------------------------------------------------------
// 돌진 — 사전 검사

bool APDBigOne::FindChargeGoal(const FVector& LastSeenLocation, FVector& OutGoal) const
{
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);

	// 예고·종료 판정용 지면 높이만 찾는다. 수평 좌표는 저장된 마지막 목격 위치를 그대로 쓴다.
	const FVector End = LastSeenLocation - FVector(0.0f, 0.0f, PDBigOneRules::ChargeGroundSearchDepth);
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, LastSeenLocation, End, Channel, Params, Responses)) return false;
	if (!GetCharacterMovement()->IsWalkable(Hit)) return false;
	OutGoal = FVector(LastSeenLocation.X, LastSeenLocation.Y, Hit.ImpactPoint.Z);
	return true;
}

bool APDBigOne::IsChargePathClear(const FVector& StartCenter, const FVector& Goal) const
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	// 출발 바닥과 활동 구역.
	if (!Movement->IsMovingOnGround() || !IsInsideArena(StartCenter) || !IsInsideArena(Goal)) return false;

	// 종료점이 NavMesh와 가까운지만 확인한다. 직선 전체가 NavMesh 경로일 필요는 없고, 종료점도 옮기지 않는다.
	const INavigationDataInterface* NavData = FNavigationSystem::GetNavDataForActor(*this);
	FNavLocation Projected;
	if (!NavData || !NavData->ProjectPoint(Goal, Projected, ChargeNavMeshQueryExtent)) return false;

	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const FCollisionShape Shape = Capsule->GetCollisionShape();

	// 출발 공간: 지금 보스 캡슐이 이미 장애물과 겹쳐 있으면 출발할 수 없다.
	const FVector GroundLift(0.0f, 0.0f, PDBigOneRules::ChargeGroundClearance);
	if (GetWorld()->OverlapBlockingTestByChannel(StartCenter + GroundLift, FQuat::Identity, Channel, Shape, Params, Responses))
	{
		return false;
	}

	// 직선 전 구간: 고정 방향을 따라 짧은 구간마다 지면을 찾아 걷기 이동처럼 높이를 이어 간다.
	// 경사·계단처럼 걸을 수 있는 면은 통과로 보고 그 뒤까지 계속 검사하며, 걸을 수 없는 면(벽)이나
	// 걷기로 내려갈 수 없는 낭떠러지에서만 막힌 것으로 본다. 플레이어가 아닌 Pawn은 장애물이다.
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float StepHeight = Movement->MaxStepHeight;
	const FVector StepLift(0.0f, 0.0f, StepHeight + PDBigOneRules::ChargeGroundClearance);
	const FVector Direction = (Goal - StartCenter).GetSafeNormal2D();
	const float TotalDistance = FVector::Dist2D(StartCenter, Goal);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(TotalDistance / PDBigOneRules::ChargePathCheckStep));
	// 걸을 수 있는 가장 가파른 경사에서 수평 1cm당 높이 변화. 지면을 찾는 높이 범위에 더한다.
	const float WalkableZ = FMath::Clamp(Movement->GetWalkableFloorZ(), KINDA_SMALL_NUMBER, 1.0f);
	const float MaxSlopeRisePerUnit = FMath::Sqrt(1.0f - WalkableZ * WalkableZ) / WalkableZ;

	// 한 구간을 보스 캡슐로 검사한다. 걸을 수 있는 면에 먼저 닿으면 그 위로 한 걸음 올라 같은 구간의 나머지를 이어서 검사한다.
	auto IsSegmentClear = [&](FVector From, const FVector& To)
	{
		for (int32 Attempt = 0; Attempt < PDBigOneRules::ChargeSegmentSweepAttempts; ++Attempt)
		{
			FHitResult Hit;
			if (!GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, Channel, Shape, Params, Responses))
			{
				return true;
			}
			if (!Movement->IsWalkable(Hit)) return false;
			From = Hit.Location + FVector(0.0f, 0.0f, StepHeight);
		}
		// 걸을 수 있는 면이 계속 앞을 막으면 실제로 넘을 수 있는지 확신할 수 없으므로 막힌 것으로 본다.
		return false;
	};

	FVector Previous = StartCenter;
	float PreviousDistance = 0.0f;
	for (int32 Index = 1; Index <= Steps; ++Index)
	{
		const float Distance = FMath::Min(Index * PDBigOneRules::ChargePathCheckStep, TotalDistance);
		const FVector SampleXY = StartCenter + Direction * Distance;

		// 이 지점의 지면: 이전 캡슐 바닥 기준으로 한 걸음 높이와 이 구간에서 가능한 최대 경사 높이 변화 안에서
		// 걸을 수 있는 바닥을 찾는다. 넘을 수 없는 턱은 지면으로 잡혀도 아래 구간 캡슐 검사에서 걸러진다.
		const float PreviousBottomZ = Previous.Z - HalfHeight;
		const float HeightRange = StepHeight + (Distance - PreviousDistance) * MaxSlopeRisePerUnit +
			PDBigOneRules::ChargeGroundClearance;
		const FVector TraceStart(SampleXY.X, SampleXY.Y, PreviousBottomZ + HeightRange);
		const FVector TraceEnd(SampleXY.X, SampleXY.Y, PreviousBottomZ - HeightRange);
		FHitResult GroundHit;
		if (!GetWorld()->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, Channel, Params, Responses) ||
			!Movement->IsWalkable(GroundHit))
		{
			return false;
		}

		// 내려가는 단차는 캡슐 검사로 구분되지 않는다. 한 걸음보다 많이 내려가면 구간 중간의 지면이
		// 양 끝 높이의 중간 근처에 있는지(경사) 확인하고, 한쪽에 붙어 있으면(낭떠러지) 막힌 것으로 본다.
		const float GroundZ = GroundHit.ImpactPoint.Z;
		if (PreviousBottomZ - GroundZ > StepHeight)
		{
			const FVector MidXY = StartCenter + Direction * ((PreviousDistance + Distance) * 0.5f);
			const FVector MidStart(MidXY.X, MidXY.Y, PreviousBottomZ + PDBigOneRules::ChargeGroundClearance);
			const FVector MidEnd(MidXY.X, MidXY.Y, GroundZ - PDBigOneRules::ChargeGroundClearance);
			FHitResult MidHit;
			if (!GetWorld()->LineTraceSingleByChannel(MidHit, MidStart, MidEnd, Channel, Params, Responses) ||
				!Movement->IsWalkable(MidHit) ||
				FMath::Abs(MidHit.ImpactPoint.Z - (PreviousBottomZ + GroundZ) * 0.5f) > StepHeight)
			{
				return false;
			}
		}
		const FVector Next(SampleXY.X, SampleXY.Y, GroundZ + HalfHeight);
		if (!IsSegmentClear(Previous + StepLift, Next + StepLift)) return false;
		Previous = Next;
		PreviousDistance = Distance;
	}
	return true;
}

bool APDBigOne::IsChargeWallHit(const FHitResult& Hit) const
{
	// 걸을 수 있는 바닥·경사는 벽이 아니다. 플레이어는 장애물이 아니다.
	if (!Hit.bBlockingHit || GetCharacterMovement()->IsWalkable(Hit)) return false;
	const APawn* HitPawn = Cast<APawn>(Hit.GetActor());
	return !(HitPawn && HitPawn->IsPlayerControlled());
}

bool APDBigOne::IsChargeBlockedAhead(const float StepDistance) const
{
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const FVector StepLift(0.0f, 0.0f, Movement->MaxStepHeight + PDBigOneRules::ChargeGroundClearance);
	const FVector Start = GetActorLocation() + StepLift;
	const FVector End = Start + AttackState.LockedDirection * StepDistance;
	FHitResult Hit;
	return GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, Channel,
		GetCapsuleComponent()->GetCollisionShape(), Params, Responses) && IsChargeWallHit(Hit);
}

// ---------------------------------------------------------------------------
// 돌진 — 실행·이동·종료

void APDBigOne::ExecuteCharge()
{
	if (!HasAuthority() || !IsAlive() || AttackState.Pattern != EPDBigOneAttackPattern::Charge ||
		AttackState.Phase != EPDBigOneAttackPhase::Telegraph) return;
	const float Now = GetWorld()->GetTimeSeconds();

	// 예고가 끝난 직후 다시 검사한다. 실패하면 실행 전 중단: 재사용 대기는 시작하지 않는다.
	if (!IsChargePathClear(GetActorLocation(), AttackState.LockedGoal))
	{
		NextChargeRetryTime = Now + ChargeRetryBlockSeconds;
		FinishAttack(ChargeFailedRecoverySeconds);
		return;
	}

	NextChargeTime = Now + ChargeCooldownSeconds;
	ChargeStartCenter = GetActorLocation();
	ChargeLastSweepCenter = ChargeStartCenter;
	ChargeTotalDistance = FVector::Dist2D(ChargeStartCenter, AttackState.LockedGoal);
	ChargeElapsed = 0.0f;
	ChargeTimeoutSeconds = ChargeTotalDistance / ChargeSpeed + ChargeTimeoutPaddingSeconds;
	bChargeWallBlocked = false;
	ChargeWallHitCenter = ChargeStartCenter;
	ChargeDamagedActors.Reset();

	// 걷기 이동으로 고정 방향만 달린다. 회전·속도 설정은 종료 시 복구한다.
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	SavedMaxWalkSpeed = Movement->MaxWalkSpeed / GetMoveSpeedScale();
	bSavedOrientRotationToMovement = Movement->bOrientRotationToMovement;
	Movement->MaxWalkSpeed = ChargeSpeed * GetMoveSpeedScale();
	Movement->bOrientRotationToMovement = false;
	bCharging = true;
	SetPawnOverlapGrace(true);
	SetAttackState(EPDBigOneAttackPattern::Charge, EPDBigOneAttackPhase::Charging,
		AttackState.LockedDirection, AttackState.LockedGoal);
	// 출발 위치에 이미 겹친 플레이어도 맞는다.
	ApplyChargeDamage(ChargeStartCenter, ChargeStartCenter);
	SetActorTickEnabled(true);
}

void APDBigOne::UpdateCharge(const float DeltaSeconds)
{
	if (IsDead())
	{
		// 사망은 체력 컴포넌트가 이동과 캡슐 충돌을 이미 멈췄다. 공격 상태 정리는 StopBossActions가 맡는다.
		bCharging = false;
		SetActorTickEnabled(false);
		RestoreChargeMovement();
		EndPawnOverlapGrace();
		return;
	}
	if (!IsAlive())
	{
		EndCharge(true);
		return;
	}

	// 고정 직선 기준의 진행 거리와 옆 방향 이탈.
	const FVector Current = GetActorLocation();
	const FVector Direction = AttackState.LockedDirection;
	FVector Offset = Current - ChargeStartCenter;
	Offset.Z = 0.0f;
	const float Progress = FVector::DotProduct(Offset, Direction);
	const float Lateral = (Offset - Direction * Progress).Size2D();
	const float Remaining = ChargeTotalDistance - Progress;

	// 지난 갱신 이후 고정 직선 위에서 실제로 이동한 구간에만 피해를 준다.
	// 벽에 부딪혔으면 충돌 순간 위치까지, 옆으로 벗어났으면 고정 직선에 투영한 위치까지만 검사한다.
	FVector DamageEnd = Current;
	if (bChargeWallBlocked)
	{
		DamageEnd = ChargeWallHitCenter;
	}
	else if (Lateral > ChargeMaxLateralDeviation)
	{
		DamageEnd = ChargeStartCenter + Direction * FMath::Clamp(Progress, 0.0f, ChargeTotalDistance);
		DamageEnd.Z = Current.Z;
	}
	ApplyChargeDamage(ChargeLastSweepCenter, DamageEnd);
	ChargeLastSweepCenter = DamageEnd;
	ChargeElapsed += DeltaSeconds;

	if (Remaining <= ChargeArrivalTolerance)
	{
		EndCharge(false);
		return;
	}
	// 벽 충돌 알림이나 벽을 따라 미끄러진 흔적이 있으면 그 자리에서 정상 종료한다.
	if (bChargeWallBlocked || Lateral > ChargeMaxLateralDeviation)
	{
		EndCharge(false);
		return;
	}
	// 벽이 아닌데도 움직이지 못해 시간을 넘기면 이동 불가로 보고 실패 처리한다.
	if (ChargeElapsed > ChargeTimeoutSeconds)
	{
		EndCharge(true);
		return;
	}

	// 이번 갱신의 예상 이동 구간에 비파괴 장애물이 있으면 움직이기 전에 정상 종료한다.
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Speed = FMath::Max(Movement->Velocity.Size2D(), ChargeSpeed);
	const float StepDistance = FMath::Min(Speed * DeltaSeconds, Remaining);
	if (IsChargeBlockedAhead(StepDistance))
	{
		EndCharge(false);
		return;
	}
	// 종료점을 지나치지 않도록 남은 거리만큼만 속도를 요청한다.
	const float RequestedSpeed = FMath::Min(ChargeSpeed, Remaining / FMath::Max(DeltaSeconds, KINDA_SMALL_NUMBER));
	GetCharacterMovement()->RequestDirectMove(Direction * RequestedSpeed, false);
}

void APDBigOne::MoveBlockedBy(const FHitResult& Impact)
{
	Super::MoveBlockedBy(Impact);
	// 보조 신호. 엔진은 같은 이동 안에서 벽을 따라 미끄러질 수 있으므로 옆 이탈 검사와 함께 쓴다.
	// 미끄러지기 전 첫 충돌 순간의 캡슐 중심을 기록해 피해 판정 끝점으로 쓴다.
	if (HasAuthority() && bCharging && !bChargeWallBlocked && IsChargeWallHit(Impact))
	{
		bChargeWallBlocked = true;
		ChargeWallHitCenter = Impact.Location;
	}
}

void APDBigOne::ApplyChargeDamage(const FVector& From, const FVector& To)
{
	UPDAbilitySystemComponent* SourceASC = GetPDAbilitySystemComponent();
	if (!SourceASC) return;
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const FCollisionShape Shape = Capsule->GetCollisionShape();
	const FCollisionObjectQueryParams PawnQuery(ECC_Pawn);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBigOneChargeDamage), false, this);

	// 캡슐 응답과 관계없이 Pawn 오브젝트를 직접 질의한다. 이동이 없으면 현재 위치 겹침만 본다.
	TArray<AActor*> HitActors;
	if (FVector::DistSquared(From, To) < 1.0f)
	{
		TArray<FOverlapResult> Overlaps;
		GetWorld()->OverlapMultiByObjectType(Overlaps, To, FQuat::Identity, PawnQuery, Shape, Params);
		for (const FOverlapResult& Overlap : Overlaps) HitActors.AddUnique(Overlap.GetActor());
	}
	else
	{
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, From, To, FQuat::Identity, PawnQuery, Shape, Params);
		for (const FHitResult& Hit : Hits) HitActors.AddUnique(Hit.GetActor());
	}

	// 한 돌진에서 플레이어마다 최대 한 번만 피해를 준다.
	for (AActor* HitActor : HitActors)
	{
		APDCharacterBase* Candidate = Cast<APDCharacterBase>(HitActor);
		if (!Candidate || !Candidate->IsPlayerControlled() || Candidate->IsDead() ||
			ChargeDamagedActors.Contains(Candidate)) continue;
		ChargeDamagedActors.Add(Candidate);
		if (UPDAbilitySystemComponent* TargetASC = Candidate->GetPDAbilitySystemComponent())
		{
			UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, ChargeDamage, this);
		}
	}
}

void APDBigOne::EndCharge(const bool bFailed)
{
	// 피해 판정은 UpdateCharge가 종료 판단 전에 고정 직선 기준으로 마쳤다. 여기서 추가 구간을 검사하지 않는다.
	bCharging = false;
	SetActorTickEnabled(false);
	RestoreChargeMovement();
	GetCharacterMovement()->StopMovementImmediately();
	if (bFailed)
	{
		// 실행 중 실패: 1초 대기와 중단 시점부터 2초 재시도 제한. 실행 시작에 건 재사용 대기는 유지한다.
		NextChargeRetryTime = GetWorld()->GetTimeSeconds() + ChargeRetryBlockSeconds;
		FinishAttack(ChargeFailedRecoverySeconds);
	}
	else
	{
		// 목표 도달 또는 비파괴 장애물 충돌: 정상 종료.
		FinishAttack(ChargeRecoverySeconds);
	}
	BeginPawnOverlapGraceCheck();
}

void APDBigOne::RestoreChargeMovement()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->MaxWalkSpeed = SavedMaxWalkSpeed * GetMoveSpeedScale();
	Movement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
}

void APDBigOne::StopCharge()
{
	NextChargeTime = 0.0f;
	NextChargeRetryTime = 0.0f;
	if (!bCharging) return;
	bCharging = false;
	SetActorTickEnabled(false);
	RestoreChargeMovement();
	// 사망은 체력 컴포넌트가 이동을 이미 멈췄다. 레이드 종료는 여기서 멈춘다.
	if (!IsDead()) GetCharacterMovement()->StopMovementImmediately();
}
