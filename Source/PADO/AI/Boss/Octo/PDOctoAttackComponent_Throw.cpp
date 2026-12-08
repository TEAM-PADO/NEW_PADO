// UPDOctoAttackComponent 구현 중 돌 투척:
// 시작 조건(거리 구간·손 높이에서 표적 발밑까지 포물선·돌 개수), 내려찍기 순간 옥토 둘레 고리에 인원별 N개 돌 솟음(놓을 수 없는 자리는 옆으로·건너뜀),
// 돌마다 집기(돌 쪽으로 돎 → 손에 듦) → 조준(표적 다시 고름·추적 → 고정) → 던짐(포물선) → 던진 뒤, 다 던지면 회복.
// 꽂힌 돌의 범위 피해·넉백(돌마다 1회)과 모든 돌 정리, 투척 동작 연출과 내려찍기 FX.
#include "PDOctoAttackComponent.h"

#include "PDOcto.h"
#include "PDOctoAIController.h"
#include "PDOctoConfigData.h"
#include "PDOctoFX.h"
#include "PDOctoRock.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/Zombie/PDZombieController.h"
#include "AI/Zombie/Elite/PDZombieElite.h"
#include "AI/Zombie/Elite/PDZombieThrownComponent.h"
#include "Components/CapsuleComponent.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

namespace PDOctoThrowRules
{
	/** 한 번에 솟게 할 수 있는 돌의 최대 개수(복제 순번 한계). */
	constexpr int32 MaxRocks = 16;
	/** 자리가 막히면 고리를 따라 이 각도씩 양옆으로 옮겨 본다. */
	constexpr float SpotShiftDegrees = 12.0f;
	constexpr int32 SpotShiftSteps = 3;
	/** 돌을 놓을 바닥을 옥토 발 높이에서 위·아래로 찾는 범위(걸음 높이의 배수). */
	constexpr float SpotHeightSteps = 2.0f;
	/** 놓을 자리·궤적 검사에서 돌을 바닥 위로 띄우는 높이. */
	constexpr float GroundClearance = 5.0f;
	/** 예측 조준 지점에서 바닥을 찾는 깊이(표적 발 높이 아래로). */
	constexpr float LeadGroundSearchDepth = 300.0f;
	/** 단계 시작 뒤 이 시간이 지나 받은 참가자에게는 그 순간의 FX를 띄우지 않는다. */
	constexpr float LateFXSeconds = 0.3f;
	constexpr float MinTimerSeconds = 0.001f;
	/** 시작 조건의 포물선 검사 구간 수. */
	constexpr int32 PathSegments = 10;
}

// ---------------------------------------------------------------------------
// 시작 조건

int32 UPDOctoAttackComponent::GetRockCount() const
{
	const APDOcto* Octo = GetOcto();
	const TArray<int32>& Counts = GetConfig().RockCountByStartingPlayerCount;
	if (!Octo || Counts.IsEmpty()) return 0;
	// 레이드 시작 인원(1~4) 칸. 초기화 전(0명)·범위 밖은 가장 가까운 칸.
	const int32 Index = FMath::Clamp(Octo->GetStartingPlayerCount() - 1, 0, Counts.Num() - 1);
	return FMath::Clamp(Counts[Index], 0, PDOctoThrowRules::MaxRocks);
}

bool UPDOctoAttackComponent::CanStartThrow(const AActor* Target) const
{
	const APDOcto* Octo = GetOcto();
	const UWorld* World = GetWorld();
	if (!Octo || !World || !Octo->HasAuthority() || IsAttacking() || !Octo->IsAlive() || !IsValid(Target)) return false;
	if (World->GetTimeSeconds() < NextThrowTime || GetRockCount() <= 0) return false;
	const UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	if (!Movement || !Movement->IsMovingOnGround()) return false;
	const UPDOctoConfigData& Config = GetConfig();
	const float Distance = Octo->GetSurfaceDistance2D(*Target);
	if (Distance < Config.ThrowMinRange || Distance > Config.ThrowMaxRange) return false;
	return IsThrowPathClearCached(*Target);
}

bool UPDOctoAttackComponent::StartThrow(AActor* Target)
{
	if (!CanStartThrow(Target) || !IsEligibleTarget(Target)) return false;
	const UPDOctoConfigData& Config = GetConfig();
	PendingComboTarget.Reset();
	State.bCombo = false;
	ThrowRocks.Reset();
	LastThrowTarget.Reset();
	bHasThrowGoal = false;
	// 내려찍기 전조 동안 표적 쪽으로 돌고, 내려찍는 순간 방향을 굳힌다(돌 고리의 기준 방향).
	BeginAttack(EPDOctoAttackType::Throw, Target, Config.ThrowSlamSeconds, Config.ThrowSlamSeconds);
	return true;
}

