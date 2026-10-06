#include "PDRangedEnemyController.h"
#include "PDRangedEnemy.h"
#include "AI/PDTemporaryAICharacterBase.h"
#include "Components/StateTreeAIComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "TimerManager.h"

APDRangedEnemyController::APDRangedEnemyController()
{
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &APDRangedEnemyController::OnTargetPerceptionUpdated);
}

void APDRangedEnemyController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(InPawn))
	{
		Enemy->OnEnemyDied.AddDynamic(this, &APDRangedEnemyController::OnControlledEnemyDied);
		StateTreeAI->StartLogic();
		GetWorldTimerManager().SetTimer(TargetRefreshTimer, this, &APDRangedEnemyController::SelectVisibleTarget, 0.25f, true);
	}
}

void APDRangedEnemyController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	Super::EndPlay(EndPlayReason);
}

bool APDRangedEnemyController::IsHostile_Implementation(AActor* Candidate) const
{
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	return CandidatePawn && CandidatePawn->IsPlayerControlled();
}

void APDRangedEnemyController::SelectVisibleTarget()
{
	if (!GetPawn()) return;
	TArray<AActor*> SeenActors;
	Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), SeenActors);

	AActor* BestActive = nullptr;
	AActor* BestDowned = nullptr;
	float ActiveDistance = TNumericLimits<float>::Max();
	float DownedDistance = TNumericLimits<float>::Max();
	for (AActor* Candidate : SeenActors)
	{
		const APDTemporaryAICharacterBase* CandidateCharacter = Cast<APDTemporaryAICharacterBase>(Candidate);
		if (!IsHostile(Candidate) || (CandidateCharacter && CandidateCharacter->IsDead())) continue;
		const float Distance = FVector::DistSquared(GetPawn()->GetActorLocation(), Candidate->GetActorLocation());
		if (CandidateCharacter && !CandidateCharacter->IsAlive())
		{
			if (Distance < DownedDistance) { BestDowned = Candidate; DownedDistance = Distance; }
		}
		else if (Distance < ActiveDistance)
		{
			BestActive = Candidate;
			ActiveDistance = Distance;
		}
	}

	AActor* NewTarget = BestActive ? BestActive : BestDowned;
	if (CurrentTarget != NewTarget)
	{
		CurrentTarget = NewTarget;
		// [명세] 교전 중 표적 교체는 준비 시간을 유지한다. 시야를 잃으면 즉시 발사를 중단한다.
		if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn()))
		{
			if (Enemy->GetAttackTarget())
			{
				if (NewTarget) Enemy->StartAttack(NewTarget);
				else Enemy->StopAttack();
			}
		}
		OnDecisionChanged.Broadcast();
	}
}

void APDRangedEnemyController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!HasAuthority() || !GetPawn()) return;
	if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>() && Stimulus.WasSuccessfullySensed() && IsHostile(Actor))
	{
		// [명세] 소리는 교전을 끊지 않는다. 조사 중 새 소리는 목적지를 가장 최근 위치로 바꾼다.
		InvestigateLocation = Stimulus.StimulusLocation;
		bHasNoiseToInvestigate = true;
		OnDecisionChanged.Broadcast();
	}
	// [명세] 보이는 활동 가능 대상 우선, 없으면 보이는 기절자를 고른다.
	SelectVisibleTarget();
}

void APDRangedEnemyController::ClearInvestigateNoise()
{
	bHasNoiseToInvestigate = false;
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::OnControlledEnemyDied(AActor* Killer)
{
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	CurrentTarget = nullptr;
	StopMovement();
	StateTreeAI->StopLogic(TEXT("Enemy died"));
	// [명세] 시체와 공용 전리품을 남겨야 하므로 여기서 NPC를 즉시 파괴하지 않는다.
}
