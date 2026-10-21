#include "PDBigOneAIController.h"

#include "PDBigOne.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Sight.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"

namespace PDBigOneAIRules
{
	constexpr float RefreshInterval = 0.25f;
}

APDBigOneAIController::APDBigOneAIController()
{
	// AAIController::Tick이 Focus를 ControlRotation에 반영한다.
	PrimaryActorTick.bCanEverTick = true;
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);

	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight"));
	SightConfig->SightRadius = 3500.0f;
	SightConfig->LoseSightRadius = 4000.0f;
	SightConfig->PeripheralVisionAngleDegrees = 90.0f;
	SightConfig->SetMaxAge(5.0f);
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	Perception->ConfigureSense(*SightConfig);
	Perception->SetDominantSense(SightConfig->GetSenseImplementation());
}

void APDBigOneAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	BigOne = Cast<APDBigOne>(InPawn);
	if (!HasAuthority() || !BigOne.IsValid()) return;
	BigOne->OnBossDied.AddUniqueDynamic(this, &ThisClass::HandleBossDied);
	LastPhase = BigOne->GetEncounterPhase();
	bBehaviorStopped = false;
	bAttackFocusLocked = false;
	// 레이드 초기화 전에는 공통 기반이 교전 전환을 거부하므로 StateTree는 잠듦에 머문다.
	StateTreeAI->StartLogic();
	GetWorldTimerManager().SetTimer(RefreshTimer, this, &ThisClass::RefreshDecision,
		PDBigOneAIRules::RefreshInterval, true);
}

void APDBigOneAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(RefreshTimer);
	if (BigOne.IsValid()) BigOne->OnBossDied.RemoveDynamic(this, &ThisClass::HandleBossDied);
	Super::EndPlay(EndPlayReason);
}

EPDBossEncounterPhase APDBigOneAIController::GetEncounterPhase() const
{
	return BigOne.IsValid() ? BigOne->GetEncounterPhase() : EPDBossEncounterPhase::RaidEnded;
}

bool APDBigOneAIController::HasRecentLastSeen() const
{
	return LastSeenTime >= 0.0f && GetSecondsSinceLastSeen() <= LastSeenMemorySeconds;
}

bool APDBigOneAIController::ShouldReturnHome() const
{
	return GetEncounterPhase() == EPDBossEncounterPhase::Engaged &&
		NoActivePlayerSeconds >= NoActivePlayerSecondsBeforeReturn;
}

float APDBigOneAIController::GetSecondsSinceLastSeen() const
{
	return LastSeenTime < 0.0f ? TNumericLimits<float>::Max() : GetWorld()->GetTimeSeconds() - LastSeenTime;
}

void APDBigOneAIController::RefreshDecision()
{
	if (!HasAuthority() || !BigOne.IsValid() || bBehaviorStopped) return;
	const EPDBossEncounterPhase Phase = BigOne->GetEncounterPhase();
	if (Phase == EPDBossEncounterPhase::Dead || Phase == EPDBossEncounterPhase::RaidEnded)
	{
		StopBehavior();
		return;
	}

	const AActor* PreviousTarget = CurrentTarget.Get();
	const bool bPreviousVisible = bTargetVisible;
	const bool bPreviousRecentLastSeen = HasRecentLastSeen();
	const bool bPreviousShouldReturn = ShouldReturnHome();
	const bool bPreviousCanAttack = bCanAttack;

	RefreshTarget();
	if (!bAttackFocusLocked && !BigOne->IsAttacking() && Phase == EPDBossEncounterPhase::Engaged &&
		bTargetVisible && CurrentTarget.IsValid())
	{
		if (GetFocusActorForPriority(EAIFocusPriority::Gameplay) != CurrentTarget.Get()) SetFocus(CurrentTarget.Get());
	}
	else
	{
		ClearFocus(EAIFocusPriority::Gameplay);
	}
	RefreshActivePlayerInArena();
	FPDBigOneAttackContext AttackContext;
	bCanAttack = Phase == EPDBossEncounterPhase::Engaged && GetAttackContext(AttackContext) &&
		BigOne->CanStartAttack(AttackContext);
	// 교전 중에만 부재 시간을 센다. 기상·복귀 후 재개로 교전에 들어오면 0부터 다시 센다.
	if (Phase != EPDBossEncounterPhase::Engaged || bHasActivePlayerInArena)
	{
		NoActivePlayerSeconds = 0.0f;
	}
	else
	{
		NoActivePlayerSeconds += PDBigOneAIRules::RefreshInterval;
	}

	const bool bChanged = PreviousTarget != CurrentTarget.Get() || bPreviousVisible != bTargetVisible ||
		bPreviousRecentLastSeen != HasRecentLastSeen() || bPreviousShouldReturn != ShouldReturnHome() ||
		bPreviousCanAttack != bCanAttack || LastPhase != Phase;
	LastPhase = Phase;
	if (bChanged) OnDecisionChanged.Broadcast();
}

void APDBigOneAIController::SetAttackFocusLocked(const bool bLocked)
{
	bAttackFocusLocked = bLocked;
	if (bLocked) ClearFocus(EAIFocusPriority::Gameplay);
}

bool APDBigOneAIController::GetAttackContext(FPDBigOneAttackContext& OutContext) const
{
	// 공격 선택은 활동 가능 표적만 대상으로 한다. 보이는 기절자에게는 공격을 시작하지 않는다.
	bool bTargetDowned = false;
	if (!IsEligiblePlayer(CurrentTarget.Get(), bTargetDowned) || bTargetDowned) return false;
	OutContext.Target = CurrentTarget.Get();
	OutContext.bTargetVisible = bTargetVisible;
	OutContext.bHasRecentLastSeen = HasRecentLastSeen();
	// 실제 마지막 목격 시각부터 지난 시간. 0.25초 갱신마다 다시 계산되어 0.5초 경계를 넘으면 공격 가능 여부가 바뀐다.
	OutContext.SecondsSinceLastSeen = GetSecondsSinceLastSeen();
	OutContext.LastSeenLocation = LastSeenLocation;
	return true;
}