FVector UPDOctoAttackComponent::GetThrowReleasePoint() const
{
	const APDOcto* Octo = GetOcto();
	if (!Octo) return FVector::ZeroVector;
	// 손 소켓이 있으면 그 높이, 없으면 캡슐 위쪽(돌을 드는 위치와 같은 기준).
	const USkeletalMeshComponent* Mesh = Octo->GetMesh();
	const FName Socket = GetConfig().RockHandSocket;
	if (Mesh && Mesh->DoesSocketExist(Socket)) return Mesh->GetSocketLocation(Socket);
	return Octo->GetActorLocation() + FVector(0.0f, 0.0f, Octo->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

bool UPDOctoAttackComponent::FindThrowGoal(const AActor& Target, FVector& OutGoal) const
{
	if (FindChargeTargetPoint(Target, OutGoal)) return true;
	// 발밑 바닥을 못 찾으면(공중·낭떠러지) 표적 발 높이를 쓴다.
	float Radius = 0.0f;
	float HalfHeight = 0.0f;
	Target.GetSimpleCollisionCylinder(Radius, HalfHeight);
	OutGoal = Target.GetActorLocation() - FVector(0.0f, 0.0f, HalfHeight);
	return true;
}

FVector UPDOctoAttackComponent::PredictThrowGoal(const AActor& Target, const FVector& FootGoal) const
{
	const UPDOctoConfigData& Config = GetConfig();
	const FVector Velocity = Target.GetVelocity();
	const FVector Velocity2D(Velocity.X, Velocity.Y, 0.0f);
	if (Config.ThrowLeadRatio <= 0.0f || Config.ThrowLeadMaxDistance <= 0.0f || Velocity2D.IsNearlyZero()) return FootGoal;
	// 고정 뒤 던지기까지 남은 조준 시간 + 손에서 발밑까지 비행 시간 동안 움직일 거리의 일부만 앞당긴다(나머지는 피할 여지).
	const float WaitSeconds = FMath::Max(Config.RockAimSeconds - Config.RockAimLockSeconds, 0.0f);
	const float FlightSeconds = APDOctoRock::ComputeFlightTime(GetThrowReleasePoint(), FootGoal + FVector(0.0f, 0.0f, Config.RockRadius),
		Config.RockArcHeight, Config.RockGravity);
	FVector Lead = (Velocity2D * ((WaitSeconds + FlightSeconds) * Config.ThrowLeadRatio)).GetClampedToMaxSize(Config.ThrowLeadMaxDistance);

	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	Params.AddIgnoredActor(&Target);
	float Radius = 0.0f;
	float HalfHeight = 0.0f;
	Target.GetSimpleCollisionCylinder(Radius, HalfHeight);
	// 벽 너머로 당기지 않는다: 표적 몸 높이에서 앞당긴 쪽으로 막히면 막힌 곳 앞(표적 반경만큼)까지만.
	const FVector From = Target.GetActorLocation();
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, From + Lead, Channel, Params, Responses))
	{
		Lead = Lead.GetSafeNormal() * FMath::Max(Hit.Distance - Radius, 0.0f);
	}
	// 앞당긴 지점 아래 걸을 수 있는 바닥. 없으면(낭떠러지·구멍·시험 월드) 발 높이로 던진다(막히지 않으면 같은 포물선으로 계속 내려간다).
	const FVector Ahead = From + Lead;
	FVector Goal(Ahead.X, Ahead.Y, FootGoal.Z);
	const APDOcto* Octo = GetOcto();
	if (Octo && GetWorld()->LineTraceSingleByChannel(Hit, Ahead, Ahead - FVector(0.0f, 0.0f, HalfHeight + PDOctoThrowRules::LeadGroundSearchDepth),
		Channel, Params, Responses) && Octo->GetCharacterMovement()->IsWalkable(Hit))
	{
		Goal.Z = Hit.ImpactPoint.Z;
	}
	return Goal;
}

