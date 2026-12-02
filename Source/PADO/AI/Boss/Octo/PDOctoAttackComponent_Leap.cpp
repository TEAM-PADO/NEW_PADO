// UPDOctoAttackComponent 구현 중 도약(BigOne 도약을 옮겨 고침):
// 시작 조건(거리 구간·돌진 경로 막힘 시 허용·착지점 검사), 전조 중 착지점 추적과 고정(마지막 유효 지점, 취소 없음), 착지점 쪽 도움닫기,
// 중력 없는 포물선 비행(코드 이동, 루트 이동 미적용, 매 갱신 충돌 Sweep), 착지 확인 뒤 범위 피해·넉백(착지당 1회),
// 공중 막힘·착지 실패 시 피해 없는 낙하와 바닥 도달 뒤 실패 회복, 비행·착지 중 플레이어 캡슐 차단 해제, 도약 동작 연출과 착지 FX.
#include "PDOctoAttackComponent.h"

#include "PDOcto.h"
#include "PDOctoConfigData.h"
#include "PDOctoFX.h"
#include "PADO/Character/PDCharacterBase.h"
#include "AI/NavigationSystemBase.h"
#include "AI/Navigation/NavigationDataInterface.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

namespace PDOctoLeapRules
{
	/** 포물선·착지 공간 검사에서 캡슐을 바닥 위로 띄우는 높이(바닥 접촉을 장애물로 세지 않는다). */
	constexpr float GroundClearance = 10.0f;
	/** 포물선 사전 검사 구간 수. */
	constexpr int32 PathSegments = 12;
	/** 비행이 끝났을 때 착지점과의 수평 거리가 이 안이어야 착지 성공이다. */
	constexpr float LandingTolerance = 100.0f;
	/** 착지 범위 가림 검사를 시작하는 착지점 바닥 위 높이. */
	constexpr float LineOriginHeight = 50.0f;
	/** 실패 낙하가 이 시간 안에 바닥에 닿지 않아도 실패 회복으로 넘어간다(낙하가 끝나지 않는 경우 대비). */
	constexpr float FallTimeoutSeconds = 3.0f;
	/** 단계 시작 뒤 이 시간이 지나 받은 참가자에게는 그 순간의 FX를 띄우지 않는다. */
	constexpr float LateFXSeconds = 0.3f;
	/** 도움닫기 거리가 이보다 짧으면 제자리에서 뛰어오른다. */
	constexpr float MinRunUpDistance = 50.0f;
	/** 남은 도움닫기 거리가 이 안이면 뛰어오른다. */
	constexpr float RunUpArrivalTolerance = 10.0f;
	/** 도움닫기 출발 가속: 이 시간 안에 도움닫기 속도에 닿는다. */
	constexpr float RunUpAccelerationSeconds = 0.15f;
	/** 막혀 나아가지 못해도 (거리 ÷ 속도 + 이 시간) 뒤에는 뛰어오른다. */
	constexpr float RunUpTimeoutPaddingSeconds = 0.5f;
}

// ---------------------------------------------------------------------------
// 시작 조건·착지점 검사

bool UPDOctoAttackComponent::CanStartLeap(const AActor* Target) const
{
	const APDOcto* Octo = GetOcto();
	const UWorld* World = GetWorld();
	if (!Octo || !World || !Octo->HasAuthority() || IsAttacking() || !Octo->IsAlive() || !IsValid(Target)) return false;
	const float Now = World->GetTimeSeconds();
	if (Now < NextLeapTime) return false;
	const UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	if (!Movement || !Movement->IsMovingOnGround()) return false;

	// 거리: 도약 구간이거나, 돌진 구간인데 돌진 직선 경로가 막혀 있다(설정).
	const UPDOctoConfigData& Config = GetConfig();
	const float Distance = Octo->GetSurfaceDistance2D(*Target);
	const bool bLeapRange = Distance >= Config.LeapMinRange && Distance <= Config.LeapMaxRange;
	const bool bChargeRange = Distance >= Config.ChargeMinRange && Distance <= Config.ChargeMaxRange;
	if (!bLeapRange && !(Config.bLeapWhenChargePathBlocked && bChargeRange && !IsChargePathClearCached(*Target))) return false;

	// 착지점 검사는 비싸므로 표적별로 일정 간격마다만 다시 한다.
	if (CachedLeapGoalTarget.Get() != Target || Now >= NextLeapGoalCacheTime)
	{
		bCachedLeapGoalValid = FindLeapGoal(*Target, CachedLeapGoal);
		CachedLeapGoalTarget = Target;
		NextLeapGoalCacheTime = Now + Config.LeapGoalCheckIntervalSeconds;
	}
	return bCachedLeapGoalValid;
}

