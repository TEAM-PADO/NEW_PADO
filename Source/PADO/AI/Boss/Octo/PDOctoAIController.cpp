#include "PDOctoAIController.h"

#include "PDOcto.h"
#include "PDOctoAttackComponent.h"
#include "PDOctoConfigData.h"
#include "PDOctoPhaseComponent.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "GameFramework/PlayerState.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"

namespace PDOctoIdleWander
{
	/** 돌아다닐 지점을 찾는 시도 횟수(구역 밖·너무 가까운 후보는 버린다). */
	constexpr int32 Attempts = 12;
}

APDOctoAIController::APDOctoAIController()
{
	// AAIController::Tick이 Focus를 ControlRotation에 반영한다.
	PrimaryActorTick.bCanEverTick = true;
	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight"));
	SightConfig->PeripheralVisionAngleDegrees = 75.0f;
	SightConfig->SetMaxAge(1.0f);
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	Perception->ConfigureSense(*SightConfig);
	Perception->SetDominantSense(SightConfig->GetSenseImplementation());
	TargetSensing = CreateDefaultSubobject<UPDAITargetSensingComponent>(TEXT("TargetSensing"));
	SearchSweep = CreateDefaultSubobject<UPDAISearchSweepComponent>(TEXT("SearchSweep"));
	// 같은 층 판단은 마지막 목격 위치 도착 판정(IsSameFloorNear)과 같은 캡슐 반 높이 기준이다.
	SearchSweep->bUseCapsuleHalfHeightAsMaxHeight = true;
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
}

const UPDOctoConfigData& APDOctoAIController::GetConfig() const
{
	return Octo.IsValid() ? Octo->GetConfig() : *GetDefault<UPDOctoConfigData>();
}

void APDOctoAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	Octo = Cast<APDOcto>(InPawn);
	if (!HasAuthority() || !Octo.IsValid()) return;
	bStopped = false;

	// 지각은 교전 중 시야 한계까지 받는다. 전투 전 발견 거리는 FindEngageTarget이 따로 제한한다.
	const UPDOctoConfigData& Config = GetConfig();
	SightConfig->SightRadius = FMath::Max(Config.DetectionRange, Config.CombatSightRange);
	SightConfig->LoseSightRadius = SightConfig->SightRadius + 500.0f;
	Perception->ConfigureSense(*SightConfig);

	Octo->OnBossDied.AddUniqueDynamic(this, &ThisClass::HandleBossDied);
	if (const UPDAbilitySystemComponent* ASC = Octo->GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		}
	}
#if WITH_DEV_AUTOMATION_TESTS
	if (bSkipStateTreeStartForTests) return;
#endif
	// ST_Octo는 BP 컨트롤러의 StateTreeAI에 지정한다. 비어 있으면 컴포넌트가 시작하지 않고 경고를 남긴다.
	StateTreeAI->StartLogic();
}

void APDOctoAIController::OnUnPossess()
{
	StopBehavior();
	Super::OnUnPossess();
}

void APDOctoAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopBehavior();
	Super::EndPlay(EndPlayReason);
}

bool APDOctoAIController::CanAct()
{
	if (bStopped || !HasAuthority() || !Octo.IsValid()) return false;
	const EPDBossEncounterPhase Phase = Octo->GetEncounterPhase();
	if (Phase == EPDBossEncounterPhase::Dead || Phase == EPDBossEncounterPhase::RaidEnded || !Octo->IsAlive())
	{
		StopBehavior();
		return false;
	}
	return true;
}

bool APDOctoAIController::CanEngage() const
{
	// 시작 인원은 InitializeForRaid가 성공할 때만 1 이상이다. 그 전에는 공통 기반이 교전 전환을 거부한다.
	if (bStopped || !Octo.IsValid() || Octo->GetStartingPlayerCount() < 1 || !Octo->IsAlive()) return false;
	const EPDBossEncounterPhase Phase = Octo->GetEncounterPhase();
	return Phase != EPDBossEncounterPhase::Dead && Phase != EPDBossEncounterPhase::RaidEnded;
}

// ---------------------------------------------------------------------------
// 감지

