#include "PDBigOne.h"

#include "PDBigOneAIController.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Character/PDCharacterBase.h"
#include "AIController.h"
#include "AI/NavigationSystemBase.h"
#include "AI/Navigation/NavigationDataInterface.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace PDBigOneRules
{
	/** 착지점·시작점에서 캡슐을 바닥 위로 살짝 띄워 바닥과의 접촉을 장애물로 세지 않는다. */
	constexpr float LeapGroundClearance = 5.0f;
	/** 표적 발밑 지면을 찾을 때 캡슐 바닥 아래로 더 내려가 보는 거리. */
	constexpr float GroundSearchDepth = 300.0f;
	/** 착지 피해의 바닥 가림 검사 시작 높이(착지점 위). */
	constexpr float LeapLineOriginHeight = 50.0f;
	/** 착지 후 겹침 해소 확인 주기. */
	constexpr float OverlapGraceCheckInterval = 0.1f;

	FVector ComputeArcPoint(const FVector& Start, const FVector& End, const float Height, const float Alpha)
	{
		FVector Point = FMath::Lerp(Start, End, Alpha);
		Point.Z += Height * 4.0f * Alpha * (1.0f - Alpha);
		return Point;
	}
}

APDBigOne::APDBigOne(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 도약 비행 중에만 Tick을 켠다.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	AIControllerClass = APDBigOneAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void APDBigOne::BeginPlay()
{
	// 공통 기반이 피해 참여를 먼저 기록하도록 Super 이후에 구독한다.
	Super::BeginPlay();
	// 캡슐 중심이 아닌 발 위치를 저장한다. 큰 캡슐의 중심은 NavMesh 투영 범위를 벗어나 복귀 경로를 찾지 못한다.
	HomeLocation = GetNavAgentLocation();
	// 서버와 클라이언트 모두 겹침 완화를 끝낼 때 되돌릴 원래 응답을 기억한다.
	DefaultPawnResponse = GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn);
	if (!HasAuthority()) return;
	if (!IsValid(Arena))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: Boss Arena is not assigned."), *GetName());
	}
	if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		}
	}
}

void APDBigOne::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(AttackTimer);
	GetWorldTimerManager().ClearTimer(OverlapGraceTimer);
	if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			HealthSet->OnDamaged.Remove(DamagedHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void APDBigOne::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && bLeapFlying) UpdateLeapFlight(DeltaSeconds);
}

bool APDBigOne::IsInsideArena(const FVector& Location) const
{
	return IsValid(Arena) && Arena->ContainsLocation2D(Location);
}

void APDBigOne::HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
	const FGameplayEffectSpec& EffectSpec, const float Damage, const float OldHealth, const float NewHealth)
{
	if (!HasAuthority() || Damage <= 0.0f || NewHealth <= 0.0f || !IsAlive()) return;
	// 잠듦: 첫 유효 피격으로 기상한다. 기상 3초 대기는 StateTree가 맡고, 추가 피격은 다시 시작하지 않는다.
	// 복귀 중: 기존 체력과 참여 기록으로 전투를 재개한다.
	const EPDBossEncounterPhase Phase = GetEncounterPhase();
	if (Phase == EPDBossEncounterPhase::Dormant || Phase == EPDBossEncounterPhase::Returning)
	{
		SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	}
}

void APDBigOne::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDBigOne, AttackState);
	DOREPLIFETIME(APDBigOne, bPawnOverlapGrace);
}

// ---------------------------------------------------------------------------
// 공격 선택

float APDBigOne::GetSurfaceDistance2D(const AActor* Target) const
{
	// 캡슐 표면 사이의 수평 거리로 계산한다.
	return FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()) -
		GetSimpleCollisionRadius() - Target->GetSimpleCollisionRadius();
}