bool UPDOctoAttackComponent::StartLeap(AActor* Target)
{
	if (!CanStartLeap(Target) || !IsEligibleTarget(Target)) return false;
	const UPDOctoConfigData& Config = GetConfig();
	PendingComboTarget.Reset();
	LastLeapEnd = EPDOctoLeapEnd::None;
	State.bCombo = false;
	// 시작 조건에서 검사한 착지점으로 시작하고, 전조 동안 표적을 따라 갱신한다.
	LeapGoal = CachedLeapGoal;
	NextLeapGoalCheckTime = GetWorld()->GetTimeSeconds() + Config.LeapGoalCheckIntervalSeconds;
	BeginAttack(EPDOctoAttackType::Leap, Target, Config.LeapWindupSeconds, Config.LeapLockSeconds);
	return true;
}

bool UPDOctoAttackComponent::FindLeapGoal(const AActor& Target, FVector& OutGoal) const
{
	// 표적 발밑 바닥(걸을 수 있는 면)을 착지점으로 쓴다(돌진 목표 지점과 같은 검사).
	FVector Goal;
	const APDOcto* Octo = GetOcto();
	if (!Octo || !FindChargeTargetPoint(Target, Goal) || !IsLeapGoalValid(Goal)
		|| !HasClearLeapPath(Octo->GetActorLocation(), Goal)) return false;
	OutGoal = Goal;
	return true;
}

bool UPDOctoAttackComponent::IsLeapGoalValid(const FVector& Goal) const
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->IsInsideArena(Goal)) return false;
	const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	// NavMesh와 가까운지만 확인한다. 투영한 위치로 착지점을 옮기지 않는다.
	const INavigationDataInterface* NavData = FNavigationSystem::GetNavDataForActor(*Octo);
	FNavLocation Projected;
	if (!NavData || !NavData->ProjectPoint(Goal, Projected, FVector(FMath::Max(100.0f, Radius), FMath::Max(100.0f, Radius),
		FMath::Max(150.0f, HalfHeight)))) return false;
	// 착지 공간: 옥토 캡슐이 장애물(플레이어 제외)과 겹치지 않고 들어간다.
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const FVector Center = Goal + FVector(0.0f, 0.0f, HalfHeight + PDOctoLeapRules::GroundClearance);
	return !GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Channel, Capsule->GetCollisionShape(), Params, Responses);
}

FVector UPDOctoAttackComponent::GetLeapArcPoint(const FVector& StartCenter, const FVector& Goal, const float Alpha) const
{
	const APDOcto* Octo = GetOcto();
	const float HalfHeight = Octo ? Octo->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.0f;
	const FVector End = Goal + FVector(0.0f, 0.0f, HalfHeight + PDOctoLeapRules::GroundClearance);
	// 출발·착지를 잇는 직선 위로 꼭대기(Alpha 0.5)가 LeapArcHeight만큼 올라가는 포물선.
	FVector Point = FMath::Lerp(StartCenter, End, Alpha);
	Point.Z += GetConfig().LeapArcHeight * 4.0f * Alpha * (1.0f - Alpha);
	return Point;
}