bool APDOctoAIController::IsEligibleTarget(const AActor* Candidate) const
{
	const APDCharacterBase* Body = Cast<APDCharacterBase>(Candidate);
	// 탈출 완료자는 관전으로 빙의가 풀리고, 접속 종료자는 몸이 사라지거나 컨트롤러를 잃는다.
	if (!IsValid(Body) || Body == GetPawn() || !Body->IsPlayerControlled() || !Octo.IsValid()) return false;
	// 기절자는 새 표적으로 고르지 않는다(D04). 구역 밖 플레이어는 표적이 아니다(D13).
	const UPDHealthComponent* Health = Body->GetHealthComponent();
	return (!Health || Health->IsAlive()) && Octo->IsInsideArena(Body->GetActorLocation());
}

const TArray<AActor*>& APDOctoAIController::GetVisibleTargets()
{
	if (VisibleTargetsFrame == GFrameCounter) return VisibleTargets;
	VisibleTargetsFrame = GFrameCounter;
	VisibleTargets.Reset();
	if (!Octo.IsValid()) return VisibleTargets;
#if WITH_DEV_AUTOMATION_TESTS
	if (bUseVisibleOverrideForTests)
	{
		for (AActor* Actor : VisibleOverrideForTests)
		{
			if (IsEligibleTarget(Actor)) VisibleTargets.AddUnique(Actor);
		}
		return VisibleTargets;
	}
#endif
	TargetSensing->CollectVisibleTargets(*this, *Octo, *Perception, CurrentTarget.Get(),
		[this](AActor* Candidate) { return IsEligibleTarget(Candidate); }, VisibleTargets);
	// 수집기는 Perception이 본 대상도 함께 돌려준다. 구역·기절 조건을 한 번 더 건다.
	VisibleTargets.RemoveAll([this](const AActor* Actor) { return !IsEligibleTarget(Actor); });
	return VisibleTargets;
}

AActor* APDOctoAIController::FindEngageTarget(const float DeltaSeconds)
{
	if (!Octo.IsValid()) return nullptr;
	const UPDOctoConfigData& Config = GetConfig();
	// 발견 거리 안에서 연속으로 본 시간만 센다. 조건을 벗어나면 처음부터 다시 센다.
	TArray<AActor*> InRange;
	for (AActor* Actor : GetVisibleTargets())
	{
		if (FVector::DistSquared(Octo->GetActorLocation(), Actor->GetActorLocation()) <= FMath::Square(Config.DetectionRange))
		{
			InRange.Add(Actor);
		}
	}
	for (auto It = SightSeconds.CreateIterator(); It; ++It)
	{
		if (!InRange.Contains(It->Key.Get())) It.RemoveCurrent();
	}
	TArray<AActor*> Discovered;
	for (AActor* Actor : InRange)
	{
		float& Seconds = SightSeconds.FindOrAdd(Actor);
		Seconds += DeltaSeconds;
		if (Seconds >= Config.DetectionSeconds - KINDA_SMALL_NUMBER) Discovered.Add(Actor);
	}
	if (AActor* Seen = TargetSensing->SelectNearestTarget(*Octo, Discovered,
		[this](AActor* Candidate) { return IsEligibleTarget(Candidate); }, false))
	{
		return Seen;
	}
	// 보이지 않는 공격자도 지금 구역 안의 유효 플레이어면 교전을 시작한다. 단서는 한 번만 쓴다.
	return ConsumePendingAttacker();
}

AActor* APDOctoAIController::SelectNearestVisible()
{
	if (!Octo.IsValid()) return nullptr;
	return TargetSensing->SelectNearestTarget(*Octo, GetVisibleTargets(),
		[this](AActor* Candidate) { return IsEligibleTarget(Candidate); }, false);
}

float APDOctoAIController::GetPendingAttackerMaxAge() const
{
	return FMath::Max(0.5f, GetConfig().DecisionIntervalSeconds * 2.0f);
}

AActor* APDOctoAIController::ConsumePendingAttacker()
{
	AActor* Attacker = PendingAttacker.Get();
	PendingAttacker.Reset();
	const UWorld* World = GetWorld();
	if (!World || World->GetTimeSeconds() - PendingAttackerTime > GetPendingAttackerMaxAge()) return nullptr;
	return IsEligibleTarget(Attacker) ? Attacker : nullptr;
}

