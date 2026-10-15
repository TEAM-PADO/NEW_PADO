#include "PDFirstBoss.h"

#include "PDBossArena.h"
#include "PDBossAttackHitbox.h"
#include "PDFirstBossAIController.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace PDFirstBossRules
{
	FCollisionResponseParams ObstacleQueryResponses()
	{
		FCollisionResponseParams Responses;
		// 이동 경로에서는 Pawn을 무시한다. 착지 피해는 별도 히트박스가 판정한다.
		Responses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		return Responses;
	}

	constexpr float Wake = 3.0f;
	constexpr float NoActivePlayersBeforeReturn = 10.0f;
	constexpr float LastSeenMemory = 5.0f;
	constexpr float HiddenBeforeCharge = 0.5f;
	constexpr float ConeRange = 800.0f;
	constexpr float ConeDamage = 25.0f;
	constexpr float ConeHalfAngle = 50.0f;
	constexpr float ConeTelegraph = 1.2f;
	constexpr float ConeRecovery = 2.0f;
	constexpr float ConeCooldown = 4.0f;
	constexpr float ChargeMinRange = 400.0f;
	constexpr float ChargeMaxRange = 2500.0f;
	constexpr float ChargeDamage = 40.0f;
	constexpr float ChargeTelegraph = 2.0f;
	constexpr float ChargeRecovery = 3.0f;
	constexpr float ChargeCooldown = 10.0f;
	constexpr float LeapMaxRange = 3000.0f;
	constexpr float LeapDamage = 40.0f;
	constexpr float LeapTelegraph = 2.0f;
	constexpr float LeapFlight = 1.5f;
	constexpr float LeapRecovery = 3.0f;
	constexpr float LeapCooldown = 14.0f;
	constexpr float FailedRecovery = 1.0f;
	constexpr float FailedRetry = 2.0f;
	constexpr float ImpactWindow = 0.1f;
	constexpr float FacingTurnRate = 360.0f;
}

APDFirstBoss::APDFirstBoss(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	AIControllerClass = APDFirstBossAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void APDFirstBoss::BeginPlay()
{
	Super::BeginPlay();
	HomeLocation = GetActorLocation();
	// 공격 방향은 보스가 직접 정한다. CharacterMovement가 이를 덮어쓰지 않게 한다.
	bUseControllerRotationYaw = false;
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = false;
	}
	if (HasAuthority())
	{
		if (!IsValid(Arena))
		{
			UE_LOG(LogTemp, Warning, TEXT("%s: Boss Arena is not assigned."), *GetName());
		}
		if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
			{
				HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
			}
		}
	}
}

void APDFirstBoss::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDFirstBoss, ActionSnapshot);
}

bool APDFirstBoss::IsInsideArena_Implementation(const FVector& Location) const
{
	return IsValid(Arena) && Arena->ContainsLocation2D(Location);
}

void APDFirstBoss::HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
	const FGameplayEffectSpec& EffectSpec, const float Damage, const float OldHealth, const float NewHealth)
{
	if (!HasAuthority()) return;
	if (NewHealth <= 0.0f || IsDead())
	{
		StopBossActions();
		return;
	}
	if (Damage <= 0.0f ||
		GetStartingPlayerCount() <= 0 || GetEncounterPhase() == EPDBossEncounterPhase::RaidEnded) return;
	if (ActionSnapshot.Action == EPDFirstBossAction::Sleeping)
	{
		if (!SetEncounterPhase(EPDBossEncounterPhase::Engaged)) return;
		NoActivePlayerSeconds = 0.0f;
		ArenaCheckAccumulator = 0.25f;
		SetAction(EPDFirstBossAction::Waking);
		GetWorldTimerManager().SetTimer(ActionTimer, this, &ThisClass::FinishWake,
			PDFirstBossRules::Wake, false);
	}
	else if (ActionSnapshot.Action == EPDFirstBossAction::Returning)
	{
		if (APDFirstBossAIController* AI = Cast<APDFirstBossAIController>(GetController())) AI->StopMovement();
		SetEncounterPhase(EPDBossEncounterPhase::Engaged);
		SetAction(EPDFirstBossAction::Deciding);
	}
}

void APDFirstBoss::FinishWake()
{
	if (HasAuthority() && IsAlive() && ActionSnapshot.Action == EPDFirstBossAction::Waking)
	{
		SetAction(EPDFirstBossAction::Deciding);
	}
}