bool UPDOctoAttackComponent::IsThrowPathClear(const FVector& Start, const FVector& Goal, const AActor* Target) const
{
	const APDOcto* Octo = GetOcto();
	if (!Octo) return false;
	// 날아가는 돌과 같은 기준(돌 반경 구, 돌의 오브젝트 유형 채널). 플레이어·옥토·돌은 장애물로 보지 않는다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoThrowPath), false, Octo);
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APawn* PlayerPawn = It->IsValid() ? It->Get()->GetPawn() : nullptr) Params.AddIgnoredActor(PlayerPawn);
	}
	if (Target) Params.AddIgnoredActor(Target);
	for (const TWeakObjectPtr<APDOctoRock>& Rock : AllRocks)
	{
		if (const APDOctoRock* Actor = Rock.Get()) Params.AddIgnoredActor(Actor);
	}
	// 실제 투척과 같은 포물선을 구간으로 나눠 검사한다. 끝은 고정 지점 바닥 바로 위(바닥 자체는 막힘으로 보지 않는다).
	const UPDOctoConfigData& Config = GetConfig();
	const float Radius = Config.RockRadius;
	const FVector End = Goal + FVector(0.0f, 0.0f, Radius + PDOctoThrowRules::GroundClearance);
	const FVector Velocity = APDOctoRock::ComputeLaunchVelocity(Start, End, Config.RockArcHeight, Config.RockGravity);
	const float HorizontalSpeed = Velocity.Size2D();
	const float FlightTime = HorizontalSpeed > KINDA_SMALL_NUMBER ? FVector::Dist2D(Start, End) / HorizontalSpeed : 0.0f;
	Params.bFindInitialOverlaps = false;
	const FCollisionShape Shape = FCollisionShape::MakeSphere(Radius);
	FVector Previous = Start;
	for (int32 Index = 1; Index <= PDOctoThrowRules::PathSegments; ++Index)
	{
		const FVector Next = APDOctoRock::GetArcPoint(Start, Velocity, Config.RockGravity, FlightTime * Index / PDOctoThrowRules::PathSegments);
		FHitResult Hit;
		if (GetWorld()->SweepSingleByChannel(Hit, Previous, Next, FQuat::Identity, ECC_WorldDynamic, Shape, Params)) return false;
		Previous = Next;
	}
	return true;
}

bool UPDOctoAttackComponent::IsThrowPathClearCached(const AActor& Target) const
{
	const float Now = GetWorld()->GetTimeSeconds();
	if (CachedThrowPathTarget.Get() != &Target || Now >= NextThrowPathCheckTime)
	{
		FVector Goal;
		bCachedThrowPathClear = FindThrowGoal(Target, Goal) && IsThrowPathClear(GetThrowReleasePoint(), Goal, &Target);
		CachedThrowPathTarget = &Target;
		NextThrowPathCheckTime = Now + GetConfig().ThrowPathCheckIntervalSeconds;
	}
	return bCachedThrowPathClear;
}

// ---------------------------------------------------------------------------
// 진행 (서버)

void UPDOctoAttackComponent::AdvanceThrow()
{
	const UPDOctoConfigData& Config = GetConfig();
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (State.Phase == EPDOctoAttackPhase::Windup)
	{
		// 내려찍는 순간: 돌이 솟는다. 하나도 놓지 못하면 바로 회복.
		if (SpawnRocks() <= 0)
		{
			BeginThrowRecovery();
			return;
		}
		SetPhase(EPDOctoAttackPhase::Execute, 0);
		Timers.SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase, FMath::Max(Config.RockRiseSeconds, PDOctoThrowRules::MinTimerSeconds), false);
		return;
	}
	if (State.Phase != EPDOctoAttackPhase::Execute) return;
	if (State.Step == 0)
	{
		BeginRockStage(0, EThrowStage::Grab);
		return;
	}
	const int32 RockIndex = GetThrowRockIndex(State.Step);
	switch (GetThrowStage(State.Step))
	{
	case EThrowStage::Grab:
		if (APDOctoRock* Rock = GetThrowRock(RockIndex)) Rock->Hold();
		BeginRockStage(RockIndex, EThrowStage::Aim);
		return;
	case EThrowStage::Aim:
		if (!State.bLocked) LockThrowTarget();
		ReleaseRock(RockIndex);
		BeginRockStage(RockIndex, EThrowStage::Follow);
		return;
	case EThrowStage::Follow:
		// 다음 돌이 남아 있으면 도발(딜 타임) 뒤에 집는다. 마지막 돌 뒤에는 바로 회복으로 간다.
		if (Config.RockTauntSeconds > 0.0f && FindNextThrowRock(RockIndex + 1) < ThrowRocks.Num())
		{
			BeginRockStage(RockIndex, EThrowStage::Taunt);
			return;
		}
		BeginRockStage(RockIndex + 1, EThrowStage::Grab);
		return;
	case EThrowStage::Taunt:
	default:
		BeginRockStage(RockIndex + 1, EThrowStage::Grab);
		return;
	}
}

float UPDOctoAttackComponent::GetThrowAimYaw() const
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || State.Type != EPDOctoAttackType::Throw || State.Phase != EPDOctoAttackPhase::Execute || State.Step == 0) return 0.0f;
	const EThrowStage Stage = GetThrowStage(State.Step);
	if (Stage != EThrowStage::Grab && Stage != EThrowStage::Aim && Stage != EThrowStage::Follow) return 0.0f;
	// 집기는 돌 쪽(고정 방향에 들어 있다), 조준 고정 전에는 조준 표적, 고정 뒤·던진 뒤에는 고정 방향을 본다.
	FVector Direction = State.LockedDirection;
	if (Stage == EThrowStage::Aim && !State.bLocked)
	{
		const AActor* Target = ThrowAimTarget.Get();
		if (!Target) return 0.0f;
		Direction = (Target->GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D();
	}
	if (Direction.IsNearlyZero()) return 0.0f;
	const float Limit = FMath::Max(GetConfig().ThrowAimTwistLimitDegrees, 0.0f);
	return FMath::Clamp(FMath::FindDeltaAngleDegrees(Octo->GetActorRotation().Yaw, Direction.Rotation().Yaw), -Limit, Limit);
}

