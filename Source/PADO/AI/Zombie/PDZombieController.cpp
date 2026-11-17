#include "PDZombieController.h"

#include "PDZombie.h"
#include "PADO/AI/Zombie/PDZombieBalanceData.h"
#include "PADO/AI/Zombie/PDZombieStatsData.h"
#include "PADO/AI/Zombie/PDZombieSubsystem.h"
#include "PADO/AI/Zombie/Dispatch/PDZombieDispatchSubsystem.h"
#include "PADO/AI/Zombie/Hearing/PDZombieHearingSubsystem.h"
#include "PADO/AI/Zombie/Noise/PDZombieNoiseSubsystem.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombie, Log, All);

namespace PDZombieAIRules
{
	/** 좀비 BP가 없을 때(테스트 등) 막힌 표적을 무시하는 시간. */
	constexpr float BlockedTargetRetrySeconds = 10.0f;
	/** 숨어 기다리다 길이 생겨 뛰쳐나갈 때, 표적이 다시 보이기 전까지 표적을 유지하는 최대 시간. */
	constexpr float PounceSeconds = 6.0f;
}

// 경로 이동을 군중 회피(Detour Crowd)로 해 좀비끼리 밀치거나 겹치지 않고 비켜 가게 한다.
APDZombieController::APDZombieController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UCrowdFollowingComponent>(TEXT("PathFollowingComponent")))
{
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);

	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	// 감지 수치는 카르카스 몬스터 문서 기준의 첫 플레이 시험값이다. 종류별 값은 BP 컨트롤러에서 바꾼다.
	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight"));
	SightConfig->SightRadius = 1500.0f;
	SightConfig->LoseSightRadius = 1800.0f;
	SightConfig->PeripheralVisionAngleDegrees = 70.0f;
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->SetMaxAge(1.0f);
	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("Hearing"));
	HearingConfig->HearingRange = 3000.0f;
	HearingConfig->DetectionByAffiliation.bDetectEnemies = true;
	HearingConfig->DetectionByAffiliation.bDetectFriendlies = true;
	HearingConfig->DetectionByAffiliation.bDetectNeutrals = true;
	HearingConfig->SetMaxAge(1.0f);
	Perception->ConfigureSense(*SightConfig);
	Perception->ConfigureSense(*HearingConfig);
	Perception->SetDominantSense(SightConfig->GetSenseImplementation());
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &ThisClass::OnTargetPerceptionUpdated);

	TargetSensing = CreateDefaultSubobject<UPDAITargetSensingComponent>(TEXT("TargetSensing"));
}

void APDZombieController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	Zombie = Cast<APDZombie>(InPawn);
	if (!HasAuthority() || !Zombie.IsValid()) return;
	Zombie->OnZombieDied.AddUniqueDynamic(this, &ThisClass::HandleZombieDied);
	ApplySenseSettings(*Zombie);
	Perception->RequestStimuliListenerUpdate();
#if WITH_EDITOR
	UPDZombieStatsData::OnEdited.Remove(StatsEditedHandle);
	StatsEditedHandle = UPDZombieStatsData::OnEdited.AddUObject(this, &ThisClass::HandleStatsEdited);
#endif
	bBehaviorStopped = false;
	Decision = FDecision();
	StateTreeAI->StartLogic();
	// 반복 타이머 대신 판단할 때마다 다음 갱신을 예약한다(ScheduleRefresh).
	GetWorldTimerManager().SetTimer(RefreshTimer, this, &ThisClass::RefreshDecision, UPDZombieBalanceData::Get().DecisionRefreshInterval, false);
}

void APDZombieController::ApplySenseSettings(const APDZombie& Body)
{
	// 시야·청각 수치는 좀비 종류별 수치 에셋에서 정한다. 빙의할 때(에디터에서는 에셋을 고칠 때도) 인지 설정에 옮긴다.
	SightConfig->SightRadius = Body.GetSightRadius();
	SightConfig->LoseSightRadius = Body.GetLoseSightRadius();
	SightConfig->PeripheralVisionAngleDegrees = Body.GetPeripheralVisionAngleDegrees();
	HearingConfig->HearingRange = Body.GetHearingRange();
}