void APDFirstBoss::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || !IsAlive() || GetStartingPlayerCount() <= 0 ||
		GetEncounterPhase() == EPDBossEncounterPhase::RaidEnded) return;
	APDFirstBossAIController* AI = Cast<APDFirstBossAIController>(GetController());
	if (!AI) return;
	if (ActionSnapshot.Action == EPDFirstBossAction::Sleeping) return;
	ArenaCheckAccumulator += DeltaSeconds;
	if (ArenaCheckAccumulator >= 0.25f)
	{
		bHasActivePlayerInArena = AI->HasActivePlayerInArena();
		NoActivePlayerSeconds = bHasActivePlayerInArena ? 0.0f : NoActivePlayerSeconds + ArenaCheckAccumulator;
		ArenaCheckAccumulator = 0.0f;
	}

	switch (ActionSnapshot.Action)
	{
	case EPDFirstBossAction::Deciding:
	case EPDFirstBossAction::Moving:
		if (GetWorld()->GetTimeSeconds() >= NextDecisionTime)
		{
			NextDecisionTime = GetWorld()->GetTimeSeconds() + 0.25f;
			UpdateDecision();
		}
		break;
	case EPDFirstBossAction::Attacking:
		if (ActionSnapshot.Attack == EPDFirstBossAttack::Charge) UpdateCharge(DeltaSeconds);
		else if (ActionSnapshot.Attack == EPDFirstBossAttack::Leap) UpdateLeap(DeltaSeconds);
		break;
	case EPDFirstBossAction::Returning:
		UpdateReturn();
		break;
	default:
		break;
	}
	UpdateFacing(DeltaSeconds, *AI);
}

void APDFirstBoss::UpdateFacing(const float DeltaSeconds, const APDFirstBossAIController& AI)
{
	FVector FocusLocation;
	if (ActionSnapshot.Action == EPDFirstBossAction::Deciding ||
		ActionSnapshot.Action == EPDFirstBossAction::Moving)
	{
		if (!IsValid(AI.GetTarget())) return;
		FocusLocation = AI.IsTargetVisible() ? AI.GetTarget()->GetActorLocation() : AI.GetLastSeenLocation();
	}
	else if (ActionSnapshot.Action == EPDFirstBossAction::Returning)
	{
		FocusLocation = HomeLocation;
	}
	else
	{
		return;
	}

	const FVector Direction = (FocusLocation - GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) return;
	const FRotator Facing = FMath::RInterpConstantTo(GetActorRotation(), Direction.Rotation(),
		DeltaSeconds, PDFirstBossRules::FacingTurnRate);
	SetActorRotation(FRotator(0.0f, Facing.Yaw, 0.0f));
}

void APDFirstBoss::UpdateDecision()
{
	APDFirstBossAIController* AI = Cast<APDFirstBossAIController>(GetController());
	if (!AI) return;
	AI->RefreshTarget();
	if (NoActivePlayerSeconds >= PDFirstBossRules::NoActivePlayersBeforeReturn)
	{
		BeginReturn();
		return;
	}
	AActor* Target = AI->GetTarget();
	if (!IsValid(Target))
	{
		AI->StopMovement();
		SetAction(EPDFirstBossAction::Deciding);
		return;
	}
	const bool bVisible = AI->IsTargetVisible();
	const FVector Goal = bVisible ? Target->GetActorLocation() : AI->GetLastSeenLocation();
	const float Distance = FVector::Dist2D(GetActorLocation(), Goal);
	if (bVisible)
	{
		if (Distance <= PDFirstBossRules::ConeRange && IsAttackReady(EPDFirstBossAttack::Cone) &&
			StartAttack(EPDFirstBossAttack::Cone, Goal)) return;
		if (Distance > PDFirstBossRules::ConeRange && Distance <= PDFirstBossRules::LeapMaxRange &&
			IsAttackReady(EPDFirstBossAttack::Leap) && StartAttack(EPDFirstBossAttack::Leap, Goal)) return;
	}
	else if (AI->HasRecentLastSeen(PDFirstBossRules::LastSeenMemory) &&
		AI->GetSecondsSinceLastSeen() >= PDFirstBossRules::HiddenBeforeCharge &&
		Distance >= PDFirstBossRules::ChargeMinRange && Distance <= PDFirstBossRules::ChargeMaxRange &&
		IsAttackReady(EPDFirstBossAttack::Charge) && StartAttack(EPDFirstBossAttack::Charge, Goal))
	{
		return;
	}
	if (!bVisible && !AI->HasRecentLastSeen(PDFirstBossRules::LastSeenMemory))
	{
		AI->StopMovement();
		SetAction(EPDFirstBossAction::Deciding);
		return;
	}
	if (GetWorld()->GetTimeSeconds() >= NextMoveRequestTime ||
		FVector::DistSquared2D(Goal, LastMoveGoal) > FMath::Square(100.0f))
	{
		AI->MoveToLocation(Goal, bVisible ? 300.0f : 150.0f);
		LastMoveGoal = Goal;
		NextMoveRequestTime = GetWorld()->GetTimeSeconds() + 1.0f;
	}
	SetAction(EPDFirstBossAction::Moving);
}