EPDBigOneAttackPattern APDBigOne::SelectAttack(const AActor* Target, FVector& OutLeapGoal)
{
	if (!HasAuthority() || !IsValid(Target) || IsAttacking()) return EPDBigOneAttackPattern::None;
	const float Now = GetWorld()->GetTimeSeconds();
	const float Distance = GetSurfaceDistance2D(Target);

	// 가까운 표적은 부채꼴만 고른다. 재사용 대기 중이면 다른 패턴으로 바꾸지 않는다.
	if (Distance <= ConeRange)
	{
		return Now >= NextConeTime ? EPDBigOneAttackPattern::Cone : EPDBigOneAttackPattern::None;
	}
	if (Distance > LeapMaxRange || Now < NextLeapTime || Now < NextLeapRetryTime) return EPDBigOneAttackPattern::None;

	// 결정 시점 검사가 실패하면 공격하지 않고 도약 검사만 잠시 쉰다.
	if (!FindGroundBelow(Target, OutLeapGoal) || !IsLeapGoalValid(OutLeapGoal) ||
		!HasClearLeapPath(GetActorLocation(), OutLeapGoal))
	{
		NextLeapRetryTime = Now + LeapRetryBlockSeconds;
		return EPDBigOneAttackPattern::None;
	}
	return EPDBigOneAttackPattern::Leap;
}

bool APDBigOne::CanStartAttack(const AActor* Target)
{
	FVector LeapGoal;
	return SelectAttack(Target, LeapGoal) != EPDBigOneAttackPattern::None;
}

bool APDBigOne::StartAttack(AActor* Target)
{
	if (!IsAlive() || GetEncounterPhase() != EPDBossEncounterPhase::Engaged) return false;

	FVector LeapGoal = FVector::ZeroVector;
	switch (SelectAttack(Target, LeapGoal))
	{
	case EPDBigOneAttackPattern::Cone:
		BeginTelegraph(EPDBigOneAttackPattern::Cone, Target->GetActorLocation(), FVector::ZeroVector, ConeTelegraphSeconds);
		GetWorldTimerManager().SetTimer(AttackTimer, this, &ThisClass::ExecuteCone,
			FMath::Max(ConeTelegraphSeconds, KINDA_SMALL_NUMBER), false);
		return true;
	case EPDBigOneAttackPattern::Leap:
		// 결정 순간 찾은 지면 위치를 그대로 착지점으로 고정한다. 이후 표적을 추적하거나 옮기지 않는다.
		BeginTelegraph(EPDBigOneAttackPattern::Leap, LeapGoal, LeapGoal, LeapTelegraphSeconds);
		GetWorldTimerManager().SetTimer(AttackTimer, this, &ThisClass::ExecuteLeap,
			FMath::Max(LeapTelegraphSeconds, KINDA_SMALL_NUMBER), false);
		return true;
	default:
		return false;
	}
}

