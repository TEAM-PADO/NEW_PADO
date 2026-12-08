// UPDOctoAttackComponent 구현 중 돌진(BigOne 돌진·겹침 완화를 옮겨 고침):
// 시작 조건·직선 경로 검사, 전조 뒤 고정 방향 구르기(코드 이동, 루트 이동 미적용), 구간 Sweep 피해(돌진당 1회),
// 종료 방식(정상·벽·경계/정지)별 회복, 연계 근접 예약, 돌진 중·후 플레이어 캡슐 차단 해제와 복원, 돌진 동작 연출, 벽 충돌 FX.
#include "PDOctoAttackComponent.h"

#include "PDOcto.h"
#include "PDOctoConfigData.h"
#include "PDOctoFX.h"
#include "PDOctoPhaseComponent.h"
#include "PADO/Character/PDCharacterBase.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/NavigationSystemBase.h"
#include "AI/Navigation/NavigationDataInterface.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Particles/ParticleSystemComponent.h"
#include "TimerManager.h"

namespace PDOctoChargeRules
{
	/** 출발 공간 검사에서 캡슐을 바닥 위로 살짝 띄워 바닥과의 접촉을 장애물로 세지 않는다. */
	constexpr float GroundClearance = 5.0f;
	/** 표적 캡슐 중심에서 아래로 지면을 찾는 거리. */
	constexpr float GroundSearchDepth = 500.0f;
	/** 사전 경로 검사에서 지면을 다시 찾는 수평 간격. */
	constexpr float PathCheckStep = 100.0f;
	/** 한 구간 안에서 걸을 수 있는 면을 넘어 이어서 검사하는 최대 횟수. */
	constexpr int32 SegmentSweepAttempts = 4;
	/** 남은 거리가 이 안이면 도착으로 본다. */
	constexpr float ArrivalTolerance = 50.0f;
	/** 감속 중: 남은 거리가 이 안이거나 속도가 이 아래면 멈춘다(도착 판정보다 작게 둬 끝까지 미끄러진다). */
	constexpr float BrakeArrivalTolerance = 5.0f;
	constexpr float MinBrakeSpeed = 20.0f;
	/** 돌진 종료 뒤 겹침 해소 확인 주기. */
	constexpr float OverlapGraceCheckInterval = 0.1f;
	/** 연계 예약 유효 시간. 돌진 상태가 끝나자마자 근접 상태가 시작하므로 짧게 둔다. */
	constexpr float ComboReserveSeconds = 1.0f;
	/** 구간 사이(다음 구간·반복)를 섞는 시간. */
	constexpr float ClipBlendSeconds = 0.1f;
	/** 단계 시작 뒤 이 시간이 지나 받은 참가자에게는 그 순간의 FX를 띄우지 않는다. */
	constexpr float LateFXSeconds = 0.3f;
	constexpr float ChargeBlendInSeconds = 0.15f;
	constexpr float ChargeBlendOutSeconds = 0.25f;
	constexpr float MinTimerSeconds = 0.001f;
	/** 재생 속도가 바뀌는 구간 동작(회전 가속·도약 비행)의 속도를 다시 맞추는 간격. */
	constexpr float ClipRateUpdateSeconds = 0.05f;
	/** 그때의 최소 재생 배율(꼭대기에서 멈칫해도 완전히 멈추지 않게). */
	constexpr float MinClipRate = 0.1f;
}

// ---------------------------------------------------------------------------
// 시작 조건·경로 검사

bool UPDOctoAttackComponent::CanStartCharge(const AActor* Target) const
{
	const APDOcto* Octo = GetOcto();
	const UWorld* World = GetWorld();
	if (!Octo || !World || !Octo->HasAuthority() || IsAttacking() || !Octo->IsAlive() || !IsValid(Target)) return false;
	const float Now = World->GetTimeSeconds();
	if (Now < NextChargeTime) return false;
	const UPDOctoConfigData& Config = GetConfig();
	const float Distance = Octo->GetSurfaceDistance2D(*Target);
	if (Distance < Config.ChargeMinRange || Distance > Config.ChargeMaxRange) return false;
	const UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	if (!Movement || !Movement->IsMovingOnGround()) return false;
	// 표적까지의 직선이 굴러갈 수 있어야 한다(D10).
	return IsChargePathClearCached(*Target);
}

bool UPDOctoAttackComponent::IsChargePathClearCached(const AActor& Target) const
{
	// 경로 검사는 비싸므로 표적별로 일정 간격마다만 다시 한다.
	const APDOcto* Octo = GetOcto();
	if (!Octo) return false;
	const float Now = GetWorld()->GetTimeSeconds();
	if (CachedChargePathTarget.Get() != &Target || Now >= NextChargePathCheckTime)
	{
		FVector Goal;
		bCachedChargePathClear = FindChargeTargetPoint(Target, Goal) && IsChargePathClear(Octo->GetActorLocation(), Goal);
		CachedChargePathTarget = &Target;
		NextChargePathCheckTime = Now + GetConfig().ChargePathCheckIntervalSeconds;
	}
	return bCachedChargePathClear;
}

bool UPDOctoAttackComponent::StartCharge(AActor* Target)
{
	if (!CanStartCharge(Target) || !IsEligibleTarget(Target)) return false;
	const UPDOctoConfigData& Config = GetConfig();
	PendingComboTarget.Reset();
	LastChargeEnd = EPDOctoChargeEnd::None;
	State.bCombo = false;
	BeginAttack(EPDOctoAttackType::Charge, Target, Config.ChargeWindupSeconds, Config.ChargeLockSeconds);
	return true;
}

bool UPDOctoAttackComponent::FindChargeTargetPoint(const AActor& Target, FVector& OutPoint) const
{
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const FVector Start = Target.GetActorLocation();
	FHitResult Hit;
	const APDOcto* Octo = GetOcto();
	if (!Octo || !GetWorld()->LineTraceSingleByChannel(Hit, Start, Start - FVector(0.0f, 0.0f, PDOctoChargeRules::GroundSearchDepth),
		Channel, Params, Responses)) return false;
	if (!Octo->GetCharacterMovement()->IsWalkable(Hit)) return false;
	// 수평 좌표는 표적 위치, 높이는 표적 아래 지면.
	OutPoint = FVector(Start.X, Start.Y, Hit.ImpactPoint.Z);
	return true;
}

void UPDOctoAttackComponent::GetObstacleQuery(ECollisionChannel& OutChannel, FCollisionQueryParams& OutParams,
	FCollisionResponseParams& OutResponses) const
{
	const APDOcto* Octo = GetOcto();
	const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	OutChannel = Capsule->GetCollisionObjectType();
	OutParams = FCollisionQueryParams(SCENE_QUERY_STAT(PDOctoCharge), false, Octo);
	OutResponses = FCollisionResponseParams(Capsule->GetCollisionResponseToChannels());
	// 차단 해제 중이어도 원래 Pawn 응답으로 검사한다. 플레이어·좀비가 아닌 Pawn은 장애물이다.
	OutResponses.CollisionResponse.SetResponse(ECC_Pawn, DefaultPawnResponse.GetValue());
	// 플레이어는 경로의 장애물로 보지 않는다(돌진은 플레이어를 통과한다).
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APawn* PlayerPawn = It->IsValid() ? It->Get()->GetPawn() : nullptr) OutParams.AddIgnoredActor(PlayerPawn);
	}
	// 좀비(천장 낙하 등)도 통과한다. 래그돌 중인 몸(메시)도 같은 액터라 함께 무시된다.
	for (TActorIterator<APDZombie> It(GetWorld()); It; ++It) OutParams.AddIgnoredActor(*It);
}

