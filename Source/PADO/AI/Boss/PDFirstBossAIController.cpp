#include "PDFirstBossAIController.h"

#include "PDFirstBoss.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Sight.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"

APDFirstBossAIController::APDFirstBossAIController()
{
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

void APDFirstBossAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	Boss = Cast<APDFirstBoss>(InPawn);
}

bool APDFirstBossAIController::IsEligiblePlayer(const AActor* Candidate, bool& bOutDowned) const
{
	bOutDowned = false;
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	if (!CandidatePawn || !CandidatePawn->IsPlayerControlled() || !Boss.IsValid() ||
		!Boss->IsInsideArena(CandidatePawn->GetActorLocation())) return false;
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

void APDFirstBossAIController::RefreshTarget()
{
	if (!HasAuthority() || !Boss.IsValid()) return;
	TArray<AActor*> SeenActors;
	Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), SeenActors);
	AActor* BestActive = nullptr;
	AActor* BestDowned = nullptr;
	float ActiveDistance = TNumericLimits<float>::Max();
	float DownedDistance = TNumericLimits<float>::Max();
	for (AActor* Candidate : SeenActors)
	{
		bool bDowned = false;
		if (!IsEligiblePlayer(Candidate, bDowned)) continue;
		const float Distance = FVector::DistSquared2D(Boss->GetActorLocation(), Candidate->GetActorLocation());
		if (bDowned && Distance < DownedDistance) { BestDowned = Candidate; DownedDistance = Distance; }
		else if (!bDowned && Distance < ActiveDistance) { BestActive = Candidate; ActiveDistance = Distance; }
	}
	bool bCurrentDowned = false;
	if (BestActive && SeenActors.Contains(CurrentTarget.Get()) &&
		IsEligiblePlayer(CurrentTarget.Get(), bCurrentDowned) && !bCurrentDowned)
	{
		BestActive = CurrentTarget.Get(); // 현재 활동 가능한 가시 표적을 유지한다.
	}
	// 최근에 놓친 활동 가능 표적은 보이는 기절자보다 우선한다.
	bool bCurrentDownedAfterLoss = false;
	if (!BestActive && IsEligiblePlayer(CurrentTarget.Get(), bCurrentDownedAfterLoss) &&
		!bCurrentDownedAfterLoss && HasRecentLastSeen(5.0f))
	{
		bTargetVisible = false;
		return;
	}
	AActor* VisibleTarget = BestActive ? BestActive : BestDowned;
	if (VisibleTarget)
	{
		CurrentTarget = VisibleTarget;
		LastSeenLocation = VisibleTarget->GetActorLocation();
		LastSeenTime = GetWorld()->GetTimeSeconds();
		bTargetVisible = true;
		return;
	}
	bTargetVisible = false;
	if (!IsEligiblePlayer(CurrentTarget.Get(), bCurrentDowned) || bCurrentDowned || !HasRecentLastSeen(5.0f))
	{
		CurrentTarget.Reset();
	}
}

float APDFirstBossAIController::GetSecondsSinceLastSeen() const
{
	return LastSeenTime < 0.0f ? TNumericLimits<float>::Max() : GetWorld()->GetTimeSeconds() - LastSeenTime;
}

bool APDFirstBossAIController::HasRecentLastSeen(const float MaxAgeSeconds) const
{
	return LastSeenTime >= 0.0f && GetSecondsSinceLastSeen() <= MaxAgeSeconds;
}

bool APDFirstBossAIController::HasActivePlayerInArena() const
{
	if (!Boss.IsValid()) return false;
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		bool bDowned = false;
		if (IsEligiblePlayer(*It, bDowned) && !bDowned) return true;
	}
	return false;
}