void APDOctoAIController::ClearEngageClues()
{
	SightSeconds.Reset();
	PendingAttacker.Reset();
}

// ---------------------------------------------------------------------------
// 표적

bool APDOctoAIController::Engage(AActor* Target)
{
	if (!IsEligibleTarget(Target) || !CanEngage() || !Octo->SetEncounterPhase(EPDBossEncounterPhase::Engaged)) return false;
	ClearEngageClues();
	SetCurrentTarget(Target);
	return true;
}

void APDOctoAIController::SetCurrentTarget(AActor* Target)
{
	if (!IsEligibleTarget(Target)) return;
	// 보이거나 방금 피격한 표적이다. 이후 시야를 잃으면 이 위치부터 수색한다.
	TargetSensing->RememberVisibleTarget(*Target);
	if (CurrentTarget.Get() == Target) return;
	CurrentTarget = Target;
	// 새 표적은 유지시간 동안 다른 대상으로 바꾸지 않는다(무효·가려짐 제외).
	TargetChosenTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	SetFocus(Target);
}

void APDOctoAIController::ClearTarget()
{
	CurrentTarget.Reset();
	ClearFocus(EAIFocusPriority::Gameplay);
}

AActor* APDOctoAIController::UpdateCombatTarget()
{
	AActor* Current = CurrentTarget.Get();
	const bool bCurrentUsable = HasCombatTarget() && GetVisibleTargets().Contains(Current);
	if (bCurrentUsable && !IsTargetHoldOver())
	{
		SetCurrentTarget(Current);
		return Current;
	}
	// 유지시간이 지났거나 표적이 무효·가려졌다: 점수로 다시 고른다(같은 대상이면 유지).
	AActor* Best = SelectBestTarget();
	if (!Best) return nullptr;
	SetCurrentTarget(Best);
	return Best;
}

AActor* APDOctoAIController::SelectBestTarget()
{
	if (!Octo.IsValid()) return nullptr;
	const TArray<AActor*>& Visible = GetVisibleTargets();
	float MaxRecentDamage = 0.0f;
	for (const AActor* Candidate : Visible) MaxRecentDamage = FMath::Max(MaxRecentDamage, GetRecentDamage(Candidate));
	AActor* Best = nullptr;
	float BestScore = 0.0f;
	float BestDistance = 0.0f;
	for (AActor* Candidate : Visible)
	{
		if (!IsEligibleTarget(Candidate)) continue;
		const float Score = ScoreTarget(*Candidate, MaxRecentDamage);
		const float Distance = Octo->GetSurfaceDistance2D(*Candidate);
		bool bBetter = !Best || Score > BestScore + KINDA_SMALL_NUMBER;
		if (Best && FMath::IsNearlyEqual(Score, BestScore, KINDA_SMALL_NUMBER))
		{
			// 같은 점수: 현재 표적을 유지하고, 그다음 가까운 대상.
			const AActor* Current = CurrentTarget.Get();
			bBetter = Candidate == Current || (Best != Current && Distance < BestDistance);
		}
		if (!bBetter) continue;
		Best = Candidate;
		BestScore = Score;
		BestDistance = Distance;
	}
	return Best;
}

float APDOctoAIController::ScoreTarget(const AActor& Candidate, const float MaxRecentDamage) const
{
	if (!Octo.IsValid()) return 0.0f;
	const UPDOctoConfigData& Config = GetConfig();
	const float Distance = Octo->GetSurfaceDistance2D(Candidate);
	float Score = Config.TargetDistanceScore * (1.0f - FMath::Clamp(Distance / FMath::Max(Config.CombatSightRange, 1.0f), 0.0f, 1.0f));
	if (Distance <= Config.MeleeStartRange) Score += Config.TargetMeleeThreatScore;
	if (MaxRecentDamage > KINDA_SMALL_NUMBER) Score += Config.TargetRecentDamageScore * GetRecentDamage(&Candidate) / MaxRecentDamage;
	return Score;
}