float UPDOctoAttackComponent::GetLeapFlightProgress(const float TimeRatio, float* OutRate) const
{
	// 오르기: 진행 0 → 0.5(꼭대기)를 빠르게 시작해 느려지며(감속), 내려찍기: 0.5 → 1을 느리게 시작해 빨라지며(가속).
	// 체공 강도 1이면 두 구간이 직선이 되어 꼭대기 시점만 옮긴다(꼭대기 시점도 0.5면 지금처럼 일정한 속도).
	const UPDOctoConfigData& Config = GetConfig();
	const float Power = FMath::Max(Config.LeapHangStrength, 1.0f);
	const float Apex = FMath::Clamp(Config.LeapApexTimeRatio, 0.1f, 0.9f);
	const float Time = FMath::Clamp(TimeRatio, 0.0f, 1.0f);
	if (Time < Apex)
	{
		const float Remain = 1.0f - Time / Apex;
		if (OutRate) *OutRate = 0.5f * Power * FMath::Pow(Remain, Power - 1.0f) / Apex;
		return 0.5f * (1.0f - FMath::Pow(Remain, Power));
	}
	const float Fall = (Time - Apex) / (1.0f - Apex);
	if (OutRate) *OutRate = 0.5f * Power * FMath::Pow(Fall, Power - 1.0f) / (1.0f - Apex);
	return 0.5f + 0.5f * FMath::Pow(Fall, Power);
}

bool UPDOctoAttackComponent::HasClearLeapPath(const FVector& StartCenter, const FVector& Goal) const
{
	const APDOcto* Octo = GetOcto();
	if (!Octo) return false;
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	const FCollisionShape Shape = Octo->GetCapsuleComponent()->GetCollisionShape();
	// 출발 바닥 접촉을 피하도록 살짝 띄운 위치부터 포물선을 구간마다 옥토 캡슐로 검사한다(천장·벽·상부 장애물).
	const FVector Lift(0.0f, 0.0f, PDOctoLeapRules::GroundClearance);
	FVector Previous = StartCenter + Lift;
	for (int32 Index = 1; Index <= PDOctoLeapRules::PathSegments; ++Index)
	{
		const FVector Next = GetLeapArcPoint(StartCenter + Lift, Goal, static_cast<float>(Index) / PDOctoLeapRules::PathSegments);
		FHitResult Hit;
		if (GetWorld()->SweepSingleByChannel(Hit, Previous, Next, FQuat::Identity, Channel, Shape, Params, Responses)) return false;
		Previous = Next;
	}
	return true;
}

void UPDOctoAttackComponent::UpdateLeapGoal(const bool bForce)
{
	const UWorld* World = GetWorld();
	if (!World || State.Type != EPDOctoAttackType::Leap || State.bLocked) return;
	const float Now = World->GetTimeSeconds();
	if (!bForce && Now < NextLeapGoalCheckTime) return;
	NextLeapGoalCheckTime = Now + GetConfig().LeapGoalCheckIntervalSeconds;
	// 표적이 유효하고 그 발밑이 유효한 착지점일 때만 바꾼다. 아니면 마지막으로 유효했던 착지점을 그대로 둔다(D05: 취소 없음).
	const AActor* Target = AttackTarget.Get();
	FVector Goal;
	if (IsEligibleTarget(Target) && FindLeapGoal(*Target, Goal)) LeapGoal = Goal;
}

// ---------------------------------------------------------------------------
// 비행·착지·실패 (서버)

void UPDOctoAttackComponent::BeginLeapRunUp()
{
	APDOcto* Octo = GetOcto();
	UCharacterMovementComponent* Movement = Octo ? Octo->GetCharacterMovement() : nullptr;
	if (!Movement) return;
	const UPDOctoConfigData& Config = GetConfig();
	// 뛰어오를 거리를 남기도록 착지점까지 거리의 절반을 넘지 않는다.
	const float Distance = FMath::Min(Config.LeapRunUpDistance, FVector::Dist2D(Octo->GetActorLocation(), LeapGoal) * 0.5f);
	if (Distance < PDOctoLeapRules::MinRunUpDistance)
	{
		BeginLeapFlight();
		return;
	}
	LeapRunUpStart = Octo->GetActorLocation();
	LeapRunUpTargetDistance = Distance;
	LeapRunUpElapsed = 0.0f;
	// 고정 방향(착지점 쪽)으로 걷기 이동을 쓴다. 속도·가속도는 뛰어오를 때 되돌린다.
	SavedMaxWalkSpeed = Movement->MaxWalkSpeed;
	Movement->MaxWalkSpeed = Config.LeapRunUpSpeed;
	SavedMaxAcceleration = Movement->MaxAcceleration;
	Movement->MaxAcceleration = FMath::Max(Movement->MaxAcceleration, Config.LeapRunUpSpeed / PDOctoLeapRules::RunUpAccelerationSeconds);
	bLeapRunningUp = true;
	// 달리는 동안 플레이어 캡슐에 막히지 않는다(피해 없음).
	SetPawnOverlapGrace(true);
	SetPhase(EPDOctoAttackPhase::Execute, LeapRunUpStep);
}