int32 UPDOctoAttackComponent::FindNextThrowRock(int32 From) const
{
	// 사라진 돌(정리·제거)과 이미 집거나 던진 돌은 건너뛴다.
	while (From < ThrowRocks.Num() && (!GetThrowRock(From) || !GetThrowRock(From)->IsOnGround())) ++From;
	return From;
}

void UPDOctoAttackComponent::BeginRockStage(int32 RockIndex, const EThrowStage Stage)
{
	const UPDOctoConfigData& Config = GetConfig();
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(LockTimer);
	if (Stage == EThrowStage::Grab)
	{
		// 사라진 돌(정리·제거)은 건너뛴다. 남은 돌이 없으면 회복.
		RockIndex = FindNextThrowRock(RockIndex);
		if (RockIndex >= ThrowRocks.Num())
		{
			BeginThrowRecovery();
			return;
		}
	}
	const APDOcto* Octo = GetOcto();
	float Seconds = Config.RockFollowSeconds;
	switch (Stage)
	{
	case EThrowStage::Grab:
		if (const APDOctoRock* Rock = GetThrowRock(RockIndex); Rock && Octo)
		{
			const FVector ToRock = (Rock->GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D();
			if (!ToRock.IsNearlyZero()) State.LockedDirection = ToRock;
		}
		Seconds = Config.RockGrabSeconds;
		// 집기 동작에서 손이 바닥에서 올라오는 순간 돌을 잡는다(늦어도 집기 끝에 AdvanceThrow가 잡는다).
		if (Config.RockGrabAttachSeconds < Config.RockGrabSeconds)
		{
			Timers.SetTimer(LockTimer, FTimerDelegate::CreateWeakLambda(this, [this, RockIndex]()
			{
				if (APDOctoRock* Rock = GetThrowRock(RockIndex)) Rock->Hold();
			}), FMath::Max(Config.RockGrabAttachSeconds, PDOctoThrowRules::MinTimerSeconds), false);
		}
		break;
	case EThrowStage::Aim:
	{
		// 던질 때마다 표적을 다시 고른다(D10 예외: 한 공격 안의 돌마다). 주시도 그 표적으로 옮긴다.
		AActor* Target = ChooseThrowTarget(RockIndex);
		AttackTarget = Target;
		ThrowAimTarget = Target;
		if (Target && Octo)
		{
			if (APDOctoAIController* Controller = Cast<APDOctoAIController>(Octo->GetController())) Controller->SetCurrentTarget(Target);
		}
		State.bLocked = false;
		Seconds = Config.RockAimSeconds;
		if (Config.RockAimLockSeconds < Config.RockAimSeconds)
		{
			Timers.SetTimer(LockTimer, this, &ThisClass::LockThrowTarget, FMath::Max(Config.RockAimLockSeconds, PDOctoThrowRules::MinTimerSeconds), false);
		}
		break;
	}
	case EThrowStage::Taunt:
		Seconds = Config.RockTauntSeconds;
		break;
	default:
		break;
	}
	SetPhase(EPDOctoAttackPhase::Execute, MakeThrowStep(RockIndex, Stage));
	Timers.SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase, FMath::Max(Seconds, PDOctoThrowRules::MinTimerSeconds), false);
}

void UPDOctoAttackComponent::BeginThrowRecovery()
{
	GetWorld()->GetTimerManager().ClearTimer(LockTimer);
	SetPhase(EPDOctoAttackPhase::Recovery, 0);
	GetWorld()->GetTimerManager().SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase,
		FMath::Max(GetConfig().ThrowRecoverySeconds, PDOctoThrowRules::MinTimerSeconds), false);
}

AActor* UPDOctoAttackComponent::ChooseThrowTarget(const int32 RockIndex)
{
	AActor* Current = AttackTarget.Get();
	if (RockIndex == 0 && IsEligibleTarget(Current))
	{
		LastThrowTarget = Current;
		return Current;
	}
	// 보이는 유효 플레이어를 접속 순서로 모아 직전 표적의 다음 사람을 고른다.
	const APDOcto* Octo = GetOcto();
	TArray<AActor*> Candidates;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Candidate = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (Octo && IsEligibleTarget(Candidate) && HasClearLine(Octo->GetPawnViewLocation(), *Candidate)) Candidates.Add(Candidate);
	}
	AActor* Chosen = nullptr;
	if (!Candidates.IsEmpty())
	{
		const int32 LastIndex = Candidates.IndexOfByKey(LastThrowTarget.Get());
		Chosen = Candidates[LastIndex == INDEX_NONE ? 0 : (LastIndex + 1) % Candidates.Num()];
	}
	else if (IsEligibleTarget(Current))
	{
		Chosen = Current;
	}
	if (Chosen) LastThrowTarget = Chosen;
	return Chosen;
}