float APDOctoAIController::GetRecentDamage(const AActor* Attacker) const
{
	const UWorld* World = GetWorld();
	if (!Attacker || !World) return 0.0f;
	const double Oldest = World->GetTimeSeconds() - GetConfig().RecentDamageWindowSeconds;
	float Total = 0.0f;
	for (const FRecentDamage& Record : RecentDamage)
	{
		if (Record.Time >= Oldest && Record.Attacker.Get() == Attacker) Total += Record.Damage;
	}
	return Total;
}

bool APDOctoAIController::IsTargetHoldOver() const
{
	const UWorld* World = GetWorld();
	return !World || World->GetTimeSeconds() - TargetChosenTime >= GetConfig().TargetHoldSeconds;
}

// ---------------------------------------------------------------------------
// 패턴 선택

EPDOctoAttackType APDOctoAIController::ChooseAttack(const float Roll) const
{
	const APDOcto* Boss = Octo.Get();
	const UPDOctoAttackComponent* Attack = Boss ? Boss->GetAttack() : nullptr;
	const UWorld* World = GetWorld();
	if (!Attack || !World || bStopped || Attack->IsAttacking() || !HasCombatTarget()) return EPDOctoAttackType::None;
	// 변신이 예약됐거나 변신 중이면 새 공격을 고르지 않는다(D12). 추격의 Octo Transform Ready 조건이 변신 상태로 보낸다.
	if (const UPDOctoPhaseComponent* Phase = Boss->GetPhaseComponent(); Phase && (Phase->IsTransformPending() || Phase->IsTransforming()))
	{
		return EPDOctoAttackType::None;
	}
	const UPDOctoConfigData& Config = GetConfig();
	// 공격 사이 휴식: 끝난 직후에는 추격만 한다(돌진 뒤 연계 근접은 이 선택을 거치지 않는다).
	if (Attack->GetLastAttackEndTime() >= 0.0f && World->GetTimeSeconds() < Attack->GetLastAttackEndTime() + Config.AttackRestSeconds)
	{
		return EPDOctoAttackType::None;
	}
	const AActor* Target = CurrentTarget.Get();
	const auto CanStart = [&](const EPDOctoAttackType Type)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (bUseAttackAvailabilityForTests) return AttackAvailabilityForTests.Contains(Type);
#endif
		switch (Type)
		{
		case EPDOctoAttackType::Melee: return Attack->CanStartMelee(Target);
		case EPDOctoAttackType::Charge: return Attack->CanStartCharge(Target);
		case EPDOctoAttackType::Leap: return Attack->CanStartLeap(Target);
		case EPDOctoAttackType::Throw: return Attack->CanStartThrow(Target);
		default: return false;
		}
	};
	// 근거리는 근접 우선(가중치 추첨 없음, 연속 금지 없음).
	if (CanStart(EPDOctoAttackType::Melee)) return EPDOctoAttackType::Melee;

	struct FOption
	{
		EPDOctoAttackType Type;
		float Weight;
	};
	TArray<FOption, TInlineAllocator<3>> Options;
	// 가중치가 0이면 시작 조건(경로 검사 포함)도 보지 않는다.
	if (Config.ChargeWeight > 0.0f && CanStart(EPDOctoAttackType::Charge)) Options.Add({EPDOctoAttackType::Charge, Config.ChargeWeight});
	if (Config.LeapWeight > 0.0f && CanStart(EPDOctoAttackType::Leap)) Options.Add({EPDOctoAttackType::Leap, Config.LeapWeight});
	if (Config.ThrowWeight > 0.0f && CanStart(EPDOctoAttackType::Throw)) Options.Add({EPDOctoAttackType::Throw, Config.ThrowWeight});
	// 같은 패턴은 연속으로 고르지 않는다. 그것밖에 없으면 허용한다.
	if (Options.Num() > 1)
	{
		const EPDOctoAttackType Last = Attack->GetLastAttackType();
		Options.RemoveAll([Last](const FOption& Option) { return Option.Type == Last; });
	}
	float Total = 0.0f;
	for (const FOption& Option : Options) Total += Option.Weight;
	if (Total <= 0.0f) return EPDOctoAttackType::None;
	float Pick = FMath::Clamp(Roll, 0.0f, 1.0f) * Total;
	for (const FOption& Option : Options)
	{
		if (Pick < Option.Weight) return Option.Type;
		Pick -= Option.Weight;
	}
	return Options.Last().Type;
}