void APDFirstBoss::BeginReturn()
{
	APDFirstBossAIController* AI = Cast<APDFirstBossAIController>(GetController());
	if (!AI || !SetEncounterPhase(EPDBossEncounterPhase::Returning)) return;
	AI->MoveToLocation(HomeLocation, HomeAcceptanceRadius);
	NextMoveRequestTime = GetWorld()->GetTimeSeconds() + 2.0f;
	SetAction(EPDFirstBossAction::Returning);
}

void APDFirstBoss::UpdateReturn()
{
	APDFirstBossAIController* AI = Cast<APDFirstBossAIController>(GetController());
	if (!AI) return;
	if (bHasActivePlayerInArena)
	{
		AI->StopMovement();
		SetEncounterPhase(EPDBossEncounterPhase::Engaged);
		SetAction(EPDFirstBossAction::Deciding);
		return;
	}
	if (FVector::DistSquared2D(GetActorLocation(), HomeLocation) <= FMath::Square(HomeAcceptanceRadius))
	{
		AI->StopMovement();
		if (ResetEncounterAtHome()) SetAction(EPDFirstBossAction::Sleeping);
		return;
	}
	if (GetWorld()->GetTimeSeconds() >= NextMoveRequestTime)
	{
		AI->MoveToLocation(HomeLocation, HomeAcceptanceRadius);
		NextMoveRequestTime = GetWorld()->GetTimeSeconds() + 2.0f;
	}
}

bool APDFirstBoss::IsAttackReady(const EPDFirstBossAttack Pattern) const
{
	const float Now = GetWorld()->GetTimeSeconds();
	switch (Pattern)
	{
	case EPDFirstBossAttack::Cone: return ConeHitboxClass && Now >= NextConeTime;
	case EPDFirstBossAttack::Charge: return ChargeHitboxClass && Now >= NextChargeTime && Now >= NextChargePathCheckTime;
	case EPDFirstBossAttack::Leap: return LeapHitboxClass && Now >= NextLeapTime && Now >= NextLeapPathCheckTime;
	default: return false;
	}
}

bool APDFirstBoss::StartAttack(const EPDFirstBossAttack Pattern, const FVector& Goal)
{
	if (!HasAuthority() || !IsAlive() || !IsAttackReady(Pattern)) return false;
	if (Pattern == EPDFirstBossAttack::Charge && !HasClearMovementPath(Goal, false))
	{
		NextChargePathCheckTime = GetWorld()->GetTimeSeconds() + PDFirstBossRules::FailedRetry;
		return false;
	}
	if (Pattern == EPDFirstBossAttack::Leap && !HasClearMovementPath(Goal, true))
	{
		NextLeapPathCheckTime = GetWorld()->GetTimeSeconds() + PDFirstBossRules::FailedRetry;
		return false;
	}
	FVector Direction = (Goal - GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero() && Pattern == EPDFirstBossAttack::Cone)
	{
		Direction = GetActorForwardVector().GetSafeNormal2D();
	}
	if (Direction.IsNearlyZero()) return false;
	if (APDFirstBossAIController* AI = Cast<APDFirstBossAIController>(GetController())) AI->StopMovement();
	ActionSnapshot.LockedGoal = Goal;
	ActionSnapshot.LockedDirection = Direction;
	SetActorRotation(Direction.Rotation());
	SetAction(EPDFirstBossAction::Telegraphing, Pattern);
	const float Telegraph = Pattern == EPDFirstBossAttack::Cone ? PDFirstBossRules::ConeTelegraph :
		Pattern == EPDFirstBossAttack::Charge ? PDFirstBossRules::ChargeTelegraph : PDFirstBossRules::LeapTelegraph;
	GetWorldTimerManager().SetTimer(ActionTimer, this, &ThisClass::ExecuteAttack, Telegraph, false);
	return true;
}