void UPDOctoAttackComponent::UpdateLeapRunUp(const float DeltaSeconds)
{
	APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->IsAlive()) return;
	const UPDOctoConfigData& Config = GetConfig();
	LeapRunUpElapsed += DeltaSeconds;
	const FVector Direction = GetStrikeDirection();
	FVector Offset = Octo->GetActorLocation() - LeapRunUpStart;
	Offset.Z = 0.0f;
	const float Remaining = LeapRunUpTargetDistance - FVector::DotProduct(Offset, Direction);
	const float Timeout = LeapRunUpTargetDistance / FMath::Max(Config.LeapRunUpSpeed, 1.0f) + PDOctoLeapRules::RunUpTimeoutPaddingSeconds;
	if (Remaining <= PDOctoLeapRules::RunUpArrivalTolerance || LeapRunUpElapsed >= Timeout)
	{
		BeginLeapFlight();
		return;
	}
	// 다음 갱신 위치가 아레나 밖이거나 벽 앞이면 그 자리에서 뛰어오른다.
	const float StepDistance = FMath::Min(Config.LeapRunUpSpeed * DeltaSeconds, Remaining);
	if (!Octo->IsInsideArena(Octo->GetActorLocation() + Direction * StepDistance) || IsChargeBlockedAhead(StepDistance))
	{
		BeginLeapFlight();
		return;
	}
	// 뛰어오르는 순간까지 속도를 줄이지 않는다.
	Octo->GetCharacterMovement()->RequestDirectMove(Direction * Config.LeapRunUpSpeed, false);
}

void UPDOctoAttackComponent::BeginLeapFlight()
{
	APDOcto* Octo = GetOcto();
	UCharacterMovementComponent* Movement = Octo ? Octo->GetCharacterMovement() : nullptr;
	if (!Movement) return;
	if (bLeapRunningUp)
	{
		bLeapRunningUp = false;
		RestoreMoveSettings();
	}
	LeapStartCenter = Octo->GetActorLocation();
	LeapElapsed = 0.0f;
	StrikeHits.Reset();
	Movement->StopMovementImmediately();
	// 중력 없이 서버가 정한 포물선 위치로만 움직인다. 플레이어 캡슐은 막지 않는다(벽·지형 충돌은 유지).
	Movement->SetMovementMode(MOVE_Flying);
	bLeapFlying = true;
	SetPawnOverlapGrace(true);
	SetPhase(EPDOctoAttackPhase::Execute, LeapFlightStep);
}

void UPDOctoAttackComponent::UpdateLeapFlight(const float DeltaSeconds)
{
	APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->IsAlive()) return;
	LeapElapsed += DeltaSeconds;
	const float TimeRatio = FMath::Clamp(LeapElapsed / FMath::Max(GetConfig().LeapFlightSeconds, 0.1f), 0.0f, 1.0f);
	// 포물선 경로는 그대로, 따라가는 속도만 바꾼다(빠르게 솟아 꼭대기에서 멈칫, 빨라지며 내려찍기).
	const float Alpha = TimeRatio >= 1.0f ? 1.0f : GetLeapFlightProgress(TimeRatio);
	// 다음 위치까지 충돌 Sweep으로 옮긴다. 벽·천장을 통과하거나 착지점으로 순간이동하지 않는다.
	FHitResult Hit;
	Octo->SetActorLocation(GetLeapArcPoint(LeapStartCenter, LeapGoal, Alpha), true, &Hit);
	if (Hit.bBlockingHit)
	{
		AbortLeapInFlight();
		return;
	}
	if (Alpha >= 1.0f) CompleteLeapLanding();
}