bool UPDOctoAttackComponent::IsChargePathClear(const FVector& StartCenter, const FVector& Goal) const
{
	const APDOcto* Octo = GetOcto();
	const UCharacterMovementComponent* Movement = Octo ? Octo->GetCharacterMovement() : nullptr;
	// 출발 바닥과 활동 구역.
	if (!Movement || !Movement->IsMovingOnGround() || !Octo->IsInsideArena(StartCenter) || !Octo->IsInsideArena(Goal)) return false;

	const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	// 도착점이 NavMesh와 가까운지만 확인한다. 직선 전체가 NavMesh 경로일 필요는 없다. 범위는 옥토 캡슐 크기를 따른다.
	const INavigationDataInterface* NavData = FNavigationSystem::GetNavDataForActor(*Octo);
	FNavLocation Projected;
	if (!NavData || !NavData->ProjectPoint(Goal, Projected, FVector(FMath::Max(100.0f, Radius), FMath::Max(100.0f, Radius),
		FMath::Max(150.0f, HalfHeight)))) return false;

	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const FCollisionShape Shape = Capsule->GetCollisionShape();

	// 출발 공간: 지금 옥토 캡슐이 이미 장애물과 겹쳐 있으면 출발할 수 없다.
	const FVector GroundLift(0.0f, 0.0f, PDOctoChargeRules::GroundClearance);
	if (GetWorld()->OverlapBlockingTestByChannel(StartCenter + GroundLift, FQuat::Identity, Channel, Shape, Params, Responses)) return false;

	// 직선 전 구간: 짧은 구간마다 지면을 찾아 걷기 이동처럼 높이를 이어 간다. 경사·계단은 통과,
	// 걸을 수 없는 면(벽)이나 걸어서 내려갈 수 없는 낭떠러지에서만 막힌 것으로 본다.
	const float StepHeight = Movement->MaxStepHeight;
	const FVector StepLift(0.0f, 0.0f, StepHeight + PDOctoChargeRules::GroundClearance);
	const FVector Direction = (Goal - StartCenter).GetSafeNormal2D();
	const float TotalDistance = FVector::Dist2D(StartCenter, Goal);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(TotalDistance / PDOctoChargeRules::PathCheckStep));
	// 걸을 수 있는 가장 가파른 경사에서 수평 1cm당 높이 변화.
	const float WalkableZ = FMath::Clamp(Movement->GetWalkableFloorZ(), KINDA_SMALL_NUMBER, 1.0f);
	const float MaxSlopeRisePerUnit = FMath::Sqrt(1.0f - WalkableZ * WalkableZ) / WalkableZ;

	// 한 구간을 옥토 캡슐로 검사한다. 걸을 수 있는 면에 먼저 닿으면 그 위로 한 걸음 올라 나머지를 이어서 검사한다.
	auto IsSegmentClear = [&](FVector From, const FVector& To)
	{
		for (int32 Attempt = 0; Attempt < PDOctoChargeRules::SegmentSweepAttempts; ++Attempt)
		{
			FHitResult Hit;
			if (!GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, Channel, Shape, Params, Responses)) return true;
			if (!Movement->IsWalkable(Hit)) return false;
			From = Hit.Location + FVector(0.0f, 0.0f, StepHeight);
		}
		// 걸을 수 있는 면이 계속 앞을 막으면 넘을 수 있는지 확신할 수 없으므로 막힌 것으로 본다.
		return false;
	};

	FVector Previous = StartCenter;
	float PreviousDistance = 0.0f;
	for (int32 Index = 1; Index <= Steps; ++Index)
	{
		const float Distance = FMath::Min(Index * PDOctoChargeRules::PathCheckStep, TotalDistance);
		const FVector SampleXY = StartCenter + Direction * Distance;
		const float PreviousBottomZ = Previous.Z - HalfHeight;
		const float HeightRange = StepHeight + (Distance - PreviousDistance) * MaxSlopeRisePerUnit + PDOctoChargeRules::GroundClearance;
		FHitResult GroundHit;
		if (!GetWorld()->LineTraceSingleByChannel(GroundHit, FVector(SampleXY.X, SampleXY.Y, PreviousBottomZ + HeightRange),
			FVector(SampleXY.X, SampleXY.Y, PreviousBottomZ - HeightRange), Channel, Params, Responses) || !Movement->IsWalkable(GroundHit))
		{
			return false;
		}
		// 한 걸음보다 많이 내려가면 구간 중간의 지면이 양 끝 높이 중간 근처(경사)인지, 한쪽에 붙어 있는지(낭떠러지) 본다.
		const float GroundZ = GroundHit.ImpactPoint.Z;
		if (PreviousBottomZ - GroundZ > StepHeight)
		{
			const FVector MidXY = StartCenter + Direction * ((PreviousDistance + Distance) * 0.5f);
			FHitResult MidHit;
			if (!GetWorld()->LineTraceSingleByChannel(MidHit, FVector(MidXY.X, MidXY.Y, PreviousBottomZ + PDOctoChargeRules::GroundClearance),
				FVector(MidXY.X, MidXY.Y, GroundZ - PDOctoChargeRules::GroundClearance), Channel, Params, Responses) ||
				!Movement->IsWalkable(MidHit) || FMath::Abs(MidHit.ImpactPoint.Z - (PreviousBottomZ + GroundZ) * 0.5f) > StepHeight)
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

bool UPDOctoAttackComponent::IsChargeWallHit(const FHitResult& Hit) const
{
	// 걸을 수 있는 바닥·경사는 벽이 아니다. 플레이어와 좀비는 장애물이 아니다.
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Hit.bBlockingHit || Octo->GetCharacterMovement()->IsWalkable(Hit)) return false;
	const APawn* HitPawn = Cast<APawn>(Hit.GetActor());
	return !(HitPawn && (HitPawn->IsPlayerControlled() || HitPawn->IsA<APDZombie>()));
}

bool UPDOctoAttackComponent::IsChargeBlockedAhead(const float StepDistance) const
{
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const APDOcto* Octo = GetOcto();
	const FVector StepLift(0.0f, 0.0f, Octo->GetCharacterMovement()->MaxStepHeight + PDOctoChargeRules::GroundClearance);
	const FVector Start = Octo->GetActorLocation() + StepLift;
	const FVector End = Start + GetStrikeDirection() * StepDistance;
	FHitResult Hit;
	return GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, Channel,
		Octo->GetCapsuleComponent()->GetCollisionShape(), Params, Responses) && IsChargeWallHit(Hit);
}