void APDFirstBoss::ExecuteAttack()
{
	if (!HasAuthority() || !IsAlive() || ActionSnapshot.Action != EPDFirstBossAction::Telegraphing) return;
	const float Now = GetWorld()->GetTimeSeconds();
	switch (ActionSnapshot.Attack)
	{
	case EPDFirstBossAttack::Cone: NextConeTime = Now + PDFirstBossRules::ConeCooldown; break;
	case EPDFirstBossAttack::Charge: NextChargeTime = Now + PDFirstBossRules::ChargeCooldown; break;
	case EPDFirstBossAttack::Leap: NextLeapTime = Now + PDFirstBossRules::LeapCooldown; break;
	default: return;
	}
	AttackStartLocation = GetActorLocation();
	FlightElapsed = 0.0f;
	SetAction(EPDFirstBossAction::Attacking, ActionSnapshot.Attack);
	if (ActionSnapshot.Attack == EPDFirstBossAttack::Cone || ActionSnapshot.Attack == EPDFirstBossAttack::Charge)
	{
		ActiveHitbox = SpawnHitbox(ActionSnapshot.Attack, GetActorLocation());
		if (!ActiveHitbox) { FinishAttack(true); return; }
		if (!ActiveHitbox->ActivateDamage()) { FinishAttack(true); return; }
		if (ActionSnapshot.Attack == EPDFirstBossAttack::Cone)
		{
			GetWorldTimerManager().SetTimer(ActionTimer, this, &ThisClass::FinishSuccessfulAttack,
				PDFirstBossRules::ImpactWindow, false);
		}
	}
}

void APDFirstBoss::UpdateCharge(const float DeltaSeconds)
{
	const float Remaining = FVector::Dist2D(GetActorLocation(), ActionSnapshot.LockedGoal);
	if (Remaining <= 30.0f) { FinishAttack(false); return; }
	const float Step = FMath::Min(ChargeSpeed * DeltaSeconds, Remaining);
	const FVector Next = GetActorLocation() + ActionSnapshot.LockedDirection * Step;
	if (IsMovementBlocked(GetActorLocation(), Next))
	{
		FinishAttack(false); // 건물 파괴 전에는 장애물 충돌을 정상 돌진 종료로 처리한다.
		return;
	}
	SetActorLocation(Next, false);
	if (ActiveHitbox) ActiveHitbox->RefreshDamage();
	if (FVector::DistSquared2D(GetActorLocation(), ActionSnapshot.LockedGoal) <= FMath::Square(30.0f))
	{
		FinishAttack(false);
	}
}

void APDFirstBoss::UpdateLeap(const float DeltaSeconds)
{
	FlightElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp(FlightElapsed / PDFirstBossRules::LeapFlight, 0.0f, 1.0f);
	FVector Next = FMath::Lerp(AttackStartLocation, ActionSnapshot.LockedGoal, Alpha);
	Next.Z += LeapArcHeight * 4.0f * Alpha * (1.0f - Alpha);
	if (IsMovementBlocked(GetActorLocation(), Next))
	{
		FinishAttack(true);
		return;
	}
	SetActorLocation(Next, false); // 플레이어 몸체는 이동을 막지 않고 착지 히트박스가 판정한다.
	if (Alpha >= 1.0f && !ActiveHitbox)
	{
		ActiveHitbox = SpawnHitbox(EPDFirstBossAttack::Leap, ActionSnapshot.LockedGoal);
		if (!ActiveHitbox) { FinishAttack(true); return; }
		if (!ActiveHitbox->ActivateDamage()) { FinishAttack(true); return; }
		GetWorldTimerManager().SetTimer(ActionTimer, this, &ThisClass::FinishSuccessfulAttack,
			PDFirstBossRules::ImpactWindow, false);
	}
}

void APDFirstBoss::FinishSuccessfulAttack()
{
	FinishAttack(false);
}

void APDFirstBoss::FinishAttack(const bool bMovementFailed)
{
	if (ActionSnapshot.Action != EPDFirstBossAction::Attacking) return;
	const EPDFirstBossAttack Pattern = ActionSnapshot.Attack;
	ClearHitbox();
	if (bMovementFailed)
	{
		if (Pattern == EPDFirstBossAttack::Charge) NextChargePathCheckTime = GetWorld()->GetTimeSeconds() + PDFirstBossRules::FailedRetry;
		if (Pattern == EPDFirstBossAttack::Leap) NextLeapPathCheckTime = GetWorld()->GetTimeSeconds() + PDFirstBossRules::FailedRetry;
	}
	SetAction(EPDFirstBossAction::Recovering, Pattern);
	const float Recovery = bMovementFailed ? PDFirstBossRules::FailedRecovery :
		Pattern == EPDFirstBossAttack::Cone ? PDFirstBossRules::ConeRecovery :
		Pattern == EPDFirstBossAttack::Charge ? PDFirstBossRules::ChargeRecovery : PDFirstBossRules::LeapRecovery;
	GetWorldTimerManager().SetTimer(ActionTimer, this, &ThisClass::FinishRecovery, Recovery, false);
}