void UPDOctoAttackComponent::CompleteLeapLanding()
{
	APDOcto* Octo = GetOcto();
	UCharacterMovementComponent* Movement = Octo ? Octo->GetCharacterMovement() : nullptr;
	if (!Movement) return;
	bLeapFlying = false;
	// 착지점에서 허용 거리 안이고 발밑에 걸을 수 있는 바닥이 있어야 착지 성공이다. 시간 도달만으로 피해를 주지 않는다(D08).
	FFindFloorResult Floor;
	Movement->FindFloor(Movement->UpdatedComponent->GetComponentLocation(), Floor, false);
	const bool bNearGoal = FVector::DistSquared2D(Octo->GetActorLocation(), LeapGoal) <= FMath::Square(PDOctoLeapRules::LandingTolerance);
	if (!bNearGoal || !Floor.IsWalkableFloor())
	{
		AbortLeapInFlight();
		return;
	}
	Movement->SetMovementMode(MOVE_Walking);
	ApplyLeapDamage();
	BeginLeapRecovery(EPDOctoLeapEnd::Landed);
}

void UPDOctoAttackComponent::AbortLeapInFlight()
{
	// 피해 없이 중력으로 떨어뜨린다. 바닥에 닿은 뒤 실패 회복을 시작한다(UpdateLeapFall).
	bLeapFlying = false;
	bLeapFalling = true;
	LeapElapsed = 0.0f;
	if (const APDOcto* Octo = GetOcto(); Octo && Octo->GetCharacterMovement()) Octo->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	State.LeapEnd = EPDOctoLeapEnd::Failed;
	SetPhase(EPDOctoAttackPhase::Execute, LeapFallStep);
}

void UPDOctoAttackComponent::UpdateLeapFall(const float DeltaSeconds)
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->IsAlive()) return;
	LeapElapsed += DeltaSeconds;
	const UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	if ((Movement && Movement->IsMovingOnGround()) || LeapElapsed >= PDOctoLeapRules::FallTimeoutSeconds)
	{
		BeginLeapRecovery(EPDOctoLeapEnd::Failed);
	}
}

void UPDOctoAttackComponent::BeginLeapRecovery(const EPDOctoLeapEnd End)
{
	bLeapFlying = false;
	bLeapFalling = false;
	LastLeapEnd = End;
	State.LeapEnd = End;
	SetPhase(EPDOctoAttackPhase::Recovery, 0);
	const UPDOctoConfigData& Config = GetConfig();
	const float Recovery = End == EPDOctoLeapEnd::Landed ? Config.LeapRecoverySeconds : Config.LeapFailedRecoverySeconds;
	GetWorld()->GetTimerManager().SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase, FMath::Max(Recovery, 0.001f), false);
	// 착지점에 겹친 플레이어가 빠질 때까지 차단 해제를 유지하고, 빠지면 복원한다.
	BeginPawnOverlapGraceCheck();
}

void UPDOctoAttackComponent::StopLeapMovement()
{
	const bool bWasFlying = bLeapFlying;
	const bool bWasRunningUp = bLeapRunningUp;
	bLeapRunningUp = false;
	bLeapFlying = false;
	bLeapFalling = false;
	const APDOcto* Octo = GetOcto();
	// 도움닫기 중이면 이동 설정을 되돌리고 멈춘다.
	if (bWasRunningUp)
	{
		RestoreMoveSettings();
		if (Octo && Octo->IsAlive() && Octo->GetCharacterMovement()) Octo->GetCharacterMovement()->StopMovementImmediately();
	}
	// 날던 중이면 중력을 되돌린다. 사망은 체력 컴포넌트가 이동을 이미 멈췄으므로 이동 모드를 바꾸지 않는다.
	if (bWasFlying && Octo && Octo->IsAlive() && Octo->GetCharacterMovement())
	{
		Octo->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	}
}

int32 UPDOctoAttackComponent::ApplyLeapDamage()
{
	// 착지당 한 번만 적용한다(이번 공격의 피격 기록).
	return ApplyAreaStrike(LeapGoal, GetConfig().LeapStrike, StrikeHits, nullptr);
}