void UPDOctoAttackComponent::LockThrowTarget()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(LockTimer);
	if (State.Type != EPDOctoAttackType::Throw || State.Phase != EPDOctoAttackPhase::Execute
		|| GetThrowStage(State.Step) != EThrowStage::Aim || State.bLocked) return;
	const APDOcto* Octo = GetOcto();
	if (!Octo) return;
	// 표적이 유효하면 그 발밑에서 이동을 예측해 앞당긴 지점, 사라졌으면 마지막 고정 지점, 그것도 없으면 몸 정면 바닥으로 던진다(취소하지 않는다).
	const AActor* Target = AttackTarget.Get();
	FVector Goal;
	if (IsEligibleTarget(Target) && FindThrowGoal(*Target, Goal))
	{
		ThrowGoal = PredictThrowGoal(*Target, Goal);
		bHasThrowGoal = true;
	}
	else if (!bHasThrowGoal)
	{
		const float HalfHeight = Octo->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		ThrowGoal = Octo->GetActorLocation() + Octo->GetActorForwardVector().GetSafeNormal2D() * GetConfig().ThrowMinRange
			- FVector(0.0f, 0.0f, HalfHeight);
		bHasThrowGoal = true;
	}
	const FVector Direction = (ThrowGoal - Octo->GetActorLocation()).GetSafeNormal2D();
	if (!Direction.IsNearlyZero()) State.LockedDirection = Direction;
	State.bLocked = true;
}

void UPDOctoAttackComponent::ReleaseRock(const int32 RockIndex)
{
	APDOctoRock* Rock = GetThrowRock(RockIndex);
	if (!Rock || Rock->IsGone()) return;
	// 아직 바닥에 있는 돌은 비행 충돌에서 무시한다(옥토 둘레라 던지는 길에 걸리기 쉽다). 꽂힌 돌은 막는다.
	// 겨눈 표적도 무시한다: 몸통에 먼저 막혀 발밑보다 앞에 꽂히지 않고 발밑 바닥에 꽂혀 범위 피해를 준다. 길을 막은 다른 플레이어에는 꽂힌다.
	TArray<AActor*> Ignored;
	for (const TWeakObjectPtr<APDOctoRock>& Other : ThrowRocks)
	{
		if (APDOctoRock* Actor = Other.Get(); Actor && Actor != Rock && Actor->IsOnGround()) Ignored.Add(Actor);
	}
	if (AActor* Target = AttackTarget.Get()) Ignored.Add(Target);
	// 돌 중심이 고정 지점 바닥보다 돌 반경만큼 위를 지나게 겨눈다(구가 고정 지점 바로 앞 바닥에 먼저 닿지 않게).
	Rock->Launch(ThrowGoal + FVector(0.0f, 0.0f, GetConfig().RockRadius), Ignored);
}

APDOctoRock* UPDOctoAttackComponent::GetThrowRock(const int32 RockIndex) const
{
	return ThrowRocks.IsValidIndex(RockIndex) ? ThrowRocks[RockIndex].Get() : nullptr;
}

void UPDOctoAttackComponent::TickThrow(const float DeltaTime)
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || State.Step == 0) return;
	const EThrowStage Stage = GetThrowStage(State.Step);
	if (Stage == EThrowStage::Grab)
	{
		// 집기: 상체가 돌 쪽으로 비틀고(ABP), 비틀기 한계를 넘을 때만 몸이 돈다.
		TurnWithinTwistLimit(State.LockedDirection, DeltaTime);
		return;
	}
	if (Stage == EThrowStage::Aim && !State.bLocked)
	{
		// 고정 전에는 상체가 표적을 따라 비틀고, 비틀기 한계를 넘을 때만 몸이 돈다. 표적이 사라졌으면 그 자리에서 멈춘다.
		const AActor* Target = AttackTarget.Get();
		if (IsEligibleTarget(Target)) TurnWithinTwistLimit((Target->GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D(), DeltaTime);
		return;
	}
	// 고정 뒤·던진 뒤·도발: 고정 방향(몸이 돌면서 상체 비틀기가 풀린다).
	TurnToward(State.LockedDirection, DeltaTime);
}

void UPDOctoAttackComponent::TurnWithinTwistLimit(const FVector& Direction, const float DeltaTime)
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || Direction.IsNearlyZero()) return;
	// 방향이 비틀기 한계 안이면 몸은 그대로 두고, 넘으면 한계 안으로 들어올 만큼만 돈다.
	const float TargetYaw = Direction.Rotation().Yaw;
	const float Delta = FMath::FindDeltaAngleDegrees(Octo->GetActorRotation().Yaw, TargetYaw);
	const float Limit = FMath::Max(GetConfig().ThrowAimTwistLimitDegrees, 0.0f);
	if (FMath::Abs(Delta) > Limit) TurnToward(FRotator(0.0f, TargetYaw - FMath::Sign(Delta) * Limit, 0.0f).Vector(), DeltaTime);
}