void APDOctoAIController::UpdateSelectedAttack()
{
	SelectedAttack = ChooseAttack(FMath::FRand());
}

// ---------------------------------------------------------------------------
// 이동

void APDOctoAIController::MoveToGoal(const FVector& Goal, const float AcceptanceRadius, AActor* GoalActor)
{
	MoveGoalActor = GoalActor;
	// 새 요청이 이전 요청을 중단시키며 보내는 완료 알림이 새 요청의 상태를 덮지 않게 먼저 비운다.
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	bMoveEnded = false;
	bMoveReachedGoal = false;
	const EPathFollowingRequestResult::Type Result = GoalActor
		? MoveToActor(GoalActor, AcceptanceRadius)
		: MoveToLocation(Goal, AcceptanceRadius);
	if (Result == EPathFollowingRequestResult::RequestSuccessful)
	{
		ActiveMoveRequestID = GetCurrentMoveRequestID();
		return;
	}
	// 경로를 만들 수 없거나 이미 도착했으면 요청 즉시 끝난 것으로 본다.
	bMoveEnded = true;
	bMoveReachedGoal = Result == EPathFollowingRequestResult::AlreadyAtGoal;
}

void APDOctoAIController::StopOwnMove()
{
	MoveGoalActor.Reset();
	if (!ActiveMoveRequestID.IsValid()) return;
	// 다른 행동(수색 이동 등)의 요청은 멈추지 않는다.
	if (GetCurrentMoveRequestID().IsEquivalent(ActiveMoveRequestID)) StopMovement();
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	bMoveEnded = true;
}

bool APDOctoAIController::IsSameFloorNear(const FVector& Location, const FVector& Goal, const float Radius) const
{
	// 수평 거리만 보면 위아래로 겹친 층에서 도착으로 판정한다. 높이 차는 캡슐 반 높이까지 허용한다.
	return Octo.IsValid() && FVector::Dist2D(Location, Goal) <= Radius
		&& FMath::Abs(Location.Z - Goal.Z) <= Octo->GetSimpleCollisionHalfHeight();
}

void APDOctoAIController::OnMoveCompleted(const FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	// 새 요청으로 교체된 이전 이동, 수색 이동의 완료는 무시한다.
	if (!RequestID.IsEquivalent(ActiveMoveRequestID)) return;
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	bMoveEnded = true;
	// 경로 추종 컴포넌트가 완료 직전에 기록한 도착 여부다(성공이면서 부분 경로가 아님).
	const UPathFollowingComponent* PathFollowing = GetPathFollowingComponent();
	bMoveReachedGoal = Result.IsSuccess() && PathFollowing && PathFollowing->DidMoveReachGoal();
}

void APDOctoAIController::GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	// 기본 구현은 GetActorEyesViewPoint(옥토의 수평 감지 시야)를 따른다. 조준·주시는 기존 시점을 유지한다.
	if (const APawn* ControlledPawn = GetPawn())
	{
		OutLocation = ControlledPawn->GetPawnViewLocation();
		OutRotation = GetControlRotation();
		return;
	}
	Super::GetPlayerViewPoint(OutLocation, OutRotation);
}

// ---------------------------------------------------------------------------
// 피격·정지