int32 UPDOctoAttackComponent::ApplyAreaStrike(const FVector& Center, const FPDOctoLeapStrike& Strike, TSet<TObjectKey<AActor>>& Hits,
	const AActor* LineIgnore)
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority()) return 0;
	const FVector LineOrigin = Center + FVector(0.0f, 0.0f, PDOctoLeapRules::LineOriginHeight);
	if (IsStrikeDebugEnabled()) DrawStrikeArea(Center, Octo->GetActorForwardVector(), Strike.Radius, 360.0f);
	int32 Applied = 0;
	// 플레이어 몸만 맞는다(최대 4명). 기절자도 범위 안이면 피해를 받고, 넉백은 공용 넉백이 거부한다(D06).
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PlayerController = It->Get();
		APDCharacterBase* Candidate = PlayerController ? Cast<APDCharacterBase>(PlayerController->GetPawn()) : nullptr;
		if (!Candidate || Candidate->IsDead()) continue;
		const TObjectKey<AActor> Key(Candidate);
		if (Hits.Contains(Key)) continue;
		float CandidateRadius = 0.0f;
		float CandidateHalfHeight = 0.0f;
		Candidate->GetSimpleCollisionCylinder(CandidateRadius, CandidateHalfHeight);
		// 대상 캡슐이 원에 닿는다(수평).
		if (FVector::Dist2D(Center, Candidate->GetActorLocation()) > Strike.Radius + CandidateRadius) continue;
		// 다른 층 제외: 발 높이 차이와 중심 바닥 위에서의 가림(바닥·천장·벽)을 함께 본다.
		const float FootZ = Candidate->GetActorLocation().Z - CandidateHalfHeight;
		if (FMath::Abs(FootZ - Center.Z) > Strike.HeightTolerance) continue;
		if (!HasClearLine(LineOrigin, *Candidate, LineIgnore)) continue;
		Hits.Add(Key);
		if (ApplyStrikeEffect(*Candidate, Strike.Effect, Center)) ++Applied;
	}
	return Applied;
}

// ---------------------------------------------------------------------------
// 도약 동작 연출 (모든 기기, 데디케이티드 서버 제외)