// ---------------------------------------------------------------------------
// 돌 솟음·꽂힘·정리 (서버)

int32 UPDOctoAttackComponent::SpawnRocks()
{
	APDOcto* Octo = GetOcto();
	UWorld* World = GetWorld();
	if (!Octo || !World) return 0;
	const UPDOctoConfigData& Config = GetConfig();
	const int32 Count = GetRockCount();
	UClass* RockClass = Config.RockClass ? Config.RockClass.Get() : APDOctoRock::StaticClass();
	// 고리는 고정 방향 기준으로 같은 간격. 반 칸 돌려 정면(던지는 쪽)에 돌이 서지 않게 한다.
	const float BaseYaw = FVector(GetStrikeDirection()).Rotation().Yaw + 180.0f / FMath::Max(Count, 1);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float SlotYaw = BaseYaw + 360.0f * Index / Count;
		FVector Ground;
		bool bFound = false;
		for (int32 Shift = 0; Shift <= PDOctoThrowRules::SpotShiftSteps * 2 && !bFound; ++Shift)
		{
			// 0, +1, -1, +2, -2 … 칸씩 옆으로 옮겨 본다.
			const int32 Side = (Shift + 1) / 2 * (Shift % 2 == 1 ? 1 : -1);
			bFound = FindRockSpot(SlotYaw + Side * PDOctoThrowRules::SpotShiftDegrees, Ground);
		}
		if (!bFound) continue;
		FActorSpawnParameters Params;
		Params.Owner = Octo;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APDOctoRock* Rock = World->SpawnActor<APDOctoRock>(RockClass, Ground,
			FRotator(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f), Params);
		if (!Rock) continue;
		Rock->BeginRising(Ground, Config.RockRiseSeconds);
		ThrowRocks.Add(Rock);
		AllRocks.Add(Rock);
	}
	return ThrowRocks.Num();
}

bool UPDOctoAttackComponent::FindRockSpot(const float Yaw, FVector& OutGround) const
{
	const APDOcto* Octo = GetOcto();
	const UCharacterMovementComponent* Movement = Octo ? Octo->GetCharacterMovement() : nullptr;
	if (!Movement) return false;
	const UPDOctoConfigData& Config = GetConfig();
	const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	const float Radius = Config.RockRadius;
	const FVector Center = Octo->GetActorLocation();
	const FVector Direction = FRotator(0.0f, Yaw, 0.0f).Vector();
	const FVector SpotXY = Center + Direction * (Capsule->GetScaledCapsuleRadius() + Config.RockRingDistance + Radius);
	if (!Octo->IsInsideArena(SpotXY)) return false;

	// 옥토 발 높이 근처의 걸을 수 있는 바닥(다른 층·낭떠러지 제외).
	const float FootZ = Center.Z - Capsule->GetScaledCapsuleHalfHeight();
	const float HeightRange = Movement->MaxStepHeight * PDOctoThrowRules::SpotHeightSteps;
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	FHitResult Floor;
	if (!GetWorld()->LineTraceSingleByChannel(Floor, FVector(SpotXY.X, SpotXY.Y, FootZ + HeightRange),
		FVector(SpotXY.X, SpotXY.Y, FootZ - HeightRange), Channel, Params, Responses) || !Movement->IsWalkable(Floor))
	{
		return false;
	}
	const FVector Ground = Floor.ImpactPoint;

	// 옥토에서 그 자리까지 벽이 없어야 한다(벽 너머에 솟지 않게).
	FCollisionQueryParams LineParams(SCENE_QUERY_STAT(PDOctoRockSpot), false, Octo);
	const FVector SpotCenter = Ground + FVector(0.0f, 0.0f, Radius + PDOctoThrowRules::GroundClearance);
	if (GetWorld()->LineTraceTestByChannel(Center, SpotCenter, ECC_Visibility, LineParams)) return false;
	// 자리에 장애물·플레이어·다른 돌이 없어야 한다(돌의 오브젝트 유형 채널 기준, 겹침 전용 Trigger는 무시).
	if (GetWorld()->OverlapBlockingTestByChannel(SpotCenter, FQuat::Identity, ECC_WorldDynamic, FCollisionShape::MakeSphere(Radius), LineParams))
	{
		return false;
	}
	OutGround = Ground;
	return true;
}

int32 UPDOctoAttackComponent::HandleRockImpact(const AActor& Rock, const FVector& Center, TArray<AActor*>* OutHitActors)
{
	// 돌마다 한 번(돌마다 새 기록). 꽂힌 돌 자신은 가림 검사에서 무시한다.
	TSet<TObjectKey<AActor>> Hits;
	const int32 Applied = ApplyAreaStrike(Center, GetConfig().RockImpact, Hits, &Rock);
	if (OutHitActors)
	{
		for (const TObjectKey<AActor>& Key : Hits)
		{
			if (AActor* Hit = Key.ResolveObjectPtr()) OutHitActors->Add(Hit);
		}
	}
	return Applied;
}