void APDFirstBoss::FinishRecovery()
{
	if (HasAuthority() && IsAlive() && ActionSnapshot.Action == EPDFirstBossAction::Recovering)
	{
		SetAction(EPDFirstBossAction::Deciding);
	}
}

bool APDFirstBoss::IsMovementBlocked(const FVector& Start, const FVector& End) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDFirstBossMovement), false, this);
	const FCollisionResponseParams Responses = PDFirstBossRules::ObstacleQueryResponses();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(GetCapsuleComponent()->GetScaledCapsuleRadius(),
		GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	return GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_WorldStatic, Shape, Params, Responses) ||
		GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_WorldDynamic, Shape, Params, Responses);
}

bool APDFirstBoss::HasClearMovementPath(const FVector& Goal, const bool bCheckLanding) const
{
	if (!IsInsideArena(Goal)) return false;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDFirstBossPath), false, this);
	const FCollisionResponseParams Responses = PDFirstBossRules::ObstacleQueryResponses();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(GetCapsuleComponent()->GetScaledCapsuleRadius(),
		GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (bCheckLanding)
	{
		return !GetWorld()->OverlapBlockingTestByChannel(Goal, FQuat::Identity, ECC_WorldStatic, Shape, Params, Responses) &&
			!GetWorld()->OverlapBlockingTestByChannel(Goal, FQuat::Identity, ECC_WorldDynamic, Shape, Params, Responses);
	}
	return !IsMovementBlocked(GetActorLocation(), Goal);
}

APDBossAttackHitbox* APDFirstBoss::SpawnHitbox(const EPDFirstBossAttack Pattern, const FVector& Location)
{
	TSubclassOf<APDBossAttackHitbox> HitboxClass = Pattern == EPDFirstBossAttack::Cone ? ConeHitboxClass :
		Pattern == EPDFirstBossAttack::Charge ? ChargeHitboxClass : LeapHitboxClass;
	if (!HitboxClass) return nullptr;
	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.Instigator = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDBossAttackHitbox* Hitbox = GetWorld()->SpawnActor<APDBossAttackHitbox>(HitboxClass,
		FTransform(ActionSnapshot.LockedDirection.Rotation(), Location), Params);
	if (!Hitbox) return nullptr;
	if (Pattern != EPDFirstBossAttack::Leap)
	{
		Hitbox->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
	}
	const float Damage = Pattern == EPDFirstBossAttack::Cone ? PDFirstBossRules::ConeDamage :
		Pattern == EPDFirstBossAttack::Charge ? PDFirstBossRules::ChargeDamage : PDFirstBossRules::LeapDamage;
	Hitbox->Configure(this, Damage,
		Pattern == EPDFirstBossAttack::Cone ? PDFirstBossRules::ConeHalfAngle : 0.0f);
	return Hitbox;
}

void APDFirstBoss::ClearHitbox()
{
	if (IsValid(ActiveHitbox))
	{
		ActiveHitbox->DeactivateDamage();
		ActiveHitbox->Destroy();
	}
	ActiveHitbox = nullptr;
}

void APDFirstBoss::SetAction(const EPDFirstBossAction NewAction, const EPDFirstBossAttack Pattern)
{
	if (ActionSnapshot.Action == NewAction && ActionSnapshot.Attack == Pattern) return;
	ActionSnapshot.Action = NewAction;
	ActionSnapshot.Attack = Pattern;
	BP_ActionChanged(ActionSnapshot);
	ForceNetUpdate();
}

void APDFirstBoss::OnRep_ActionSnapshot()
{
	BP_ActionChanged(ActionSnapshot);
}

void APDFirstBoss::StopBossActions_Implementation()
{
	GetWorldTimerManager().ClearTimer(ActionTimer);
	ClearHitbox();
	if (APDFirstBossAIController* AI = Cast<APDFirstBossAIController>(GetController())) AI->StopMovement();
	SetAction(IsDead() ? EPDFirstBossAction::Dead : EPDFirstBossAction::Sleeping);
}