// ---------------------------------------------------------------------------
// 구르기·피해·종료 (서버)

void UPDOctoAttackComponent::BeginChargeSpinUp()
{
	// 제자리 회전 가속(실행 0단계): 이동·피해 없이 구르기 동작만 점점 빨라진다. 방향은 전조 끝에 이미 고정됐다.
	SetPhase(EPDOctoAttackPhase::Execute, 0);
	GetWorld()->GetTimerManager().SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase,
		FMath::Max(GetConfig().ChargeSpinUpSeconds, PDOctoChargeRules::MinTimerSeconds), false);
}

void UPDOctoAttackComponent::BeginChargeMove()
{
	APDOcto* Octo = GetOcto();
	UCharacterMovementComponent* Movement = Octo ? Octo->GetCharacterMovement() : nullptr;
	if (!Movement) return;
	const UPDOctoConfigData& Config = GetConfig();
	ChargeStartCenter = Octo->GetActorLocation();
	ChargeLastSweepCenter = ChargeStartCenter;
	ChargeElapsed = 0.0f;
	ChargeTimeoutSeconds = Config.ChargeDistance / FMath::Max(Config.ChargeSpeed, 1.0f) + Config.ChargeTimeoutPaddingSeconds;
	bChargeWallBlocked = false;
	ChargeWallHitCenter = ChargeStartCenter;
	StrikeHits.Reset();
	// 걷기 이동으로 고정 방향만 간다(몸 회전은 이 컴포넌트가 맡고 있다). 속도는 끝날 때 되돌린다.
	SavedMaxWalkSpeed = Movement->MaxWalkSpeed;
	Movement->MaxWalkSpeed = Config.ChargeSpeed;
	// 회전 가속 뒤 바로 최고 속도로 튀어 나간다(걷기 가속으로 천천히 붙지 않게).
	SavedMaxAcceleration = Movement->MaxAcceleration;
	Movement->MaxAcceleration = FMath::Max(Movement->MaxAcceleration, Config.ChargeAcceleration);
	bCharging = true;
	// 플레이어 캡슐을 막지 않는다(벽·지형 충돌은 유지). 피해는 별도 Sweep으로 판정한다(D07).
	SetPawnOverlapGrace(true);
	SetPhase(EPDOctoAttackPhase::Execute, 1);
	// 출발 위치에 이미 겹친 플레이어도 맞는다.
	ApplyChargeDamage(ChargeStartCenter, ChargeStartCenter);
}

void UPDOctoAttackComponent::UpdateCharge(const float DeltaSeconds)
{
	APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->IsAlive()) return;
	const UPDOctoConfigData& Config = GetConfig();

	// 고정 직선 기준의 진행 거리와 옆 방향 이탈.
	const FVector Current = Octo->GetActorLocation();
	const FVector Direction = GetStrikeDirection();
	FVector Offset = Current - ChargeStartCenter;
	Offset.Z = 0.0f;
	const float Progress = FVector::DotProduct(Offset, Direction);
	const float Lateral = (Offset - Direction * Progress).Size2D();
	const float Remaining = Config.ChargeDistance - Progress;

	// 지난 갱신 이후 고정 직선 위에서 실제로 지나간 구간에만 피해를 준다.
	// 벽에 부딪혔으면 충돌 순간 위치까지, 옆으로 밀렸으면 고정 직선에 투영한 위치까지만 검사한다.
	FVector DamageEnd = Current;
	if (bChargeWallBlocked)
	{
		DamageEnd = ChargeWallHitCenter;
	}
	else if (Lateral > Config.ChargeMaxLateralDeviation)
	{
		DamageEnd = ChargeStartCenter + Direction * FMath::Clamp(Progress, 0.0f, Config.ChargeDistance);
		DamageEnd.Z = Current.Z;
	}
	ApplyChargeDamage(ChargeLastSweepCenter, DamageEnd);
	ChargeLastSweepCenter = DamageEnd;
	if (bChargeBraking)
	{
		UpdateChargeBrake(DeltaSeconds, Remaining, Lateral);
		return;
	}
	ChargeElapsed += DeltaSeconds;

	if (Remaining <= PDOctoChargeRules::ArrivalTolerance)
	{
		EndCharge(EPDOctoChargeEnd::Arrived);
		return;
	}
	// 벽 충돌 알림이나 벽을 따라 미끄러진 흔적이 있으면 벽 충돌로 끝낸다(긴 회복).
	if (bChargeWallBlocked || Lateral > Config.ChargeMaxLateralDeviation)
	{
		EndCharge(EPDOctoChargeEnd::Wall);
		return;
	}
	// 벽이 아닌데도 움직이지 못해 시간을 넘기면 정지로 끝낸다(일반 회복).
	if (ChargeElapsed > ChargeTimeoutSeconds)
	{
		EndCharge(EPDOctoChargeEnd::Halted);
		return;
	}
	// 종료점이 감속 거리 안에 들어오면 정지 동작을 시작하며 미끄러져 멈춘다(관성).
	if (Config.ChargeBrakeSeconds > 0.0f && Remaining <= Config.ChargeSpeed * Config.ChargeBrakeSeconds * 0.5f)
	{
		BeginChargeBrake(Remaining);
		return;
	}
	const float Speed = FMath::Max(Octo->GetCharacterMovement()->Velocity.Size2D(), Config.ChargeSpeed);
	const float StepDistance = FMath::Min(Speed * DeltaSeconds, Remaining);
	// 이번 갱신 뒤 위치가 아레나 밖이면 경계에서 멈춘다(일반 회복, 연계 없음).
	if (!Octo->IsInsideArena(Current + Direction * StepDistance))
	{
		EndCharge(EPDOctoChargeEnd::Halted);
		return;
	}
	// 이번 갱신의 예상 이동 구간에 벽이 있으면 움직이기 전에 벽 충돌로 끝낸다.
	if (IsChargeBlockedAhead(StepDistance))
	{
		EndCharge(EPDOctoChargeEnd::Wall);
		return;
	}
	// 종료점을 지나치지 않도록 남은 거리만큼만 속도를 요청한다.
	const float RequestedSpeed = FMath::Min(Config.ChargeSpeed, Remaining / FMath::Max(DeltaSeconds, KINDA_SMALL_NUMBER));
	Octo->GetCharacterMovement()->RequestDirectMove(Direction * RequestedSpeed, false);
}

void UPDOctoAttackComponent::NotifyMoveBlocked(const FHitResult& Impact)
{
	// 보조 신호. 엔진은 같은 이동 안에서 벽을 따라 미끄러질 수 있으므로 옆 이탈 검사와 함께 쓴다.
	// 미끄러지기 전 첫 충돌 순간의 캡슐 중심을 피해 판정 끝점으로 쓴다.
	const APDOcto* Octo = GetOcto();
	if (Octo && Octo->HasAuthority() && bCharging && !bChargeWallBlocked && IsChargeWallHit(Impact))
	{
		bChargeWallBlocked = true;
		ChargeWallHitCenter = Impact.Location;
	}
}