void UPDOctoAttackComponent::ClearRocks()
{
	for (const TWeakObjectPtr<APDOctoRock>& Rock : AllRocks)
	{
		if (APDOctoRock* Actor = Rock.Get()) Actor->Despawn();
	}
	AllRocks.Reset();
	ThrowRocks.Reset();
}

// ---------------------------------------------------------------------------
// 투척 동작 연출 (모든 기기, 데디케이티드 서버 제외)

void UPDOctoAttackComponent::PresentThrow(const float ElapsedSeconds)
{
	const UPDOctoConfigData& Config = GetConfig();
	switch (State.Phase)
	{
	case EPDOctoAttackPhase::Windup:
		PlayWindupClips(EClipSet::ThrowSlam, Config.ThrowSlamSeconds, ElapsedSeconds);
		return;
	case EPDOctoAttackPhase::Execute:
		if (State.Step == 0)
		{
			// 내려찍는 순간 옥토 발밑(모래바람). 늦게 받은 참가자에게는 다시 띄우지 않는다.
			if (const APDOcto* Octo = GetOcto(); Octo && ElapsedSeconds < PDOctoThrowRules::LateFXSeconds)
			{
				PDOctoFX::SpawnAtLocation(this, Config.ThrowSlamFX.System, FindFXGround(Octo->GetActorLocation()),
					FRotator(0.0f, GetStrikeDirection().Rotation().Yaw, 0.0f), Config.ThrowSlamFX.Scale);
				PDOctoFX::PlayCameraShake(this, Config.ThrowSlamShake, Octo->GetActorLocation());
				PlayOctoSounds(Config.ThrowSlamSounds, Octo->GetActorLocation());
			}
			// 포효 소리: 솟음 동작의 포효 순간에 맞춰 낸다(이미 지났으면 내지 않는다).
			const float RoarDelay = Config.ThrowRoarSoundSeconds - ElapsedSeconds;
			if (!Config.ThrowRoarSounds.IsEmpty() && RoarDelay > -PDOctoThrowRules::LateFXSeconds && GetWorld()->GetNetMode() != NM_DedicatedServer)
			{
				GetWorld()->GetTimerManager().SetTimer(ThrowRoarSoundTimer, FTimerDelegate::CreateUObject(this, &ThisClass::PlayThrowRoarSound,
					State.AttackId), FMath::Max(RoarDelay, 0.001f), false);
			}
			PlayWindupClips(EClipSet::ThrowRise, Config.RockRiseSeconds, ElapsedSeconds);
			return;
		}
		switch (GetThrowStage(State.Step))
		{
		case EThrowStage::Grab:
		{
			PlayWindupClips(EClipSet::ThrowGrab, Config.RockGrabSeconds, ElapsedSeconds);
			// 손이 돌을 잡는 순간 그 손 아래 바닥 FX(이미 지났으면 띄우지 않는다).
			const float GrabFXDelay = FMath::Min(Config.RockGrabAttachSeconds, Config.RockGrabSeconds * 0.99f) - ElapsedSeconds;
			if ((Config.RockGrabFX.System || !Config.RockGrabSounds.IsEmpty()) && GrabFXDelay > -PDOctoThrowRules::LateFXSeconds && GetWorld()->GetNetMode() != NM_DedicatedServer)
			{
				GetWorld()->GetTimerManager().SetTimer(RockGrabFXTimer, FTimerDelegate::CreateUObject(this, &ThisClass::SpawnRockGrabFX,
					State.AttackId, State.Step), FMath::Max(GrabFXDelay, 0.001f), false);
			}
			return;
		}
		case EThrowStage::Aim: PlayWindupClips(EClipSet::ThrowAim, Config.RockAimSeconds, ElapsedSeconds); return;
		case EThrowStage::Taunt: PlayWindupClips(EClipSet::ThrowTaunt, Config.RockTauntSeconds, ElapsedSeconds); return;
		default: PlayWindupClips(EClipSet::ThrowFollow, Config.RockFollowSeconds, ElapsedSeconds); return;
		}
	case EPDOctoAttackPhase::Recovery:
		PlayClips(EClipSet::ThrowRecovery, ElapsedSeconds, 1.0f);
		return;
	default:
		return;
	}
}