#if WITH_EDITOR
void APDZombieController::HandleStatsEdited(const UPDZombieStatsData& Edited)
{
	if (!Zombie.IsValid() || &Edited != &Zombie->GetStats()) return;
	ApplySenseSettings(*Zombie);
	Perception->RequestStimuliListenerUpdate();
}
#endif

void APDZombieController::OnUnPossess()
{
#if WITH_EDITOR
	UPDZombieStatsData::OnEdited.Remove(StatsEditedHandle);
#endif
	StopBehavior();
	if (Zombie.IsValid()) Zombie->OnZombieDied.RemoveDynamic(this, &ThisClass::HandleZombieDied);
	Zombie.Reset();
	Super::OnUnPossess();
}

void APDZombieController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if WITH_EDITOR
	UPDZombieStatsData::OnEdited.Remove(StatsEditedHandle);
#endif
	GetWorldTimerManager().ClearTimer(RefreshTimer);
	Super::EndPlay(EndPlayReason);
}

bool APDZombieController::IsHostile_Implementation(AActor* Candidate) const
{
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	return CandidatePawn && CandidatePawn->IsPlayerControlled();
}

FVector APDZombieController::GetNoiseLocation() const { return TargetSensing->GetNoiseLocation(); }
FVector APDZombieController::GetLastSeenLocation() const { return TargetSensing->GetLastSeenLocation(); }

FVector APDZombieController::GetSearchLocation() const
{
	if (Decision.SearchClue == ESearchClue::Damage && DamageClue.IsSet()) return DamageClue.GetValue();
	return GetLastSeenLocation();
}

void APDZombieController::RefreshTarget()
{
	APDZombie* Body = Zombie.Get();
	if (!Body) return;
	AActor* Current = CurrentTarget.Get();
	// 공격 중에는 방향을 고정하므로 표적이 시야 밖으로 나가도 놓친 것으로 보지 않는다.
	// 바로 곁에서 움직이면(예: 등 뒤로 돌아감) 그 위치를 계속 기억해, 공격 뒤 놓쳐도 그 자리부터 찾는다.
	if (Body->IsAttacking())
	{
		if (Current && Body->CanSenseCloseTarget(Current)) TargetSensing->RememberVisibleTarget(*Current);
		return;
	}
	if (IsDispatched())
	{
		// 파견 개체는 시야와 관계없이 배정된 표적을 유효한 동안 계속 쫓는다. 기절·사망·탈출·이탈하면 가장 가까운 유효 참가자로 바꾼다.
		AActor* Next = UPDZombieDispatchSubsystem::IsValidTarget(Current)
			? Current : UPDZombieDispatchSubsystem::FindNearestTarget(*GetWorld(), Body->GetActorLocation());
		if (Next)
		{
			DamageClue.Reset();
			bReturnPending = false;
		}
		else
		{
			// 유효 표적이 없으면 그 자리에서 다음 표적을 기다린다(동굴로 돌아가지 않음).
			Body->SetHomeLocation(Body->GetActorLocation());
		}
		CurrentTarget = Next;
		return;
	}
	// An elevated target already in view stays locked while the zombie walks across its own sight cone.
	if (Current && Current->GetActorLocation().Z > Body->GetActorLocation().Z && Body->ShouldHoldToThrow(Current))
	{
		TargetSensing->RememberVisibleTarget(*Current);
		DamageClue.Reset();
		bReturnPending = false;
		return;
	}
	TArray<AActor*> SeenActors;
	TargetSensing->CollectVisibleTargets(*this, *Body, *Perception, Current,
		[this](AActor* Candidate) { return IsHostile(Candidate); }, SeenActors);
	// 이미 쫓던 표적이 바로 곁에 있으면 시야각 밖(등 뒤)이어도 놓치지 않는다. 새 표적 발견에는 쓰지 않는다.
	if (Current && !SeenActors.Contains(Current) && Body->CanSenseCloseTarget(Current)) SeenActors.Add(Current);
	if (Siege != ESiege::None)
	{
		// 포위 중에는 숨어서 표적이 안 보여도 유지한다. 뛰쳐나간 뒤에는 표적이 다시 보이거나 시간이 지나면 평소 시야 규칙으로 돌아간다.
		AActor* Sieged = SiegeTarget.Get();
		const bool bPounceDone = Siege == ESiege::Pouncing &&
			(SeenActors.Contains(Sieged) || GetWorld()->GetTimeSeconds() >= PounceUntil);
		if (IsSiegeTargetValid(Sieged) && !bPounceDone)
		{
			DamageClue.Reset();
			bReturnPending = false;
			CurrentTarget = Sieged;
			return;
		}
		EndSiege();
	}
	if (AActor* Blocked = BlockedTarget.Get())
	{
		const bool bStillBlocked = GetWorld()->GetTimeSeconds() < BlockedTargetUntil &&
			Blocked->GetActorLocation().Equals(BlockedTargetLocation, Body->GetUnreachableResumeDistance());
		if (bStillBlocked && !Body->CanStartAttack(Blocked)) SeenActors.Remove(Blocked);
		else BlockedTarget.Reset();
	}
	// 빈사자는 표적으로 삼지 않는다. 쓰러진 동료를 소생할 틈을 둔다.
	AActor* NewTarget = TargetSensing->SelectNearestTarget(*Body, SeenActors,
		[this](AActor* Candidate) { return IsHostile(Candidate); }, false);
	if (NewTarget)
	{
		TargetSensing->RememberVisibleTarget(*NewTarget);
		DamageClue.Reset();
		bReturnPending = false;
	}
	else if (AActor* Lost = CurrentTarget.Get())
	{
		// 못 닿는 표적(지붕 위 등)이 가장자리에 가려져 안 보이게 된 것이면 수색하러 트인 곳에 나서지 않고 숨어 기다린다.
		if (bChasePathPartial && !Body->GetStats().bCanThrow && Body->GetStats().bHideWhenUnreachable &&
			BlockedTarget.Get() != Lost && IsSiegeTargetValid(Lost))
		{
			BeginSiege(*Lost);
			return;
		}
		TargetSensing->MarkTargetLost();
		LostSightTime = GetWorld()->GetTimeSeconds();
	}
	CurrentTarget = NewTarget;
}