void UPDOctoAttackComponent::ApplyChargeDamage(const FVector& From, const FVector& To)
{
	APDOcto* Octo = GetOcto();
	if (!Octo) return;
	const FCollisionShape Shape = Octo->GetCapsuleComponent()->GetCollisionShape();
	const FCollisionObjectQueryParams PawnQuery(ECC_Pawn);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoChargeDamage), false, Octo);
#if ENABLE_DRAW_DEBUG
	if (IsStrikeDebugEnabled())
	{
		// 이번 이동 구간을 쓸고 간 캡슐(끝 위치)과 구간 선.
		const UCapsuleComponent* DebugCapsule = Octo->GetCapsuleComponent();
		DrawDebugCapsule(GetWorld(), To, DebugCapsule->GetScaledCapsuleHalfHeight(), DebugCapsule->GetScaledCapsuleRadius(), FQuat::Identity, FColor::Red, false, 2.0f);
		DrawDebugLine(GetWorld(), From, To, FColor::Red, false, 2.0f, 0, 3.0f);
	}
#endif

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

	// 한 돌진에서 플레이어마다 최대 한 번만 피해를 준다. 기절자도 피해를 받는다(D06).
	const FPDOctoStrikeEffect& Effect = GetConfig().ChargeEffect;
	for (AActor* HitActor : HitActors)
	{
		APDCharacterBase* Candidate = Cast<APDCharacterBase>(HitActor);
		if (!Candidate || !Candidate->IsPlayerControlled() || Candidate->IsDead()) continue;
		const TObjectKey<AActor> Key(Candidate);
		if (StrikeHits.Contains(Key)) continue;
		StrikeHits.Add(Key);
		ApplyStrikeEffect(*Candidate, Effect, Octo->GetActorLocation());
	}
}

void UPDOctoAttackComponent::EndCharge(const EPDOctoChargeEnd End)
{
	StopChargeMovement();
	LastChargeEnd = End;
	State.ChargeEnd = End;
	SetPhase(EPDOctoAttackPhase::Recovery, 0);
	const UPDOctoConfigData& Config = GetConfig();
	const float Recovery = End == EPDOctoChargeEnd::Arrived ? Config.ChargeArrivedRecoverySeconds
		: End == EPDOctoChargeEnd::Wall ? Config.ChargeWallRecoverySeconds
		: Config.ChargeHaltedRecoverySeconds;
	GetWorld()->GetTimerManager().SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase,
		FMath::Max(Recovery, 0.001f), false);
	// 겹친 플레이어가 빠질 때까지 차단 해제를 유지하고, 빠지면 복원한다.
	BeginPawnOverlapGraceCheck();
}

void UPDOctoAttackComponent::BeginChargeBrake(const float RemainingDistance)
{
	const APDOcto* Octo = GetOcto();
	const UPDOctoConfigData& Config = GetConfig();
	// 지금 속도에서 남은 거리를 일정하게 감속하면 걸리는 시간(거리 = 속도 × 시간 ÷ 2). 출발 직후처럼 느리면 감속 시간의 두 배까지만 쓴다.
	const float Speed = FMath::Clamp(static_cast<float>(Octo->GetCharacterMovement()->Velocity.Size2D()), 1.0f, Config.ChargeSpeed);
	ChargeBrakeStartSpeed = Speed;
	ChargeBrakeDuration = FMath::Min(2.0f * FMath::Max(RemainingDistance, 0.0f) / Speed, Config.ChargeBrakeSeconds * 2.0f);
	ChargeBrakeElapsed = 0.0f;
	bChargeBraking = true;
	// 정상 종료로 회복(정지 동작)에 들어간다. 회복은 멈춘 뒤부터 정상 종료 회복 시간만큼 이어진다. 이동·피해는 bCharging으로 계속 갱신한다.
	LastChargeEnd = EPDOctoChargeEnd::Arrived;
	State.ChargeEnd = EPDOctoChargeEnd::Arrived;
	SetPhase(EPDOctoAttackPhase::Recovery, 0);
	GetWorld()->GetTimerManager().SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase,
		FMath::Max(ChargeBrakeDuration + Config.ChargeArrivedRecoverySeconds, 0.001f), false);
}

void UPDOctoAttackComponent::UpdateChargeBrake(const float DeltaSeconds, const float RemainingDistance, const float Lateral)
{
	APDOcto* Octo = GetOcto();
	const UPDOctoConfigData& Config = GetConfig();
	ChargeBrakeElapsed += DeltaSeconds;
	const float Speed = ChargeBrakeStartSpeed * (1.0f - ChargeBrakeElapsed / FMath::Max(ChargeBrakeDuration, KINDA_SMALL_NUMBER));
	// 다 멈췄거나 종료점에 닿았거나 벽에 막혔으면 그 자리에서 멈춘다(회복 종류는 정상 종료 그대로).
	if (Speed <= PDOctoChargeRules::MinBrakeSpeed || RemainingDistance <= PDOctoChargeRules::BrakeArrivalTolerance
		|| bChargeWallBlocked || Lateral > Config.ChargeMaxLateralDeviation)
	{
		StopChargeMovement();
		BeginPawnOverlapGraceCheck();
		return;
	}
	const FVector Direction = GetStrikeDirection();
	const float StepDistance = FMath::Min(Speed * DeltaSeconds, RemainingDistance);
	if (!Octo->IsInsideArena(Octo->GetActorLocation() + Direction * StepDistance) || IsChargeBlockedAhead(StepDistance))
	{
		StopChargeMovement();
		BeginPawnOverlapGraceCheck();
		return;
	}
	const float RequestedSpeed = FMath::Min(Speed, RemainingDistance / FMath::Max(DeltaSeconds, KINDA_SMALL_NUMBER));
	Octo->GetCharacterMovement()->RequestDirectMove(Direction * RequestedSpeed, false);
}

void UPDOctoAttackComponent::StopChargeMovement()
{
	bCharging = false;
	bChargeBraking = false;
	RestoreMoveSettings();
	if (const APDOcto* Octo = GetOcto(); Octo && Octo->IsAlive() && Octo->GetCharacterMovement()) Octo->GetCharacterMovement()->StopMovementImmediately();
}

void UPDOctoAttackComponent::RestoreMoveSettings()
{
	const APDOcto* Octo = GetOcto();
	if (UCharacterMovementComponent* Movement = Octo ? Octo->GetCharacterMovement() : nullptr)
	{
		if (SavedMaxWalkSpeed > 0.0f) Movement->MaxWalkSpeed = SavedMaxWalkSpeed;
		if (SavedMaxAcceleration > 0.0f) Movement->MaxAcceleration = SavedMaxAcceleration;
	}
	SavedMaxWalkSpeed = 0.0f;
	SavedMaxAcceleration = 0.0f;
}