void APDOctoAIController::HandleDamaged(const FPDDamageEvent& Event)
{
	if (bStopped || !HasAuthority() || !Octo.IsValid() || Event.Damage <= 0.0f || Event.NewHealth <= 0.0f) return;
	const APlayerState* InstigatorState = Cast<APlayerState>(Event.Instigator);
	AActor* Attacker = InstigatorState ? InstigatorState->GetPawn() : Event.Instigator;
	if (!IsEligibleTarget(Attacker) && Event.EffectCauser) Attacker = Event.EffectCauser->GetOwner();
	// 구역 밖에서 쏜 플레이어는 교전 단서·표적 점수에 넣지 않는다. 교전 단서는 최신 유효 공격자만 남긴다.
	if (!IsEligibleTarget(Attacker)) return;
	const double Now = GetWorld()->GetTimeSeconds();
	PendingAttacker = Attacker;
	PendingAttackerTime = Now;
	// 표적 점수의 최근 피해: 시간 창이 지난 기록은 지우고 이번 피해를 더한다(보이지 않는 공격자도 기록해 두고, 보이면 점수에 반영).
	const double Oldest = Now - GetConfig().RecentDamageWindowSeconds;
	RecentDamage.RemoveAll([Oldest](const FRecentDamage& Record) { return Record.Time < Oldest || !Record.Attacker.IsValid(); });
	RecentDamage.Add({Attacker, Now, Event.Damage});
}

void APDOctoAIController::HandleBossDied(APDBossCharacterBase* DeadBoss)
{
	StopBehavior();
}

void APDOctoAIController::StopBehavior()
{
	if (bStopped) return;
	bStopped = true;
	SearchSweep->EndSearch();
	StateTreeAI->StopLogic(TEXT("Octo stopped"));
	if (Octo.IsValid())
	{
		Octo->OnBossDied.RemoveDynamic(this, &ThisClass::HandleBossDied);
		if (const UPDAbilitySystemComponent* ASC = Octo->GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
			{
				HealthSet->OnDamaged.Remove(DamagedHandle);
			}
		}
	}
	DamagedHandle.Reset();
	ClearEngageClues();
	ClearTarget();
	RecentDamage.Reset();
	SetFaceMoveDirection(false);
	SelectedAttack = EPDOctoAttackType::None;
	TargetSensing->ClearLastSeen();
	MoveGoalActor.Reset();
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	StopMovement();
}

// ---------------------------------------------------------------------------
// 대기 중 돌아다니기

bool APDOctoAIController::FindIdleWanderPoint(FVector& OutPoint) const
{
	const APDOcto* Boss = Octo.Get();
	UWorld* World = GetWorld();
	FVector Center;
	FVector Extent;
	if (!Boss || !World || !Boss->GetArenaBounds(Center, Extent)) return false;
	const UPDOctoConfigData& Config = GetConfig();
	// 지금 위치에서 갈 수 있는 지점 중 구역 안만 고른다(구역 전체를 덮는 반경).
	const FVector Origin = Boss->GetNavAgentLocation();
	const float Radius = FVector2D(Extent.X, Extent.Y).Size() * 2.0f;
	for (int32 Attempt = 0; Attempt < PDOctoIdleWander::Attempts; ++Attempt)
	{
		FVector Candidate;
		if (!UNavigationSystemV1::K2_GetRandomReachablePointInRadius(World, Origin, Candidate, Radius)) continue;
		if (!Boss->IsInsideArena(Candidate)) continue;
		if (FVector::Dist2D(Candidate, Origin) < Config.IdleWanderMinDistance) continue;
		OutPoint = Candidate;
		return true;
	}
	return false;
}

void APDOctoAIController::SetFaceMoveDirection(const bool bEnable)
{
	APDOcto* Boss = Octo.Get();
	UCharacterMovementComponent* Movement = Boss ? Boss->GetCharacterMovement() : nullptr;
	if (!Movement || bFacingMoveDirection == bEnable) return;
	bFacingMoveDirection = bEnable;
	if (bEnable)
	{
		// 주시 표적이 없으면 컨트롤 회전이 바뀌지 않아 몸이 옆·뒤로 미끄러지듯 움직인다. 이동 방향으로 돌게 한다.
		bSavedUseControllerRotationYaw = Boss->bUseControllerRotationYaw;
		bSavedOrientRotationToMovement = Movement->bOrientRotationToMovement;
		bSavedUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
		Boss->bUseControllerRotationYaw = false;
		Movement->bUseControllerDesiredRotation = false;
		Movement->bOrientRotationToMovement = true;
		return;
	}
	Boss->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
	Movement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
	Movement->bUseControllerDesiredRotation = bSavedUseControllerDesiredRotation;
}