void UPDOctoAttackComponent::PresentLeap(const float ElapsedSeconds)
{
	const UPDOctoConfigData& Config = GetConfig();
	switch (State.Phase)
	{
	case EPDOctoAttackPhase::Windup:
	{
		PlayWindupClips(EClipSet::LeapWindup, Config.LeapWindupSeconds, ElapsedSeconds);
		// 전조 발밑 FX: 전조 시작 후 정한 시점에 띄운다(이미 지났으면 띄우지 않는다).
		const float WindupFXDelay = Config.LeapWindupFXSeconds - ElapsedSeconds;
		if (Config.LeapWindupFX.System && WindupFXDelay > -PDOctoLeapRules::LateFXSeconds && GetWorld()->GetNetMode() != NM_DedicatedServer)
		{
			GetWorld()->GetTimerManager().SetTimer(LeapWindupFXTimer, FTimerDelegate::CreateUObject(this, &ThisClass::SpawnLeapWindupFX,
				State.AttackId), FMath::Max(WindupFXDelay, 0.001f), false);
		}
		if (const APDOcto* Octo = GetOcto(); Octo && ElapsedSeconds < PDOctoLeapRules::LateFXSeconds)
		{
			PlayOctoSounds(Config.LeapWindupSounds, Octo->GetActorLocation(), Octo->GetRootComponent());
		}
		return;
	}
	case EPDOctoAttackPhase::Execute:
		// 도움닫기 → 비행 → (실패 시) 낙하(낙하 동작이 없으면 비행 동작을 이어 쓴다).
		if (State.Step == LeapRunUpStep)
		{
			PlayClips(EClipSet::LeapRunUp, ElapsedSeconds, 1.0f);
		}
		else if (State.Step == LeapFallStep && !Config.LeapFallClips.IsEmpty())
		{
			PlayClips(EClipSet::LeapFall, ElapsedSeconds, 1.0f);
		}
		else if (State.Step == LeapFlightStep)
		{
			// 비행 동작 목록을 비행 진행에 맞춰 재생한다(구르기는 자세 풀기 시점까지, 자세 풀기는 착지까지). 속도는 반복 타이머가 계속 맞춘다.
			const float FlightSeconds = FMath::Max(Config.LeapFlightSeconds, 0.1f);
			float Sequence = 0.0f;
			float Rate = 1.0f;
			GetLeapFlightClipPlayback(ElapsedSeconds / FlightSeconds, Sequence, Rate);
			PlayClips(EClipSet::LeapFlight, Sequence, FMath::Max(Rate, 0.1f));
			StartClipRateUpdates();
			// 이륙 FX: 출발 지점 바닥(늦게 받은 참가자에게는 띄우지 않는다).
			const APDOcto* Octo = GetOcto();
			if (Octo && ElapsedSeconds < PDOctoLeapRules::LateFXSeconds)
			{
				PDOctoFX::SpawnAtLocation(this, Config.LeapTakeoffFX.System, FindFXGround(Octo->GetActorLocation()),
					FRotator(0.0f, GetStrikeDirection().Rotation().Yaw, 0.0f), Config.LeapTakeoffFX.Scale);
				PlayOctoSounds(Config.LeapTakeoffSounds, Octo->GetActorLocation());
			}
			// 내려찍기 FX: 비행 중 정한 시점에 몸에 붙여 띄운다(이미 지났으면 띄우지 않는다).
			const float SlamDelay = Config.LeapSlamFXTimeRatio * FlightSeconds - ElapsedSeconds;
			if (Config.LeapSlamFX.System && SlamDelay > -PDOctoLeapRules::LateFXSeconds && GetWorld()->GetNetMode() != NM_DedicatedServer)
			{
				GetWorld()->GetTimerManager().SetTimer(LeapSlamFXTimer, FTimerDelegate::CreateUObject(this, &ThisClass::SpawnLeapSlamFX,
					State.AttackId), FMath::Max(SlamDelay, 0.001f), false);
			}
		}
		return;
	case EPDOctoAttackPhase::Recovery:
	{
		GetWorld()->GetTimerManager().ClearTimer(LeapSlamFXTimer);
		// 착지 FX: 착지 순간 옥토 발밑 바닥. 늦게 받은 참가자에게는 지난 착지를 다시 띄우지 않는다.
		const APDOcto* Octo = GetOcto();
		if (State.LeapEnd == EPDOctoLeapEnd::Landed && Config.LeapLandFX && Octo && ElapsedSeconds < PDOctoLeapRules::LateFXSeconds)
		{
			SpawnFX(Config.LeapLandFX, FindFXGround(Octo->GetActorLocation()),
				FRotator(0.0f, GetStrikeDirection().Rotation().Yaw, 0.0f), Config.LeapLandFXScale);
		}
		if (State.LeapEnd == EPDOctoLeapEnd::Landed && Octo && ElapsedSeconds < PDOctoLeapRules::LateFXSeconds)
		{
			PDOctoFX::PlayCameraShake(this, Config.LeapLandShake, Octo->GetActorLocation());
			PlayOctoSounds(Config.LeapLandSounds, Octo->GetActorLocation());
		}
		PlayClips(State.LeapEnd == EPDOctoLeapEnd::Landed ? EClipSet::LeapLand : EClipSet::LeapFail, ElapsedSeconds, 1.0f);
		return;
	}
	default:
		return;
	}
}

void UPDOctoAttackComponent::SpawnLeapSlamFX(const uint8 AttackId)
{
	// 그 도약의 비행 중일 때만(착지·실패 낙하·취소로 넘어갔으면 띄우지 않는다).
	if (State.AttackId != AttackId || State.Type != EPDOctoAttackType::Leap || State.Phase != EPDOctoAttackPhase::Execute || State.Step != LeapFlightStep) return;
	APDOcto* Octo = GetOcto();
	if (!Octo) return;
	const FPDOctoFX& FX = GetConfig().LeapSlamFX;
	// 몸(캡슐)에 붙여 옥토와 함께 내려온다. 정면은 옥토 정면이다.
	PDOctoFX::SpawnAttached(FX.System, Octo->GetCapsuleComponent(), NAME_None, FX.Scale);
}

void UPDOctoAttackComponent::SpawnLeapWindupFX(const uint8 AttackId)
{
	// 그 도약의 전조 중일 때만.
	if (State.AttackId != AttackId || State.Type != EPDOctoAttackType::Leap || State.Phase != EPDOctoAttackPhase::Windup) return;
	const APDOcto* Octo = GetOcto();
	if (!Octo) return;
	const FPDOctoFX& FX = GetConfig().LeapWindupFX;
	PDOctoFX::SpawnAtLocation(this, FX.System, FindFXGround(Octo->GetActorLocation()),
		FRotator(0.0f, Octo->GetActorRotation().Yaw, 0.0f), FX.Scale);
}