void APDBigOne::BeginTelegraph(const EPDBigOneAttackPattern Pattern, const FVector& FacingPoint,
	const FVector& LockedGoal, const float TelegraphSeconds)
{
	// 결정 순간 한 번 회전하고 방향을 고정한다. 이후 표적을 따라 돌지 않는다.
	FVector Direction = (FacingPoint - GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = GetActorForwardVector().GetSafeNormal2D();
	const FRotator LockedRotation(0.0f, Direction.Rotation().Yaw, 0.0f);
	if (AController* BossController = GetController())
	{
		if (AAIController* AI = Cast<AAIController>(BossController)) AI->StopMovement();
		BossController->SetControlRotation(LockedRotation);
	}
	SetActorRotation(LockedRotation);
	SetAttackState(Pattern, EPDBigOneAttackPhase::Telegraph, Direction, LockedGoal);
}

// ---------------------------------------------------------------------------
// 전방 부채꼴

void APDBigOne::ExecuteCone()
{
	if (!HasAuthority() || !IsAlive() || AttackState.Pattern != EPDBigOneAttackPattern::Cone) return;
	NextConeTime = GetWorld()->GetTimeSeconds() + ConeCooldownSeconds;
	ApplyConeDamage();
	FinishAttack(ConeRecoverySeconds);
}

void APDBigOne::ApplyConeDamage()
{
	UPDAbilitySystemComponent* SourceASC = GetPDAbilitySystemComponent();
	if (!SourceASC) return;
	TArray<APDCharacterBase*> Candidates;
	TArray<AActor*> IgnoredActors;
	GatherDamageCandidates(Candidates, IgnoredActors);

	const float MinDot = FMath::Cos(FMath::DegreesToRadians(ConeAngleDegrees * 0.5f));
	// 후보마다 한 번만 검사하므로 한 공격에서 플레이어별 피해는 최대 1회다.
	for (APDCharacterBase* Candidate : Candidates)
	{
		if (GetSurfaceDistance2D(Candidate) > ConeRange) continue;
		const FVector ToCandidate = (Candidate->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (FVector::DotProduct(AttackState.LockedDirection, ToCandidate) < MinDot) continue;
		if (!HasClearLine(GetActorLocation(), Candidate, IgnoredActors)) continue;
		if (UPDAbilitySystemComponent* TargetASC = Candidate->GetPDAbilitySystemComponent())
		{
			UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, ConeDamage, this);
		}
	}
}

// ---------------------------------------------------------------------------
// 도약 내려찍기 — 사전 검사

void APDBigOne::GetObstacleQuery(ECollisionChannel& OutChannel, FCollisionQueryParams& OutParams,
	FCollisionResponseParams& OutResponses) const
{
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	OutChannel = Capsule->GetCollisionObjectType();
	OutParams = FCollisionQueryParams(SCENE_QUERY_STAT(PDBigOneLeap), false, this);
	OutResponses = FCollisionResponseParams(Capsule->GetCollisionResponseToChannels());
	// 겹침 완화 중이어도 원래 Pawn 응답으로 검사한다. 플레이어가 아닌 Pawn은 장애물이다.
	OutResponses.CollisionResponse.SetResponse(ECC_Pawn, DefaultPawnResponse.GetValue());
	// 플레이어만 착지 공간과 비행 경로의 장애물로 보지 않는다.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APawn* PlayerPawn = It->IsValid() ? It->Get()->GetPawn() : nullptr)
		{
			OutParams.AddIgnoredActor(PlayerPawn);
		}
	}
}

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

// ---------------------------------------------------------------------------
// 공통 피해·상태

void APDBigOne::GatherDamageCandidates(TArray<APDCharacterBase*>& OutCandidates, TArray<AActor*>& OutIgnoredActors) const
{
	// 살아 있거나 기절한 플레이어가 후보다. 플레이어는 가림 검사에서 서로를 가리지 않는다.
	OutCandidates.Reset();
	OutIgnoredActors.Reset();
	OutIgnoredActors.Add(const_cast<APDBigOne*>(this));
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APDCharacterBase* Candidate = It->IsValid() ? Cast<APDCharacterBase>(It->Get()->GetPawn()) : nullptr;
		if (!Candidate || Candidate->IsDead()) continue;
		OutCandidates.AddUnique(Candidate);
		OutIgnoredActors.Add(Candidate);
	}
}

bool APDBigOne::HasClearLine(const FVector& Start, const AActor* Target, const TArray<AActor*>& IgnoredActors) const
{
	// 시작점에서 플레이어 몸통 중앙까지 Visibility 선 검사 한 번. 막히면 피해가 없다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBigOneAttackCover), false, this);
	Params.AddIgnoredActors(IgnoredActors);
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, Start, Target->GetActorLocation(), ECC_Visibility, Params);
}

void APDBigOne::FinishAttack(const float RecoverySeconds)
{
	GetWorldTimerManager().ClearTimer(AttackTimer);
	LastAttackRecoverySeconds = RecoverySeconds;
	SetAttackState(EPDBigOneAttackPattern::None, EPDBigOneAttackPhase::Telegraph,
		AttackState.LockedDirection, AttackState.LockedGoal);
}