bool APDBigOneAIController::IsEligiblePlayer(const AActor* Candidate, bool& bOutDowned) const
{
	bOutDowned = false;
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	if (!CandidatePawn || !CandidatePawn->IsPlayerControlled() || !BigOne.IsValid() ||
		!BigOne->IsInsideArena(CandidatePawn->GetActorLocation())) return false;
	if (const APDCharacterBase* CandidateCharacter = Cast<APDCharacterBase>(CandidatePawn))
	{
		if (const UPDHealthComponent* Health = CandidateCharacter->GetHealthComponent())
		{
			if (Health->IsDead()) return false;
			bOutDowned = Health->IsDowned();
		}
	}
	return true;
}

void APDBigOneAIController::RefreshTarget()
{
	TArray<AActor*> SeenActors;
	Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), SeenActors);
	const float Now = GetWorld()->GetTimeSeconds();

	// 보이는 활동 가능 플레이어마다 목격 기록을 갱신한다. 기절자는 기록하지 않는다.
	AActor* BestActive = nullptr;
	AActor* BestDowned = nullptr;
	float ActiveDistance = TNumericLimits<float>::Max();
	float DownedDistance = TNumericLimits<float>::Max();
	for (AActor* Candidate : SeenActors)
	{
		bool bDowned = false;
		if (!IsEligiblePlayer(Candidate, bDowned)) continue;
		const float Distance = FVector::DistSquared2D(BigOne->GetActorLocation(), Candidate->GetActorLocation());
		if (bDowned)
		{
			if (Distance < DownedDistance) { BestDowned = Candidate; DownedDistance = Distance; }
			continue;
		}
		SeenRecords.Add(Candidate, FSeenRecord{Candidate->GetActorLocation(), Now});
		if (Distance < ActiveDistance) { BestActive = Candidate; ActiveDistance = Distance; }
	}
	// 기억이 만료됐거나 기절·사망·이탈한 플레이어의 기록을 지운다.
	for (auto It = SeenRecords.CreateIterator(); It; ++It)
	{
		bool bDowned = false;
		if (Now - It->Value.Time > LastSeenMemorySeconds || !IsEligiblePlayer(It->Key.Get(), bDowned) || bDowned)
		{
			It.RemoveCurrent();
		}
	}

	auto SelectTarget = [this](AActor* Target, const FSeenRecord& Record, const bool bVisible)
	{
		CurrentTarget = Target;
		LastSeenLocation = Record.Location;
		LastSeenTime = Record.Time;
		bTargetVisible = bVisible;
	};

	// 1. 현재 활동 가능한 표적은 보이는 동안, 또는 숨어도 기억이 남은 동안 유지한다.
	if (const FSeenRecord* CurrentRecord = SeenRecords.Find(CurrentTarget))
	{
		SelectTarget(CurrentTarget.Get(), *CurrentRecord, SeenActors.Contains(CurrentTarget.Get()));
		return;
	}
	// 2. 가까운 가시 활동 가능 플레이어.
	if (BestActive)
	{
		SelectTarget(BestActive, SeenRecords.FindChecked(BestActive), true);
		return;
	}
	// 3. 가장 최근에 목격한 활동 가능 플레이어.
	const TPair<TWeakObjectPtr<AActor>, FSeenRecord>* LatestRecord = nullptr;
	for (const TPair<TWeakObjectPtr<AActor>, FSeenRecord>& Entry : SeenRecords)
	{
		if (!LatestRecord || Entry.Value.Time > LatestRecord->Value.Time) LatestRecord = &Entry;
	}
	if (LatestRecord)
	{
		SelectTarget(LatestRecord->Key.Get(), LatestRecord->Value, false);
		return;
	}
	// 4. 보이는 기절자. 마지막 목격 기억을 두지 않으므로 숨으면 수색하지 않는다.
	SelectTarget(BestDowned, FSeenRecord(), BestDowned != nullptr);
}

void APDBigOneAIController::RefreshActivePlayerInArena()
{
	bHasActivePlayerInArena = false;
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		bool bDowned = false;
		if (IsEligiblePlayer(*It, bDowned) && !bDowned)
		{
			bHasActivePlayerInArena = true;
			return;
		}
	}
}

void APDBigOneAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	if (Result.IsFailure() && !Result.IsInterrupted())
	{
		LastFailedMoveRequestID = RequestID;
		LastMoveFailureTime = GetWorld()->GetTimeSeconds();
	}
}

bool APDBigOneAIController::GetMoveFailureTime(const FAIRequestID RequestID, float& OutFailureTime) const
{
	if (!RequestID.IsValid() || RequestID.GetID() != LastFailedMoveRequestID.GetID()) return false;
	OutFailureTime = LastMoveFailureTime;
	return true;
}

void APDBigOneAIController::HandleBossDied(APDBossCharacterBase* DeadBoss)
{
	StopBehavior();
}

void APDBigOneAIController::StopBehavior()
{
	if (bBehaviorStopped) return;
	bBehaviorStopped = true;
	GetWorldTimerManager().ClearTimer(RefreshTimer);
	ClearFocus(EAIFocusPriority::Gameplay);
	StopMovement();
	StateTreeAI->StopLogic(TEXT("BigOne stopped"));
}