APDZombieController::FDecision APDZombieController::BuildDecision() const
{
	FDecision Result;
	const APDZombie* Body = Zombie.Get();
	if (!Body) return Result;
	const AActor* Target = CurrentTarget.Get();
	Result.bTargetVisible = Target != nullptr;
	// 투척 좀비는 근접이 안 닿아도 던질 수 있으면 공격 상태로 간다(공격 태스크가 근접을 먼저 시도하고, 안 되면 던진다).
	Result.bCanAttack = Body->IsAttacking() || (Target && (Body->CanStartAttack(Target) || Body->CanStartThrow(Target)));
	const bool bNoiseMemory = TargetSensing->HasNoise();
	const bool bLastSeenMemory = TargetSensing->HasLastSeenLocation();
	// 같은 시각에 들어온 총성·시야 상실보다 직접 피격 단서를 우선한다.
	const bool bUseDamage = DamageClue.IsSet() && (!bLastSeenMemory || DamageTime >= LostSightTime);
	const float SearchTime = bUseDamage ? DamageTime : LostSightTime;
	Result.bHasNoise = bNoiseMemory && ((!bUseDamage && !bLastSeenMemory) || NoiseTime > SearchTime);
	if (!Result.bHasNoise)
	{
		if (bUseDamage) Result.SearchClue = ESearchClue::Damage;
		else if (bLastSeenMemory) Result.SearchClue = ESearchClue::Sight;
	}
	Result.bShouldReturnHome = bReturnPending ||
		FVector::DistSquared2D(Body->GetActorLocation(), Body->GetHomeLocation()) > FMath::Square(Body->GetLeashRadius());
	if (IsDispatched())
	{
		// 파견 개체는 표적 추적만 한다. 소리 조사·수색·복귀로 빠지지 않는다.
		Result.bHasNoise = false;
		Result.SearchClue = ESearchClue::None;
		Result.bShouldReturnHome = false;
	}
	return Result;
}