void APDBigOne::StopBossActions_Implementation()
{
	// 사망·레이드 종료는 즉시 중단하고, 중앙 도착 초기화는 공격 타이머까지 초기화한다.
	GetWorldTimerManager().ClearTimer(AttackTimer);
	NextConeTime = 0.0f;
	NextLeapTime = 0.0f;
	NextLeapRetryTime = 0.0f;
	LastAttackRecoverySeconds = 0.0f;
	bWaitingForAbortLanding = false;
	const bool bDead = IsDead();
	if (bLeapFlying)
	{
		bLeapFlying = false;
		SetActorTickEnabled(false);
		// 레이드 종료는 중력을 복귀시킨다. 사망은 체력 컴포넌트가 이동을 이미 멈췄으므로 이동 모드를 바꾸지 않는다.
		if (!bDead) GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	}
	if (bDead)
	{
		// 사망 시 캡슐 충돌이 꺼지므로 겹침 확인을 끝내고 타이머를 정리한다.
		EndPawnOverlapGrace();
	}
	else
	{
		// 이미 중단 후 낙하 중인 경우도 포함한다. 확인은 지면에 내려온 뒤에만 복구한다.
		BeginPawnOverlapGraceCheck();
	}
	if (AttackState.Pattern != EPDBigOneAttackPattern::None)
	{
		SetAttackState(EPDBigOneAttackPattern::None, EPDBigOneAttackPhase::Telegraph,
			AttackState.LockedDirection, AttackState.LockedGoal);
	}
}

void APDBigOne::SetAttackState(const EPDBigOneAttackPattern Pattern, const EPDBigOneAttackPhase Phase,
	const FVector& LockedDirection, const FVector& LockedGoal)
{
	AttackState.Pattern = Pattern;
	AttackState.Phase = Phase;
	AttackState.LockedDirection = LockedDirection;
	AttackState.LockedGoal = LockedGoal;
	BP_AttackStateChanged(AttackState);
	ForceNetUpdate();
}

void APDBigOne::OnRep_AttackState()
{
	BP_AttackStateChanged(AttackState);
}

// ---------------------------------------------------------------------------
// 도약 중·착지 후 Pawn 겹침 완화

void APDBigOne::SetPawnOverlapGrace(const bool bEnable)
{
	if (bPawnOverlapGrace == bEnable) return;
	bPawnOverlapGrace = bEnable;
	ApplyPawnCollisionResponse();
	ForceNetUpdate();
}

void APDBigOne::ApplyPawnCollisionResponse()
{
	// 완화 중에도 Overlap으로 두어 겹침은 계속 감지되고, 막지만 않는다.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,
		bPawnOverlapGrace ? ECR_Overlap : DefaultPawnResponse.GetValue());
}

void APDBigOne::OnRep_PawnOverlapGrace()
{
	ApplyPawnCollisionResponse();
}

void APDBigOne::BeginPawnOverlapGraceCheck()
{
	if (!HasAuthority() || !bPawnOverlapGrace) return;
	GetWorldTimerManager().SetTimer(OverlapGraceTimer, this, &ThisClass::CheckPawnOverlapGrace,
		PDBigOneRules::OverlapGraceCheckInterval, true);
	CheckPawnOverlapGrace();
}

void APDBigOne::CheckPawnOverlapGrace()
{
	// 낙하 중 사망한 경우: 이동과 캡슐 충돌이 꺼지므로 더 확인하지 않는다.
	if (IsDead())
	{
		EndPawnOverlapGrace();
		return;
	}
	// 비행·낙하 중에는 복구하지 않는다. 공중에서 복구하면 내려오면서 플레이어 위에 겹칠 수 있다.
	// Landed가 오지 않아도 낙하가 끝나면 이 확인이 이어서 복구한다.
	if (bLeapFlying || GetCharacterMovement()->IsFalling() || GetCharacterMovement()->IsFlying()) return;
	if (IsOverlappingAnyPlayer()) return;
	EndPawnOverlapGrace();
}

void APDBigOne::EndPawnOverlapGrace()
{
	GetWorldTimerManager().ClearTimer(OverlapGraceTimer);
	SetPawnOverlapGrace(false);
}

bool APDBigOne::IsOverlappingAnyPlayer() const
{
	// 캡슐의 충돌 응답과 관계없이 Pawn 오브젝트를 직접 질의한다.
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBigOneOverlapGrace), false, this);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Capsule->GetComponentLocation(), Capsule->GetComponentQuat(),
		FCollisionObjectQueryParams(ECC_Pawn), Capsule->GetCollisionShape(), Params);
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const APawn* Pawn = Cast<APawn>(Overlap.GetActor());
		if (Pawn && Pawn->IsPlayerControlled()) return true;
	}
	return false;
}