bool UPDOctoAttackComponent::PrepareCombo()
{
	PendingComboTarget.Reset();
	// 변신이 예약됐으면 연계하지 않는다(돌진까지만 마무리하고 변신, D12).
	if (const APDOcto* Octo = GetOcto(); Octo && Octo->GetPhaseComponent() && Octo->GetPhaseComponent()->IsTransformPending()) return false;
	if (LastChargeEnd != EPDOctoChargeEnd::Arrived || LastResult != EPDOctoAttackResult::Completed) return false;
	AActor* Target = FindComboTarget();
	if (!Target) return false;
	PendingComboTarget = Target;
	PendingComboExpireTime = GetWorld()->GetTimeSeconds() + PDOctoChargeRules::ComboReserveSeconds;
	return true;
}

// ---------------------------------------------------------------------------
// 돌진 중·후 플레이어 캡슐 차단 해제

void UPDOctoAttackComponent::SetPawnOverlapGrace(const bool bEnable)
{
	if (bPawnOverlapGrace == bEnable) return;
	bPawnOverlapGrace = bEnable;
	ApplyPawnCollisionResponse();
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
}

void UPDOctoAttackComponent::ApplyPawnCollisionResponse()
{
	// 해제 중에도 Overlap으로 두어 겹침은 계속 감지하고, 막지만 않는다.
	if (const APDOcto* Octo = GetOcto())
	{
		Octo->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,
			bPawnOverlapGrace ? ECR_Overlap : DefaultPawnResponse.GetValue());
	}
}

void UPDOctoAttackComponent::OnRep_PawnOverlapGrace()
{
	ApplyPawnCollisionResponse();
}

void UPDOctoAttackComponent::BeginPawnOverlapGraceCheck()
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority() || !bPawnOverlapGrace) return;
	GetWorld()->GetTimerManager().SetTimer(OverlapGraceTimer, this, &ThisClass::CheckPawnOverlapGrace,
		PDOctoChargeRules::OverlapGraceCheckInterval, true);
	CheckPawnOverlapGrace();
}

void UPDOctoAttackComponent::CheckPawnOverlapGrace()
{
	const APDOcto* Octo = GetOcto();
	// 사망하면 이동과 캡슐 충돌이 꺼지므로 더 확인하지 않는다.
	if (!Octo || !Octo->IsAlive())
	{
		EndPawnOverlapGrace();
		return;
	}
	// 굴러가는 중·도움닫기 중·낙하 중에는 복원하지 않는다. 복원하면 플레이어가 몸에 막히거나 내려오면서 겹칠 수 있다.
	const UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	if (bCharging || bLeapRunningUp || (Movement && (Movement->IsFalling() || Movement->IsFlying()))) return;
	if (IsOverlappingAnyPlayer()) return;
	EndPawnOverlapGrace();
}

void UPDOctoAttackComponent::EndPawnOverlapGrace()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(OverlapGraceTimer);
	SetPawnOverlapGrace(false);
}

bool UPDOctoAttackComponent::IsOverlappingAnyPlayer() const
{
	// 캡슐의 충돌 응답과 관계없이 Pawn 오브젝트를 직접 질의한다.
	const APDOcto* Octo = GetOcto();
	if (!Octo) return false;
	const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoOverlapGrace), false, Octo);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Capsule->GetComponentLocation(), Capsule->GetComponentQuat(),
		FCollisionObjectQueryParams(ECC_Pawn), Capsule->GetCollisionShape(), Params);
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const APawn* Pawn = Cast<APawn>(Overlap.GetActor());
		if (Pawn && Pawn->IsPlayerControlled()) return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// 돌진 동작 연출 (모든 기기, 데디케이티드 서버 제외)

bool FPDOctoAnimClip::IsValidClip() const
{
	return IsValid(Montage) && !Section.IsNone() && Montage->GetSectionIndex(Section) != INDEX_NONE;
}

float FPDOctoAnimClip::GetStartSeconds() const
{
	if (!IsValidClip()) return 0.0f;
	float Start = 0.0f;
	float End = 0.0f;
	Montage->GetSectionStartAndEndTime(Montage->GetSectionIndex(Section), Start, End);
	return Start;
}

float FPDOctoAnimClip::GetEndSeconds() const
{
	if (!IsValidClip()) return 0.0f;
	float Start = 0.0f;
	float End = 0.0f;
	Montage->GetSectionStartAndEndTime(Montage->GetSectionIndex(Section), Start, End);
	return End;
}

