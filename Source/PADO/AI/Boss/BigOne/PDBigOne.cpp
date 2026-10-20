// APDBigOne 구현 중 생명주기·복제·피격 기상, 공격 선택·시작·종료·정리, 공통 판정, 전방 부채꼴
// 도약은 PDBigOneLeap.cpp, Pawn 겹침 완화는 PDBigOnePawnOverlap.cpp에 있다.
#include "PDBigOne.h"

#include "PDBigOneAIController.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Character/PDCharacterBase.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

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
// 공통 판정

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

// ---------------------------------------------------------------------------
// 공격 종료·정리·상태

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