void UPDOctoAttackComponent::SpawnRockGrabFX(const uint8 AttackId, const uint8 Step)
{
	// 그 투척의 같은 집기 단계일 때만.
	if (State.AttackId != AttackId || State.Type != EPDOctoAttackType::Throw || State.Phase != EPDOctoAttackPhase::Execute || State.Step != Step) return;
	const APDOcto* Octo = GetOcto();
	if (!Octo) return;
	const UPDOctoConfigData& Config = GetConfig();
	// 돌을 쥐는 손 아래 바닥. 손 뼈가 없으면 옥토 발밑.
	FVector Point = Octo->GetActorLocation();
	if (const USkeletalMeshComponent* Mesh = Octo->GetMesh(); Mesh && Mesh->DoesSocketExist(Config.RockGripBone))
	{
		Point = Mesh->GetSocketLocation(Config.RockGripBone);
	}
	PDOctoFX::SpawnAtLocation(this, Config.RockGrabFX.System, FindFXGround(Point),
		FRotator(0.0f, Octo->GetActorRotation().Yaw, 0.0f), Config.RockGrabFX.Scale);
	PlayOctoSounds(Config.RockGrabSounds, Point);
}

void UPDOctoAttackComponent::PlayThrowRoarSound(const uint8 AttackId)
{
	// 그 투척의 솟음 단계일 때만.
	if (State.AttackId != AttackId || State.Type != EPDOctoAttackType::Throw || State.Phase != EPDOctoAttackPhase::Execute || State.Step != 0) return;
	APDOcto* Octo = GetOcto();
	if (!Octo) return;
	PlayOctoSounds(GetConfig().ThrowRoarSounds, Octo->GetActorLocation(), Octo->GetRootComponent());
}

#if !UE_BUILD_SHIPPING
namespace PDOctoDebug
{
	/**
	 * 호스트 머리 위 Height(cm)에서 낙하 좀비 Count마리를 떨어뜨린다(개발용, 좀비 낙하 기반 시험): PD.Octo.DropZombie [Height=1000] [Count=1].
	 * 좀비는 BP_PDZombie_Disruptor(호스트를 쫓음). 비행·일어서기 동작과 재생 속도는 BP_PDZombie_Elite 설정을 빌린다.
	 */
	void DropZombie(const TArray<FString>& Args, UWorld* World)
	{
		const float Height = Args.IsValidIndex(0) ? FMath::Max(100.0f, FCString::Atof(*Args[0])) : 1000.0f;
		const int32 Count = Args.IsValidIndex(1) ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 10) : 1;
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Body = Controller ? Controller->GetPawn() : nullptr;
		if (!Body || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogTemp, Warning, TEXT("PD.Octo.DropZombie: needs the host's own body in a game world."));
			return;
		}
		UClass* ZombieClass = LoadClass<APDZombie>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie_Disruptor.BP_PDZombie_Disruptor_C"));
		UClass* EliteClass = LoadClass<APDZombieElite>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Zombie/Elite/BP_PDZombie_Elite.BP_PDZombie_Elite_C"));
		const APDZombieElite* Elite = EliteClass ? EliteClass->GetDefaultObject<APDZombieElite>() : nullptr;
		if (!ZombieClass || !Elite)
		{
			UE_LOG(LogTemp, Warning, TEXT("PD.Octo.DropZombie: BP_PDZombie_Disruptor or BP_PDZombie_Elite not found."));
			return;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			// 여러 마리면 머리 위 원 둘레에 나눠 놓는다.
			const FVector Offset = Count > 1 ? FRotator(0.0f, 360.0f * Index / Count, 0.0f).Vector() * 200.0f : FVector::ZeroVector;
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			APDZombie* Zombie = World->SpawnActor<APDZombie>(ZombieClass, Body->GetActorLocation() + Offset + FVector(0.0f, 0.0f, Height),
				FRotator(0.0f, Body->GetActorRotation().Yaw, 0.0f), Params);
			if (!Zombie) continue;
			Zombie->SetZombieRole(EPDZombieRole::Disruptor);
			Zombie->SetHomeLocation(Body->GetActorLocation() + Offset);
			if (!Zombie->GetController()) Zombie->SpawnDefaultController();
			if (APDZombieController* AI = Cast<APDZombieController>(Zombie->GetController()))
			{
				AI->AssignDispatchTarget(Body);
				AI->RefreshDecision();
			}
			UPDZombieThrownComponent* Fall = Zombie->FindComponentByClass<UPDZombieThrownComponent>();
			if (!Fall)
			{
				Fall = NewObject<UPDZombieThrownComponent>(Zombie);
				Zombie->AddInstanceComponent(Fall);
				Fall->RegisterComponent();
			}
			const bool bStarted = Fall->StartFall(Elite->GetThrownGetUpAnimation(), Elite->GetThrownGetUpPlayRate(),
				Elite->GetThrownFlightAnimation(), Body);
			UE_LOG(LogTemp, Display, TEXT("PD.Octo.DropZombie: %s at %.0f cm %s"), *Zombie->GetName(), Height,
				bStarted ? TEXT("falling") : TEXT("did not start"));
		}
	}

	FAutoConsoleCommandWithWorldAndArgs DropZombieCommand(
		TEXT("PD.Octo.DropZombie"),
		TEXT("호스트 머리 위에서 낙하 좀비를 떨어뜨린다(개발용): PD.Octo.DropZombie [Height=1000] [Count=1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DropZombie));
}
#endif