void UPDOctoAttackComponent::PresentCharge(const float ElapsedSeconds)
{
	const UPDOctoConfigData& Config = GetConfig();
	switch (State.Phase)
	{
	case EPDOctoAttackPhase::Windup:
		PlayWindupClips(EClipSet::ChargeWindup, Config.ChargeWindupSeconds, ElapsedSeconds);
		// 전조 몸 FX: 전조 동안 몸에 붙인다(늦게 받은 참가자도 남은 전조 동안 본다). 단계가 바뀌면 PresentState가 끈다.
		if (APDOcto* Octo = GetOcto(); Octo && Octo->GetMesh() && !ChargeWindupFXComponent.IsValid())
		{
			USkeletalMeshComponent* Mesh = Octo->GetMesh();
			ChargeWindupFXComponent = PDOctoFX::SpawnAttached(Config.ChargeWindupFX.System, Mesh,
				Mesh->DoesSocketExist(Config.ChargeWindupFXSocket) ? Config.ChargeWindupFXSocket : NAME_None, Config.ChargeWindupFX.Scale);
		}
		if (const APDOcto* Octo = GetOcto(); Octo && ElapsedSeconds < PDOctoChargeRules::LateFXSeconds)
		{
			PlayOctoSounds(Config.ChargeWindupSounds, Octo->GetActorLocation(), Octo->GetRootComponent());
		}
		return;
	case EPDOctoAttackPhase::Execute:
	{
		// 구르기: 들어가는 구간 뒤 반복 구간을 돌진이 끝날 때까지 반복한다(이동은 코드가 한다).
		// 0단계(회전 가속)는 재생 속도가 시간에 따라 빨라지고, 1단계(돌진)는 그 끝 속도로 이어서 재생한다.
		float Rate = Config.ChargeRollRate;
		float Sequence = 0.0f;
		if (State.Step == 0)
		{
			GetChargeSpinUpPlayback(ElapsedSeconds, Rate, Sequence);
			PlayClips(EClipSet::ChargeRoll, Sequence, Rate);
			StartClipRateUpdates();
			return;
		}
		GetWorld()->GetTimerManager().ClearTimer(ClipRateTimer);
		GetChargeSpinUpPlayback(Config.ChargeSpinUpSeconds, Rate, Sequence);
		PlayClips(EClipSet::ChargeRoll, Sequence + ElapsedSeconds * Config.ChargeRollRate, Config.ChargeRollRate);
		// 출발 FX: 출발 순간 발밑 바닥(늦게 받은 참가자에게는 띄우지 않는다). 발자국은 돌진하는 동안 일정 간격으로 띄운다.
		if (const APDOcto* Octo = GetOcto(); Octo && ElapsedSeconds < PDOctoChargeRules::LateFXSeconds)
		{
			PDOctoFX::SpawnAtLocation(this, Config.ChargeStartFX.System, FindFXGround(Octo->GetActorLocation()),
				FRotator(0.0f, GetStrikeDirection().Rotation().Yaw, 0.0f), Config.ChargeStartFX.Scale);
			PDOctoFX::PlayCameraShake(this, Config.ChargeStartShake, Octo->GetActorLocation());
			PlayOctoSounds(Config.ChargeStartSounds, Octo->GetActorLocation(), Octo->GetRootComponent());
		}
		// 달리는 진동: 일정 간격으로 옥토 위치 기준 흔들림(가까이 지나갈수록 세다).
		if (Config.ChargeRunShake.Shake && GetWorld()->GetNetMode() != NM_DedicatedServer)
		{
			const float Interval = FMath::Max(Config.ChargeRunShakeIntervalSeconds, 0.05f);
			GetWorld()->GetTimerManager().SetTimer(ChargeRunShakeTimer, this, &ThisClass::PlayChargeRunShake, Interval, true, Interval);
		}
		if ((Config.ChargeFootstepFX.System || !Config.ChargeFootstepSounds.IsEmpty()) && GetWorld()->GetNetMode() != NM_DedicatedServer)
		{
			ChargeFootstepIndex = 0;
			GetWorld()->GetTimerManager().SetTimer(ChargeFootstepTimer, this, &ThisClass::SpawnChargeFootstep,
				FMath::Max(Config.ChargeFootstepIntervalSeconds, 0.03f), true, 0.0f);
		}
		return;
	}
	case EPDOctoAttackPhase::Recovery:
	{
		// 벽 충돌은 쓰러짐·기절, 정상 종료·경계 도달·정지는 멈춤. 동작이 없으면 구르기를 끊고 기본 자세로 돌아간다.
		// 벽 충돌 FX: 부딪힌 순간 정면 바닥(캡슐 앞). 늦게 받은 참가자에게는 지난 충돌을 다시 띄우지 않는다.
		const APDOcto* Octo = GetOcto();
		if (State.ChargeEnd == EPDOctoChargeEnd::Wall && Config.ChargeWallFX && Octo && ElapsedSeconds < PDOctoChargeRules::LateFXSeconds)
		{
			const FVector Direction = GetStrikeDirection();
			const FVector Front = Octo->GetActorLocation() + Direction * Octo->GetCapsuleComponent()->GetScaledCapsuleRadius();
			SpawnFX(Config.ChargeWallFX, FindFXGround(Front),
				FRotator(0.0f, Direction.Rotation().Yaw, 0.0f), Config.ChargeWallFXScale);
		}
		if (State.ChargeEnd == EPDOctoChargeEnd::Wall && Octo && ElapsedSeconds < PDOctoChargeRules::LateFXSeconds)
		{
			PDOctoFX::PlayCameraShake(this, Config.ChargeWallShake, Octo->GetActorLocation());
			PlayOctoSounds(Config.ChargeWallSounds, Octo->GetActorLocation());
		}
		PlayClips(State.ChargeEnd == EPDOctoChargeEnd::Wall ? EClipSet::ChargeWall : EClipSet::ChargeStop, ElapsedSeconds, 1.0f);
		return;
	}
	default:
		return;
	}
}

void UPDOctoAttackComponent::StopChargeWindupFX()
{
	// 끄면 남은 입자만 마저 재생하고 정리된다.
	if (UFXSystemComponent* FX = ChargeWindupFXComponent.Get()) FX->Deactivate();
	ChargeWindupFXComponent.Reset();
}

void UPDOctoAttackComponent::PlayChargeRunShake()
{
	UWorld* World = GetWorld();
	const APDOcto* Octo = GetOcto();
	if (!World) return;
	// 돌진(실행 1단계)이 끝났으면 멈춘다.
	if (!Octo || State.Type != EPDOctoAttackType::Charge || State.Phase != EPDOctoAttackPhase::Execute || State.Step != 1)
	{
		World->GetTimerManager().ClearTimer(ChargeRunShakeTimer);
		return;
	}
	PDOctoFX::PlayCameraShake(this, GetConfig().ChargeRunShake, Octo->GetActorLocation());
}

void UPDOctoAttackComponent::SpawnChargeFootstep()
{
	UWorld* World = GetWorld();
	const APDOcto* Octo = GetOcto();
	if (!World) return;
	// 돌진(실행 1단계)이 끝났으면 멈춘다(벽 충돌·정지·취소·사망 모두 단계가 바뀐다).
	if (!Octo || State.Type != EPDOctoAttackType::Charge || State.Phase != EPDOctoAttackPhase::Execute || State.Step != 1)
	{
		World->GetTimerManager().ClearTimer(ChargeFootstepTimer);
		return;
	}
	const UPDOctoConfigData& Config = GetConfig();
	// 손발 뼈를 차례로 돌며 그 아래 바닥에 띄운다. 뼈가 없으면 발밑 중앙.
	FVector Point = Octo->GetActorLocation();
	const USkeletalMeshComponent* Mesh = Octo->GetMesh();
	if (!Config.ChargeFootstepBones.IsEmpty() && Mesh)
	{
		const FName Bone = Config.ChargeFootstepBones[ChargeFootstepIndex % Config.ChargeFootstepBones.Num()];
		if (Mesh->DoesSocketExist(Bone)) Point = Mesh->GetSocketLocation(Bone);
	}
	++ChargeFootstepIndex;
	const FVector Ground = FindFXGround(Point);
	PDOctoFX::SpawnAtLocation(this, Config.ChargeFootstepFX.System, Ground,
		FRotator(0.0f, GetStrikeDirection().Rotation().Yaw, 0.0f), Config.ChargeFootstepFX.Scale);
	PlayOctoSounds(Config.ChargeFootstepSounds, Ground);
}

// ---------------------------------------------------------------------------
// 구간 목록 동작 재생 (돌진·도약 공용, 모든 기기, 데디케이티드 서버 제외)

void UPDOctoAttackComponent::PlayWindupClips(const EClipSet ClipSet, const float WindupSeconds, const float ElapsedSeconds)
{
	// 전조 구간 목록 전체를 전조 시간에 맞춰 늘이거나 줄여 재생한다.
	const float Total = GetClipsLength(ClipSet);
	if (Total <= 0.0f) return;
	const float Rate = Total / FMath::Max(WindupSeconds, 0.05f);
	PlayClips(ClipSet, ElapsedSeconds * Rate, Rate);
}

float UPDOctoAttackComponent::GetClipsLength(const EClipSet ClipSet) const
{
	float Total = 0.0f;
	if (const TArray<FPDOctoAnimClip>* Clips = GetClips(ClipSet))
	{
		for (const FPDOctoAnimClip& Clip : *Clips) Total += Clip.GetLength();
	}
	return Total;
}