void APDZombieController::RefreshDecision()
{
	if (!HasAuthority() || bBehaviorStopped) return;
	APDZombie* Body = Zombie.Get();
	if (!Body || !Body->IsAlive())
	{
		StopBehavior();
		return;
	}
	RefreshTarget();
	const FDecision NewDecision = BuildDecision();
	ApplyMovementPace(*Body, NewDecision);
	// 목소리는 시야를 놓쳐도 바로 가라앉지 않고 목격 위치 기억이 남은 동안(수색이 끝날 때까지) 흥분을 유지한다.
	// 더 최근 소리를 조사하느라 수색을 미룬 동안에도 기억은 남아 있어 흥분이 이어진다.
	Body->SetVoiceAgitated(NewDecision.bTargetVisible || NewDecision.bCanAttack || TargetSensing->HasLastSeenLocation() || DamageClue.IsSet());
	ApplyLookTarget(*Body, NewDecision);
	ScheduleRefresh(NewDecision);
	if (NewDecision == Decision) return;
	Decision = NewDecision;
	UE_LOG(LogPDZombie, Verbose, TEXT("%s decision attack=%d visible=%d noise=%d lastSeen=%d return=%d"), *GetNameSafe(Body),
		Decision.bCanAttack, Decision.bTargetVisible, Decision.bHasNoise, HasLastSeen(), Decision.bShouldReturnHome);
	OnDecisionChanged.Broadcast();
}

void APDZombieController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!HasAuthority() || bBehaviorStopped || !Zombie.IsValid()) return;
	// 플레이어 총성·폭발은 좀비 BP의 청각 거리로 따로 판정한다(UPDZombieHearingSubsystem). 무기 데이터의 소음 거리를 따르는 엔진 청각은 무시한다.
	if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>() && Stimulus.WasSuccessfullySensed() && IsHostile(Actor) &&
		PDZombieHearingRules::Classify(Stimulus.Tag) == PDZombieHearingRules::ENoiseKind::None)
	{
		TargetSensing->RememberNoise(Stimulus.StimulusLocation);
		NoiseTime = GetWorld()->GetTimeSeconds();
		bLoudNoise = IsLoudNoiseTag(Stimulus.Tag);
	}
	RefreshDecision();
}

void APDZombieController::ApplyLookTarget(APDZombie& Body, const FDecision& CurrentDecision) const
{
	// 애니메이션이 머리를 돌릴 곳: 표적 > 조사할 소리 > 목격·피격 단서 > 없음(판단과 같은 우선순위).
	// 단서 지점 주변을 돌아볼 때는 고개를 한 점에 고정하면 부자연스러워 걷는 동작에 맡긴다.
	// 숨어 기다리는 동안은 벽 너머 표적을 쳐다보지 않는다(공격할 수 있게 되면 바라본다).
	if (Siege == ESiege::Hiding && !CurrentDecision.bCanAttack)
	{
		Body.SetLookTarget(nullptr, FVector::ZeroVector, false);
	}
	else if (CurrentDecision.bTargetVisible || CurrentDecision.bCanAttack)
	{
		Body.SetLookTarget(CurrentTarget.Get(), FVector::ZeroVector, true);
	}
	else if (SearchMovement == ESearchMovement::Sweep)
	{
		Body.SetLookTarget(nullptr, FVector::ZeroVector, false);
	}
	else if (CurrentDecision.bHasNoise)
	{
		Body.SetLookTarget(nullptr, GetNoiseLocation(), true);
	}
	else if (CurrentDecision.SearchClue == ESearchClue::Damage && DamageClue.IsSet())
	{
		Body.SetLookTarget(nullptr, DamageClue.GetValue(), true);
	}
	else if (CurrentDecision.SearchClue == ESearchClue::Sight)
	{
		Body.SetLookTarget(nullptr, GetLastSeenLocation(), true);
	}
	else
	{
		Body.SetLookTarget(nullptr, FVector::ZeroVector, false);
	}
}

bool APDZombieController::IsLoudNoiseTag(const FName NoiseTag)
{
	// 기획 소음 점수로 크기를 나눈다: 총성(1점)보다 점수가 큰 소리(폭발 3점)는 큰 소리다.
	return PDZombieNoiseRules::GetPoints(NoiseTag) > UPDZombieBalanceData::Get().GunshotPoints;
}

void APDZombieController::RequestReturnIfAway()
{
	if (const APDZombie* Body = Zombie.Get()) bReturnPending = !Body->IsAtHome();
}

void APDZombieController::FinishInvestigation()
{
	SearchMovement = ESearchMovement::None;
	TargetSensing->ClearNoise();
	RequestReturnIfAway();
	RefreshDecision();
}

