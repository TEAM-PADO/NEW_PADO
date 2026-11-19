#include "PDOctoAIController.h"

#include "PDOcto.h"
#include "PDOctoConfigData.h"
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
	SetFocus(Target);
}

void APDOctoAIController::ClearTarget()
{
	CurrentTarget.Reset();
	ClearFocus(EAIFocusPriority::Gameplay);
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
	// 구역 밖에서 쏜 플레이어는 교전 단서가 아니다. 최신 유효 공격자만 남긴다(피해량·횟수 누적 없음).
	if (!IsEligibleTarget(Attacker)) return;
	PendingAttacker = Attacker;
	PendingAttackerTime = GetWorld()->GetTimeSeconds();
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
	TargetSensing->ClearLastSeen();
	MoveGoalActor.Reset();
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	StopMovement();
}