void UPDOctoAttackComponent::GetLeapFlightClipPlayback(const float TimeRatio, float& OutSequenceSeconds, float& OutRate) const
{
	const UPDOctoConfigData& Config = GetConfig();
	const float FlightSeconds = FMath::Max(Config.LeapFlightSeconds, 0.1f);
	float ProgressRate = 1.0f;
	const float Progress = GetLeapFlightProgress(TimeRatio, &ProgressRate);
	// 포물선 진행 비율이 1초에 늘어나는 양.
	const float ProgressPerSecond = ProgressRate / FlightSeconds;
	const TArray<FPDOctoAnimClip>& Clips = Config.LeapFlightClips;
	const int32 Unfurl = Config.LeapUnfurlClipIndex;
	if (Unfurl <= 0 || Unfurl >= Clips.Num())
	{
		// 자세 풀기 구간이 없으면 목록 전체를 비행 시간에 맞춘다(목록이 비면 원래 속도).
		const float Total = GetClipsLength(EClipSet::LeapFlight);
		const float Length = Total > 0.0f ? Total : FlightSeconds;
		OutSequenceSeconds = Progress * Length;
		OutRate = ProgressPerSecond * Length;
		return;
	}
	// 앞(구르기)은 비행 시작~자세 풀기 시점, 뒤(자세 풀기)는 거기서 착지까지에 맞춘다. 마지막 반복 구간은 착지까지 버티는 자세라 맞추지 않는다.
	float RollLength = 0.0f;
	float UnfurlLength = 0.0f;
	for (int32 Index = 0; Index < Clips.Num(); ++Index)
	{
		if (Index < Unfurl) RollLength += Clips[Index].GetLength();
		else if (!(Index == Clips.Num() - 1 && Clips[Index].bLoop)) UnfurlLength += Clips[Index].GetLength();
	}
	const float Split = FMath::Clamp(Config.LeapUnfurlProgress, 0.05f, 0.95f);
	if (Progress < Split)
	{
		OutSequenceSeconds = Progress / Split * RollLength;
		OutRate = ProgressPerSecond * RollLength / Split;
		return;
	}
	OutSequenceSeconds = RollLength + (Progress - Split) / (1.0f - Split) * UnfurlLength;
	OutRate = ProgressPerSecond * UnfurlLength / (1.0f - Split);
}

const TArray<FPDOctoAnimClip>* UPDOctoAttackComponent::GetClips(const EClipSet ClipSet) const
{
	const UPDOctoConfigData& Config = GetConfig();
	switch (ClipSet)
	{
	case EClipSet::ChargeWindup: return &Config.ChargeWindupClips;
	case EClipSet::ChargeRoll: return &Config.ChargeRollClips;
	case EClipSet::ChargeStop: return &Config.ChargeStopClips;
	case EClipSet::ChargeWall: return &Config.ChargeWallClips;
	case EClipSet::LeapWindup: return &Config.LeapWindupClips;
	case EClipSet::LeapRunUp: return &Config.LeapRunUpClips;
	case EClipSet::LeapFlight: return &Config.LeapFlightClips;
	case EClipSet::LeapLand: return &Config.LeapLandClips;
	case EClipSet::LeapFall: return &Config.LeapFallClips;
	case EClipSet::LeapFail: return &Config.LeapFailClips;
	case EClipSet::ThrowSlam: return &Config.ThrowSlamClips;
	case EClipSet::ThrowRise: return &Config.ThrowRiseClips;
	case EClipSet::ThrowGrab: return &Config.ThrowGrabClips;
	case EClipSet::ThrowAim: return &Config.ThrowAimClips;
	case EClipSet::ThrowFollow: return &Config.ThrowFollowClips;
	case EClipSet::ThrowTaunt: return &Config.ThrowTauntClips;
	case EClipSet::ThrowRecovery: return &Config.ThrowRecoveryClips;
	case EClipSet::Transform: return &Config.TransformClips;
	default: return nullptr;
	}
}

void UPDOctoAttackComponent::PlayClips(const EClipSet ClipSet, float SequenceSeconds, const float PlayRate)
{
	const TArray<FPDOctoAnimClip>* Clips = GetClips(ClipSet);
	if (!Clips || PlayRate <= 0.0f) return;
	// 늦게 받은 참가자는 흐른 만큼 앞선 구간·위치에서 시작한다. 마지막 반복 구간은 반복 위치로 맞춘다.
	for (int32 Index = 0; Index < Clips->Num(); ++Index)
	{
		const FPDOctoAnimClip& Clip = (*Clips)[Index];
		const float Length = Clip.GetLength();
		if (Length <= 0.0f) continue;
		const bool bLoopClip = Clip.bLoop && Index == Clips->Num() - 1;
		if (SequenceSeconds < Length || bLoopClip)
		{
			PlayClip(State.AttackId, State.Phase, State.Step, ClipSet, Index,
				bLoopClip ? FMath::Fmod(SequenceSeconds, Length) : SequenceSeconds, PlayRate);
			return;
		}
		SequenceSeconds -= Length;
	}
	// 재생할 구간이 없거나(목록이 비었음) 이미 다 지났으면 이전 단계 동작을 끊고 기본 자세로 돌아간다.
	StopAttackAnim(PDOctoChargeRules::ChargeBlendOutSeconds);
}