void APDZombieController::NoticeDamageSource(const AActor& Attacker)
{
	if (!HasAuthority() || bBehaviorStopped || !Zombie.IsValid()) return;
	const bool bReactImmediately = !DamageClue.IsSet() && !Decision.bTargetVisible;
	DamageClue = Attacker.GetActorLocation();
	DamageTime = GetWorld()->GetTimeSeconds();
	bReturnPending = false;
	if (Siege == ESiege::Hiding) bHideCompromised = true;
	if (bReactImmediately) RefreshDecision();
}

void APDZombieController::ApplyMovementPace(APDZombie& Body, const FDecision& CurrentDecision) const
{
	// 소리를 들으면 소리 조사 속도로 그 위치에 간다. 소음으로 생성된 좀비와 큰 소리(폭발)는 추적 속도로 온다. 도착 후 돌아볼 때는 수색 속도다.
	const bool bGoingToNoise = CurrentDecision.bHasNoise && SearchMovement != ESearchMovement::Sweep;
	const bool bRushToNoise = bGoingToNoise && (bLoudNoise || Body.GetZombieRole() == EPDZombieRole::NoiseSpawned);
	const bool bChasing = CurrentDecision.bTargetVisible || CurrentDecision.bCanAttack ||
		SearchMovement == ESearchMovement::Approach || bRushToNoise;
	const AActor* Target = CurrentTarget.Get();
	const bool bWalkAroundThrowTarget = CurrentDecision.bTargetVisible && Target &&
		Target->GetActorLocation().Z > Body.GetActorLocation().Z && Body.ShouldHoldToThrow(Target);
	Body.SetMovementPace(bChasing && !bWalkAroundThrowTarget, SearchMovement == ESearchMovement::Sweep, bGoingToNoise);
}

void APDZombieController::SetSearchMovement(const ESearchMovement Movement)
{
	if (SearchMovement == Movement) return;
	SearchMovement = Movement;
	if (APDZombie* Body = Zombie.Get())
	{
		ApplyMovementPace(*Body, Decision);
		ApplyLookTarget(*Body, Decision);
	}
}

void APDZombieController::FinishSearch()
{
	SearchMovement = ESearchMovement::None;
	if (Decision.SearchClue == ESearchClue::Damage)
	{
		DamageClue.Reset();
		if (LostSightTime <= DamageTime) TargetSensing->ClearLastSeen();
		if (NoiseTime <= DamageTime) TargetSensing->ClearNoise();
	}
	else
	{
		TargetSensing->ClearLastSeenInvestigation();
		if (DamageTime <= LostSightTime) DamageClue.Reset();
	}
	RequestReturnIfAway();
	RefreshDecision();
}

void APDZombieController::FinishBlockedChase(AActor& Target)
{
	// 파견 개체는 길이 끊겨도 표적을 유효한 동안 유지한다. 추적 태스크가 재시도 간격(1초)마다 다시 길을 찾는다.
	if (IsDispatched())
	{
		RefreshDecision();
		return;
	}
	EndSiege();
	BlockedTarget = &Target;
	BlockedTargetLocation = Target.GetActorLocation();
	const APDZombie* Body = Zombie.Get();
	BlockedTargetUntil = GetWorld()->GetTimeSeconds() + (Body ? Body->GetUnreachableIgnoreSeconds() : PDZombieAIRules::BlockedTargetRetrySeconds);
	RefreshDecision();
}

bool APDZombieController::IsSiegeTargetValid(AActor* Target) const
{
	const APDZombie* Body = Zombie.Get();
	if (!Body || !IsValid(Target) || !IsHostile(Target)) return false;
	if (const APDCharacterBase* TargetBody = Cast<APDCharacterBase>(Target); TargetBody && !TargetBody->IsAlive()) return false;
	const float MaxDistance = Body->GetLoseSightRadius() + Body->GetStats().HideSearchRadius;
	return FVector::DistSquared(Body->GetActorLocation(), Target->GetActorLocation()) <= FMath::Square(MaxDistance);
}

void APDZombieController::BeginSiege(AActor& Target)
{
	if (!HasAuthority() || bBehaviorStopped) return;
	APDZombie* Body = Zombie.Get();
	if (!Body) return;
	if (Siege == ESiege::None || SiegeTarget.Get() != &Target)
	{
		HideEndTime = GetWorld()->GetTimeSeconds() + Body->GetStats().HideWaitSeconds;
	}
	if (Siege != ESiege::Hiding) UE_LOG(LogPDZombie, Verbose, TEXT("%s siege: hide from %s"), *GetNameSafe(Body), *GetNameSafe(&Target));
	Siege = ESiege::Hiding;
	SiegeTarget = &Target;
	CurrentTarget = &Target;
	bHideCompromised = false;
	bChasePathPartial = false;
	ApplyLookTarget(*Body, Decision);
}

void APDZombieController::BeginPounce()
{
	if (Siege != ESiege::Hiding) return;
	// 파견 개체는 원래 시야와 관계없이 표적을 유지하므로 따로 붙잡아 둘 필요가 없다.
	if (IsDispatched())
	{
		EndSiege();
		return;
	}
	Siege = ESiege::Pouncing;
	PounceUntil = GetWorld()->GetTimeSeconds() + PDZombieAIRules::PounceSeconds;
	UE_LOG(LogPDZombie, Verbose, TEXT("%s siege: pounce"), *GetNameSafe(GetPawn()));
	APDZombie* Body = Zombie.Get();
	if (UPDZombieSubsystem* Crowd = UPDZombieSubsystem::Get(this); Crowd && Body) Crowd->ReleaseHidePoint(*Body);
	// 시간 안에 못 찾으면 뛰쳐나온 순간의 표적 위치부터 수색한다.
	if (const AActor* Target = SiegeTarget.Get()) TargetSensing->RememberVisibleTarget(*Target);
	if (Body) ApplyLookTarget(*Body, Decision);
}

void APDZombieController::EndSiege()
{
	bChasePathPartial = false;
	if (Siege == ESiege::None) return;
	Siege = ESiege::None;
	UE_LOG(LogPDZombie, Verbose, TEXT("%s siege: end"), *GetNameSafe(GetPawn()));
	SiegeTarget.Reset();
	bHideCompromised = false;
	APDZombie* Body = Zombie.Get();
	if (UPDZombieSubsystem* Crowd = UPDZombieSubsystem::Get(this); Crowd && Body) Crowd->ReleaseHidePoint(*Body);
	if (Body) ApplyLookTarget(*Body, Decision);
}

bool APDZombieController::ConsumeHideCompromised()
{
	const bool bResult = bHideCompromised;
	bHideCompromised = false;
	return bResult;
}

bool APDZombieController::IsDispatched() const
{
	const APDZombie* Body = Zombie.Get();
	return Body && Body->GetZombieRole() == EPDZombieRole::Disruptor;
}

bool APDZombieController::GetDispatchExit(FVector& OutLocation) const
{
	if (!DispatchExit.IsSet()) return false;
	OutLocation = DispatchExit.GetValue();
	return true;
}

void APDZombieController::NotifyReturnedHome()
{
	bReturnPending = false;
	// 소음으로 생성된 좀비는 출발 포인트로 돌아오면 사라진다(쓴 생성 예산은 그대로). 태스크 진행 중이라 바로 지우지 않고 곧 사라지게 한다.
	if (APDZombie* Body = Zombie.Get(); Body && Body->GetZombieRole() == EPDZombieRole::NoiseSpawned)
	{
		Body->SetLifeSpan(0.1f);
		return;
	}
	RefreshDecision();
}

void APDZombieController::InvestigateNoise(const FVector& Location, const FName NoiseTag)
{
	if (!HasAuthority() || bBehaviorStopped) return;
	TargetSensing->RememberNoise(Location);
	NoiseTime = GetWorld()->GetTimeSeconds();
	bLoudNoise = IsLoudNoiseTag(NoiseTag);
	RefreshDecision();
}

bool APDZombieController::CanHearFootstep() const
{
	return GetWorld()->GetTimeSeconds() >= FootstepRestUntil;
}

void APDZombieController::HearFootstep(const FVector& Location)
{
	if (!HasAuthority() || bBehaviorStopped) return;
	const APDZombie* Body = Zombie.Get();
	FootstepRestUntil = GetWorld()->GetTimeSeconds() + (Body ? Body->GetFootstepRehearSeconds() : 0.0f);
	InvestigateNoise(Location, PDZombieHearingRules::FootstepNoiseTag);
}