void UPDOctoAttackComponent::PlayClip(const uint8 AttackId, const EPDOctoAttackPhase Phase, const uint8 Step, const EClipSet ClipSet,
	const int32 Index, const float OffsetSeconds, const float PlayRate)
{
	// 예약된 다음 구간이면 공격이 끝나거나 다음 단계·순번으로 넘어갔을 때 재생하지 않는다.
	if (State.AttackId != AttackId || State.Phase != Phase || State.Step != Step || State.Type == EPDOctoAttackType::None) return;
	const TArray<FPDOctoAnimClip>* Clips = GetClips(ClipSet);
	const APDOcto* Octo = GetOcto();
	UAnimInstance* AnimInstance = Octo && Octo->GetMesh() ? Octo->GetMesh()->GetAnimInstance() : nullptr;
	if (!Clips || !Clips->IsValidIndex(Index) || !AnimInstance || PlayRate <= 0.0f) return;
	const FPDOctoAnimClip& Clip = (*Clips)[Index];
	const float Length = Clip.GetLength();
	if (Length <= 0.0f || OffsetSeconds >= Length) return;
	// 섹션 시작 + 지난 시간부터 재생한다. 같은 슬롯의 이전 구간(또는 이전 단계 동작)은 새 구간의 블렌드 인 동안 섞이며 빠진다.
	// 섹션 끝에서 다음 섹션으로 흘러가지 않게 끊는다(다음 구간·반복·멈춤은 아래 예약이 정한다).
	float BlendIn = Clip.BlendInSeconds >= 0.0f ? Clip.BlendInSeconds
		: Index == 0 && OffsetSeconds <= 0.0f ? PDOctoChargeRules::ChargeBlendInSeconds : PDOctoChargeRules::ClipBlendSeconds;
	// 앞 구간이 더 길게 섞여 나가도록 정했으면 그 시간으로 섞는다(같은 구간의 반복은 제외).
	const bool bSameClip = ActiveMontage.IsValid() && ActiveClipSet == ClipSet && ActiveClipIndex == Index;
	if (ActiveMontage.IsValid() && !bSameClip) BlendIn = FMath::Max(BlendIn, ActiveClipBlendOutSeconds);
	const bool bLast = Index == Clips->Num() - 1;
	FMontageBlendSettings BlendSettings;
	BlendSettings.Blend.BlendTime = BlendIn;
	AnimInstance->Montage_PlayWithBlendSettings(Clip.Montage, BlendSettings, PlayRate, EMontagePlayReturnType::MontageLength,
		Clip.GetStartSeconds() + OffsetSeconds, true);
	AnimInstance->Montage_SetNextSection(Clip.Section, NAME_None, Clip.Montage);
	ActiveMontage = Clip.Montage;
	ActiveClipIndex = Index;
	ActiveClipSet = ClipSet;
	ActiveClipBlendOutSeconds = Clip.BlendOutSeconds;

	// 구간이 끝날 때: 마지막 반복 구간이면 처음부터 다시, 다음 구간이 있으면 이어서, 마지막 구간이면 기본 자세로 되돌린다.
	const float Remaining = (Length - OffsetSeconds) / PlayRate;
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (bLast && Clip.bLoop)
	{
		Timers.SetTimer(AnimStartTimer, FTimerDelegate::CreateUObject(this, &ThisClass::PlayClip,
			AttackId, Phase, Step, ClipSet, Index, 0.0f, PlayRate), Remaining, false);
	}
	else if (!bLast)
	{
		Timers.SetTimer(AnimStartTimer, FTimerDelegate::CreateUObject(this, &ThisClass::PlayClip,
			AttackId, Phase, Step, ClipSet, Index + 1, 0.0f, PlayRate), Remaining, false);
	}
	else
	{
		// 섹션은 끝에서 그 자세로 멈추므로(자동 블렌드 아웃을 끈 몽타주) 끝에서 기본 자세로 되돌린다.
		Timers.SetTimer(AnimStartTimer, FTimerDelegate::CreateUObject(this, &ThisClass::StopClip,
			AttackId, Phase, Step), Remaining, false);
	}
}

void UPDOctoAttackComponent::StopClip(const uint8 AttackId, const EPDOctoAttackPhase Phase, const uint8 Step)
{
	if (State.AttackId != AttackId || State.Phase != Phase || State.Step != Step) return;
	StopAttackAnim(PDOctoChargeRules::ChargeBlendOutSeconds);
}

// ---------------------------------------------------------------------------
// 재생 속도가 바뀌는 구간 동작: 돌진 회전 가속·도약 비행 (모든 기기, 데디케이티드 서버 제외)

void UPDOctoAttackComponent::GetChargeSpinUpPlayback(const float Seconds, float& OutRate, float& OutSequenceSeconds) const
{
	// 재생 배율이 시작 배율에서 끝 배율까지 시간에 비례해 오른다. 진행한 동작 시간은 그 배율의 적분이다.
	const UPDOctoConfigData& Config = GetConfig();
	const float Duration = FMath::Max(Config.ChargeSpinUpSeconds, KINDA_SMALL_NUMBER);
	const float Time = FMath::Clamp(Seconds, 0.0f, Config.ChargeSpinUpSeconds);
	const float StartRate = Config.ChargeSpinUpStartRate;
	const float EndRate = Config.ChargeRollRate;
	OutRate = FMath::Lerp(StartRate, EndRate, Time / Duration);
	OutSequenceSeconds = StartRate * Time + (EndRate - StartRate) * Time * Time / (2.0f * Duration);
}

void UPDOctoAttackComponent::StartClipRateUpdates()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(ClipRateTimer, this, &ThisClass::UpdateClipRate, PDOctoChargeRules::ClipRateUpdateSeconds, true);
	}
}

void UPDOctoAttackComponent::UpdateClipRate()
{
	UWorld* World = GetWorld();
	if (!World) return;
	// 지금 단계의 구간 목록과 재생 배율. 속도가 바뀌는 단계가 아니면 멈춘다.
	const float Elapsed = FMath::Max(0.0f, GetServerTime() - State.PhaseStartServerTime);
	EClipSet ClipSet = EClipSet::ChargeRoll;
	float Rate = 1.0f;
	if (State.Type == EPDOctoAttackType::Charge && State.Phase == EPDOctoAttackPhase::Execute && State.Step == 0)
	{
		ClipSet = EClipSet::ChargeRoll;
		float Sequence = 0.0f;
		GetChargeSpinUpPlayback(Elapsed, Rate, Sequence);
	}
	else if (State.Type == EPDOctoAttackType::Leap && State.Phase == EPDOctoAttackPhase::Execute && State.Step == LeapFlightStep)
	{
		ClipSet = EClipSet::LeapFlight;
		float Sequence = 0.0f;
		GetLeapFlightClipPlayback(Elapsed / FMath::Max(GetConfig().LeapFlightSeconds, 0.1f), Sequence, Rate);
	}
	else
	{
		World->GetTimerManager().ClearTimer(ClipRateTimer);
		return;
	}
	Rate = FMath::Max(Rate, PDOctoChargeRules::MinClipRate);
	const APDOcto* Octo = GetOcto();
	UAnimInstance* AnimInstance = Octo && Octo->GetMesh() ? Octo->GetMesh()->GetAnimInstance() : nullptr;
	UAnimMontage* Montage = ActiveMontage.Get();
	const TArray<FPDOctoAnimClip>* Clips = GetClips(ClipSet);
	if (!AnimInstance || !Montage || !Clips || !Clips->IsValidIndex(ActiveClipIndex)) return;
	AnimInstance->Montage_SetPlayRate(Montage, Rate);
	// 빨라진 만큼 지금 구간이 일찍 끝나므로 다음 구간·반복 예약을 이 속도에 맞춰 다시 잡는다.
	const FPDOctoAnimClip& Clip = (*Clips)[ActiveClipIndex];
	const float Remaining = FMath::Max(0.0f, Clip.GetEndSeconds() - AnimInstance->Montage_GetPosition(Montage)) / FMath::Max(Rate, KINDA_SMALL_NUMBER);
	const bool bLast = ActiveClipIndex == Clips->Num() - 1;
	FTimerManager& Timers = World->GetTimerManager();
	if (bLast && Clip.bLoop)
	{
		Timers.SetTimer(AnimStartTimer, FTimerDelegate::CreateUObject(this, &ThisClass::PlayClip,
			State.AttackId, State.Phase, State.Step, ClipSet, ActiveClipIndex, 0.0f, Rate), FMath::Max(Remaining, PDOctoChargeRules::MinTimerSeconds), false);
	}
	else if (!bLast)
	{
		Timers.SetTimer(AnimStartTimer, FTimerDelegate::CreateUObject(this, &ThisClass::PlayClip,
			State.AttackId, State.Phase, State.Step, ClipSet, ActiveClipIndex + 1, 0.0f, Rate), FMath::Max(Remaining, PDOctoChargeRules::MinTimerSeconds), false);
	}
}