void APDZombieController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	if (Result.IsFailure() && !Result.IsInterrupted())
	{
		LastFailedMoveRequestID = RequestID;
		LastMoveFailureTime = GetWorld()->GetTimeSeconds();
	}
}

bool APDZombieController::GetMoveFailureTime(const FAIRequestID RequestID, float& OutFailureTime) const
{
	if (!RequestID.IsValid() || RequestID.GetID() != LastFailedMoveRequestID.GetID()) return false;
	OutFailureTime = LastMoveFailureTime;
	return true;
}

void APDZombieController::HandleZombieDied(APDZombie* DeadZombie)
{
	StopBehavior();
}

void APDZombieController::ScheduleRefresh(const FDecision& Current)
{
	const UPDZombieBalanceData& Balance = UPDZombieBalanceData::Get();
	const bool bBusy = Current.bTargetVisible || Current.bCanAttack || Current.bHasNoise ||
		Current.SearchClue != ESearchClue::None || Current.bShouldReturnHome;
	// 할 일이 있으면 거리를 잴 필요 없이 기본 간격이다.
	const bool bQuiet = !bBusy && IsQuietDistance(GetNearestPlayerDistance(), Balance);
	// 성능: 할 일 없이 먼 좀비는 StateTree(배회)도 덜 자주 돌린다. 할 일이 생기면 바로 매 프레임으로 되돌린다(판단 알림보다 먼저).
	const float TreeInterval = bQuiet ? Balance.QuietStateTreeTickInterval : 0.0f;
	if (!FMath::IsNearlyEqual(StateTreeAI->GetComponentTickInterval(), TreeInterval)) StateTreeAI->SetComponentTickIntervalAndCooldown(TreeInterval);
	const float MoveInterval = bQuiet ? Balance.QuietMovementTickInterval : 0.0f;
	UCharacterMovementComponent* Movement = Zombie.IsValid() ? Zombie->GetCharacterMovement() : nullptr;
	if (Movement && !FMath::IsNearlyEqual(Movement->GetComponentTickInterval(), MoveInterval)) Movement->SetComponentTickIntervalAndCooldown(MoveInterval);
	const float Interval = bQuiet ? Balance.QuietDecisionRefreshInterval : Balance.DecisionRefreshInterval;
	GetWorldTimerManager().SetTimer(RefreshTimer, this, &ThisClass::RefreshDecision, Interval, false);
}

float APDZombieController::GetNearestPlayerDistance() const
{
	const APawn* Body = GetPawn();
	if (!Body) return TNumericLimits<float>::Max();
	float NearestSquared = TNumericLimits<float>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (Player) NearestSquared = FMath::Min(NearestSquared, static_cast<float>(FVector::DistSquared(Body->GetActorLocation(), Player->GetActorLocation())));
	}
	return NearestSquared == TNumericLimits<float>::Max() ? NearestSquared : FMath::Sqrt(NearestSquared);
}

float APDZombieController::ChooseRefreshInterval(const bool bBusy, const float NearestPlayerDistance)
{
	const UPDZombieBalanceData& Balance = UPDZombieBalanceData::Get();
	return !bBusy && IsQuietDistance(NearestPlayerDistance, Balance) ? Balance.QuietDecisionRefreshInterval : Balance.DecisionRefreshInterval;
}

bool APDZombieController::IsQuietDistance(const float NearestPlayerDistance, const UPDZombieBalanceData& Balance)
{
	// 소리를 들으면 바로 판단하므로(InvestigateNoise·OnTargetPerceptionUpdated), 멀리서 간격을 늘려도 소리 반응은 늦어지지 않는다.
	return NearestPlayerDistance > Balance.QuietDistance;
}

void APDZombieController::StopBehavior()
{
	if (bBehaviorStopped) return;
	bBehaviorStopped = true;
	EndSiege();
	SearchMovement = ESearchMovement::None;
	Decision = FDecision();
	GetWorldTimerManager().ClearTimer(RefreshTimer);
	CurrentTarget.Reset();
	BlockedTarget.Reset();
	DamageClue.Reset();
	TargetSensing->ClearLastSeen();
	TargetSensing->ClearNoise();
	StopMovement();
	if (StateTreeAI->IsRunning()) StateTreeAI->StopLogic(TEXT("Zombie stopped"));
}
