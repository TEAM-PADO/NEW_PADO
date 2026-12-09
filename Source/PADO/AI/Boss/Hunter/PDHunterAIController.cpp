#include "PDHunterAIController.h"

#include "PDHunter.h"
#include "PDHunterCombatComponent.h"
#include "PDHunterTrapComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "AI/PDAIAim.h"
#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Algo/AllOf.h"
#include "Components/StateTreeAIComponent.h"
#include "StateTree.h"
#include "UObject/UObjectGlobals.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Sight.h"
#include "CoreGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDHunterTarget, Log, All);

APDHunterAIController::APDHunterAIController()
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
	// 보스는 보이는 즉시 확정하고, 시야 거리·각도는 위 Sight 설정을 그대로 쓴다. 소리·근접 탄은 쓰지 않는다.
	ThreatMemory = CreateDefaultSubobject<UPDAIThreatMemoryComponent>(TEXT("ThreatMemory"));
	ThreatMemory->bUsePerceptionSightConfig = true;
	ThreatMemory->bInstantDetection = true;
	ThreatMemory->CloseAwarenessRadius = 0.0f;
	ThreatMemory->ForgetSeconds = 600.0f;
	ThreatMemory->NearMissRadius = 0.0f;
	ThreatMemory->GunshotHearingDistance = 0.0f;
	SearchSweep = CreateDefaultSubobject<UPDAISearchSweepComponent>(TEXT("SearchSweep"));
	// 같은 층 판단은 마지막 목격 위치 도착 판정(IsSameFloorNear)과 같은 캡슐 반 높이 기준이다.
	SearchSweep->bUseCapsuleHalfHeightAsMaxHeight = true;
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
}

void APDHunterAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	Hunter = Cast<APDHunter>(InPawn);
	if (!HasAuthority() || !Hunter.IsValid()) return;
	ThreatMemory->SetHostilityFilter([this](AActor* Candidate) { return IsEligibleTarget(Candidate); });

	// 지각은 교전 중 시야 한계까지 받는다. 전투 전 발견은 UpdateDiscovery가 DetectionRange로 따로 제한한다.
	SightConfig->SightRadius = FMath::Max3(DetectionRange, AttackRange, CombatSightRange);
	SightConfig->LoseSightRadius = SightConfig->SightRadius + 500.0f;
	Perception->ConfigureSense(*SightConfig);

	Hunter->OnBossDied.AddUniqueDynamic(this, &ThisClass::HandleBossDied);
	if (const UPDAbilitySystemComponent* ASC = Hunter->GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		}
	}
	Behavior = EPDHunterBehavior::Idle;
	SetPatrolSpeed(true);
	ClearTransitionSignals();
	StateTreeStepElapsed = 0.0f;
	WaitBeforePatrol(true);
#if WITH_DEV_AUTOMATION_TESTS
	if (bSkipStateTreeStartForTests) return;
#endif
	StateTreeAI->SetStateTree(LoadObject<UStateTree>(nullptr, TEXT("/Game/PADO/AI/StateTree/ST_Hunter.ST_Hunter")));
	StateTreeAI->StartLogic();
}

void APDHunterAIController::OnUnPossess()
{
	StopBehavior();
	Super::OnUnPossess();
}

void APDHunterAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopBehavior();
	Super::EndPlay(EndPlayReason);
}

bool APDHunterAIController::SetPriorityTarget(AActor* NewTarget)
{
	if (!HasAuthority() || !Hunter.IsValid() || Behavior == EPDHunterBehavior::Stopped || !IsEligibleTarget(NewTarget)) return false;
	if (Behavior == EPDHunterBehavior::Idle || Behavior == EPDHunterBehavior::Return)
	{
		return RequestCombat(NewTarget, true, ECombatRequestSource::Priority);
	}
	// 수색 중에는 교전 진입 때 이 표적을 적용한다. 앞선 요청보다 우선한다.
	if (Behavior == EPDHunterBehavior::Search) return RequestCombat(NewTarget, false, ECombatRequestSource::Priority);
	// 진행 중인 고정 사격은 끊지 않는다. 덫 요청은 대기열에 남아 고정 사격이 끝난 뒤 UpdateTargetChoice가 적용한다.
	// 아직 쏘지 않은 일반 고정이고 덫 반응이 기다리면 덫 반응이 먼저다(공격 컴포넌트가 그 고정을 취소한다).
	if (Hunter->GetCombatComponent()->IsFixedShot() && !Hunter->GetCombatComponent()->IsLockYieldingToTrap()
		&& CurrentTarget.Get() != NewTarget)
	{
		NoteTargetHold(TEXT("priority waits for fixed shot"));
		return true;
	}
	SwitchTarget(NewTarget, false, TEXT("priority"));
	return true;
}

// ---------------------------------------------------------------------------
// StateTree 상태 태스크

bool APDHunterAIController::EnterStateTreeBehavior(const EPDHunterBehavior State)
{
	if (!HasAuthority() || !Hunter.IsValid() || Behavior == EPDHunterBehavior::Stopped
		|| State == EPDHunterBehavior::Stopped) return false;
	const EPDHunterBehavior Previous = Behavior;
	// 교전 요청은 Combat Requested 조건과 같은 규칙으로 검사한 뒤 그 표적을 그대로 적용한다.
	const bool bHasRequest = bCombatRequested;
	const bool bRequestValid = IsCombatRequestValid();
	AActor* RequestTarget = CombatRequestTarget.Get();
	const bool bEngage = bCombatRequestEngages;
	const bool bStartHold = !bCombatRequestPriority;
	ClearTransitionSignals();
	// 시작 상태 진입(이미 대기)과 같은 상태 재선택은 시작 동작을 다시 하지 않는다.
	if (State == Previous) return true;
	// 교전을 벗어나면 이탈·돌진을 끝내고 속도를 돌린다. 다음 상태의 이동 요청보다 먼저라 그 이동을 멈추지 않는다.
	EndDisengage();
	EndCharge();
	EndShotgunStrafe();
	// 수색을 벗어나면(재발견·귀환) 수색 이동·속도를 정리한다. 다음 상태의 이동 요청보다 먼저라 그 이동을 멈추지 않는다.
	if (Previous == EPDHunterBehavior::Search) SearchSweep->EndSearch();
	if (Previous == EPDHunterBehavior::Idle) SetPatrolSpeed(false);
	// 대기를 벗어나면 남은 순찰 이동을 멈춘다. 교전 이동·후딜 재배치가 순찰 목적지로 이어지지 않게 한다.
	if (Previous == EPDHunterBehavior::Idle && bPatrolMoving)
	{
		bPatrolMoving = false;
		StopMovement();
	}

	switch (State)
	{
	case EPDHunterBehavior::Idle:
		// 귀환을 마치면 체력은 유지하고 피해 참여를 정리한다. 다른 상태에서 바로 대기로 오면 행동만 바꾼다.
		if (Previous == EPDHunterBehavior::Return) FinishReturn();
		else Behavior = EPDHunterBehavior::Idle;
		// 잠시 멈췄다가 순찰을 시작한다.
		WaitBeforePatrol(true);
		SetPatrolSpeed(true);
		return true;
	case EPDHunterBehavior::Chase:
		if (bHasRequest)
		{
			if (!bRequestValid) return false;
			// 대기·귀환: 교전 단계로 전환하고 요청 표적을 쓴다.
			if (bEngage) return Engage(RequestTarget, bStartHold);
			// 수색: 요청 표적이 현재 표적과 다를 때만 바꾼다. 같은 표적을 다시 본 경우 유지시간을 새로 세지 않는다.
			SwitchTarget(RequestTarget, bStartHold, TEXT("resume from search"));
			if (Previous == EPDHunterBehavior::Search) Hunter->PlayVoice(EPDHunterVoice::Reacquire);
		}
		Behavior = EPDHunterBehavior::Chase;
		SearchElapsed = 0.0f;
		return true;
	case EPDHunterBehavior::Search:
		BeginSearch();
		Hunter->PlayVoice(EPDHunterVoice::Search);
		return true;
	case EPDHunterBehavior::Return:
		BeginReturn();
		// 수색을 채우고 돌아갈 때만 말한다. 레이드 종료·정지는 이 경로로 오지 않는다.
		if (Previous == EPDHunterBehavior::Search) Hunter->PlayVoice(EPDHunterVoice::GiveUp);
		return true;
	default:
		return false;
	}
}

void APDHunterAIController::TickStateTreeBehavior(const EPDHunterBehavior State, const float DeltaSeconds)
{
	TickStateTreeBehaviorAtFrame(State, DeltaSeconds, GFrameCounter);
}

void APDHunterAIController::TickStateTreeBehaviorAtFrame(const EPDHunterBehavior State, const float DeltaSeconds,
	const uint64 Frame)
{
	// 감지·공격 갱신은 현재 상태의 태스크 하나만 한다. 부모 상태에 둔 태스크나 같은 프레임의 중복 호출은 건너뛴다.
	if (Behavior == EPDHunterBehavior::Stopped || State != Behavior
		|| Frame == LastStateTreeStepFrame) return;
	LastStateTreeStepFrame = Frame;
	StateTreeStepElapsed += DeltaSeconds;
	if (StateTreeStepElapsed < 0.1f) return;
	const float Step = StateTreeStepElapsed;
	StateTreeStepElapsed = 0.0f;
	RefreshBehavior(Step);
}

bool APDHunterAIController::HasTransitionSignal(const EPDHunterTransitionSignal Signal) const
{
	if (!Hunter.IsValid() || Behavior == EPDHunterBehavior::Stopped) return false;
	switch (Signal)
	{
	case EPDHunterTransitionSignal::CombatRequested:
		return Behavior != EPDHunterBehavior::Chase && IsCombatRequestValid();
	case EPDHunterTransitionSignal::TargetLost:
		return bTargetLostSignal && Behavior == EPDHunterBehavior::Chase;
	case EPDHunterTransitionSignal::SearchFinished:
		return bSearchFinishedSignal && Behavior == EPDHunterBehavior::Search;
	case EPDHunterTransitionSignal::ArrivedHome:
		// 도착은 재발견과 같은 판단에서 정한 값만 읽는다. 판단 사이에 도착해도 다음 판단까지 전환하지 않는다.
		return bArrivedHomeSignal && Behavior == EPDHunterBehavior::Return;
	default:
		return false;
	}
}

bool APDHunterAIController::RequestEngage(AActor* Target, const bool bFromSight)
{
	return RequestCombat(Target, true, bFromSight ? ECombatRequestSource::Sight : ECombatRequestSource::Damage);
}

void APDHunterAIController::RequestResumeFromSearch(AActor& Target)
{
	RequestCombat(&Target, false, ECombatRequestSource::Sight);
}

bool APDHunterAIController::RequestCombat(AActor* Target, const bool bEngage, const ECombatRequestSource Source)
{
	if (!IsEligibleTarget(Target) || (bEngage && !CanEngage())) return false;
	// 유효한 요청이 있으면 유지한다. 단, 우선 표적은 항상 바꾸고, 피격은 다음 판단에 사라질 시야 요청을 바꾼다.
	if (IsCombatRequestValid())
	{
		const bool bReplace = Source == ECombatRequestSource::Priority
			|| (Source == ECombatRequestSource::Damage && bCombatRequestFromSight);
		if (!bReplace) return true;
	}
	bCombatRequested = true;
	bCombatRequestEngages = bEngage;
	bCombatRequestPriority = Source == ECombatRequestSource::Priority;
	bCombatRequestFromSight = Source == ECombatRequestSource::Sight;
	CombatRequestTarget = Target;
	return true;
}

bool APDHunterAIController::IsCombatRequestValid() const
{
	return bCombatRequested && IsEligibleTarget(CombatRequestTarget.Get()) && (!bCombatRequestEngages || CanEngage());
}

void APDHunterAIController::ClearTransitionSignals()
{
	bCombatRequested = false;
	bCombatRequestEngages = false;
	bCombatRequestPriority = false;
	bCombatRequestFromSight = false;
	CombatRequestTarget.Reset();
	bTargetLostSignal = false;
	bSearchFinishedSignal = false;
	bArrivedHomeSignal = false;
}

bool APDHunterAIController::CanEngage() const
{
	// 시작 인원은 InitializeForRaid가 성공할 때만 1 이상으로 정해진다. 그 전에는 공통 기반이 교전 전환을 거부한다.
	if (!Hunter.IsValid() || Hunter->GetStartingPlayerCount() < 1 || !Hunter->IsAlive()) return false;
	const EPDBossEncounterPhase Phase = Hunter->GetEncounterPhase();
	return Phase != EPDBossEncounterPhase::Dead && Phase != EPDBossEncounterPhase::RaidEnded;
}

bool APDHunterAIController::HasArrivedHome() const
{
	// 귀환 완료는 실제 시작 위치까지의 거리로만 판정한다. 이동 성공 알림은 부분 경로 끝일 수 있다.
	return Hunter.IsValid() && IsSameFloorNear(Hunter->GetNavAgentLocation(), Hunter->GetHomeLocation(), HomeAcceptanceRadius);
}

EPDHunterBehavior APDHunterAIController::GetStepBehavior() const
{
	// 교전 요청은 Hunter Combat에 진입해야 공격한다. 표적 상실·수색 완료는 신호를 낸 판단부터 공격을 멈춘다.
	if (bTargetLostSignal) return EPDHunterBehavior::Search;
	if (bSearchFinishedSignal) return EPDHunterBehavior::Return;
	return Behavior;
}

// ---------------------------------------------------------------------------
// 판단

void APDHunterAIController::RefreshBehavior(const float DeltaSeconds)
{
	if (!Hunter.IsValid()) return;
	TArray<AActor*> SeenActors;
	ThreatMemory->SenseUpdate(DeltaSeconds);
	ThreatMemory->GetSpottedActors(SeenActors);
	UpdateBehavior(SeenActors, DeltaSeconds);
}

void APDHunterAIController::GetPlayerViewPoint(FVector& Location, FRotator& Rotation) const
{
	if (Hunter.IsValid() && Hunter->GetCombatComponent()->GetShotView(Location, Rotation)) return;
	Super::GetPlayerViewPoint(Location, Rotation);
}

void APDHunterAIController::UpdateBehavior(const TArray<AActor*>& VisibleActors, const float DeltaSeconds)
{
	if (!HasAuthority() || !Hunter.IsValid() || Behavior == EPDHunterBehavior::Stopped) return;
	const EPDBossEncounterPhase Phase = Hunter->GetEncounterPhase();
	if (Phase == EPDBossEncounterPhase::Dead || Phase == EPDBossEncounterPhase::RaidEnded || !Hunter->IsAlive())
	{
		StopBehavior();
		return;
	}
	BehaviorTime += DeltaSeconds;
	UpdateAllAroundSight(VisibleActors);
	// 표적 상실·수색 완료·귀환 도착과 시야로 생긴 교전 요청은 판단마다 다시 계산한다.
	// 그 사이 가려지거나 발견 범위를 벗어난 플레이어로 교전하지 않는다. 피격·우선 표적 요청은 진입할 때까지 유지한다.
	bTargetLostSignal = false;
	bSearchFinishedSignal = false;
	bArrivedHomeSignal = false;
	if (bCombatRequested && bCombatRequestFromSight)
	{
		bCombatRequested = false;
		bCombatRequestEngages = false;
		bCombatRequestPriority = false;
		bCombatRequestFromSight = false;
		CombatRequestTarget.Reset();
	}

	TArray<AActor*> EligibleVisible;
	for (AActor* Actor : VisibleActors)
	{
		if (IsEligibleTarget(Actor)) EligibleVisible.AddUnique(Actor);
	}
	switch (Behavior)
	{
	case EPDHunterBehavior::Idle:
		if (AActor* Found = UpdateDiscovery(EligibleVisible, DeltaSeconds, true)) RequestEngage(Found, true);
		UpdatePatrol();
		break;
	case EPDHunterBehavior::Return:
		// 귀환 중 재발견은 공원 밖이어도 전투를 재개한다. 재발견이 귀환 완료보다 우선한다.
		if (AActor* Found = UpdateDiscovery(EligibleVisible, DeltaSeconds, false)) RequestEngage(Found, true);
		else UpdateReturn();
		break;
	case EPDHunterBehavior::Chase:
	case EPDHunterBehavior::Search:
		SightSeconds.Reset();
		UpdateCombat(EligibleVisible, DeltaSeconds);
		break;
	default:
		break;
	}
	// 덫 투척은 교전 중에만 시작한다. 수색·귀환으로 넘어가면 아직 놓지 않은 투척을 취소한다.
	// 표적 상실·수색 완료가 이번 판단에서 정해졌으면 상태 진입 전이어도 공격하지 않는다.
	// 이탈 중에는 투척도 공격도 쉰다(스나이퍼 고정·투척이 이탈 이동을 멈추지 않게). 샷건 재교전 금지 시간은 공격 컴포넌트가 센다.
	AActor* ActionTarget = GetStepBehavior() == EPDHunterBehavior::Chase && !bDisengaging ? CurrentTarget.Get() : nullptr;
	// 돌진 중에는 투척하지 않는다(투척 동작이 이동을 멈춘다). 사격은 그대로 판단한다(8m 안이면 샷건).
	Hunter->GetTrapComponent()->UpdateThrow(bCharging ? nullptr : ActionTarget);
	Hunter->GetCombatComponent()->UpdateAttack(ActionTarget, bTargetVisible, DeltaSeconds, AttackRange);
	// 샷건 교전이 이번 판단에서 한도로 끝났으면 이탈을 시작한다. 진행 중인 이탈은 끝 조건을 본다.
	UpdateDisengage();
	// 실제 저격 발사로 후딜이 시작됐으면 조건을 보고 돌진한다. 돌진하지 않으면 기존 후딜 재배치를 한다.
	UpdateCharge();
	// 샷건 사격 중에는 표적 주위를 돈다.
	UpdateShotgunStrafe();
	UpdateRecoveryReposition();
}

void APDHunterAIController::UpdateCombat(const TArray<AActor*>& EligibleVisible, const float DeltaSeconds)
{
	const bool bSearching = Behavior == EPDHunterBehavior::Search;

	// 1) 기절·사망·탈출·접속 종료한 표적은 최소 유지시간과 관계없이 즉시 다시 고른다.
	if (CurrentTarget.IsValid() && !IsEligibleTarget(CurrentTarget.Get()))
	{
		// 쓰러뜨린 경우만 말한다. 탈출(관전 전환)·접속 종료는 몸이 사라지거나 플레이어 조종이 풀린 것으로 구분한다.
		const APDCharacterBase* Fallen = Cast<APDCharacterBase>(CurrentTarget.Get());
		const UPDHealthComponent* FallenHealth = IsValid(Fallen) && Fallen->IsPlayerControlled() ? Fallen->GetHealthComponent() : nullptr;
		if (FallenHealth && (FallenHealth->IsDowned() || FallenHealth->IsDead())) Hunter->PlayVoice(EPDHunterVoice::TargetDown);
		ClearTarget();
		if (AActor* Next = SelectBestTarget(EligibleVisible))
		{
			// 수색 중 새 표적은 교전 재개다. 교전 중이면 바로 바꿔 이어서 쫓는다.
			if (bSearching) { RequestResumeFromSearch(*Next); return; }
			SwitchTarget(Next, true, TEXT("target invalid"));
		}
		else if (Behavior == EPDHunterBehavior::Chase)
		{
			// 마지막으로 본 자리에서 남은 플레이어를 찾는다. 고정 사격 중이어도 무효 표적은 여기서 끝낸다.
			bTargetLostSignal = true;
			return;
		}
	}
	// 2) 고정 사격은 최근 공격자·근접 위협·덫 발동·엄폐와 관계없이 정해진 방향으로 마친다. 무효 표적은 위에서 먼저 제외한다.
	// 공격자 이력과 덫 요청은 HandleDamaged·공격 컴포넌트가 계속 기록하고, 고정 사격이 끝난 판단부터 반영한다.
	bTargetVisible = CurrentTarget.IsValid() && EligibleVisible.Contains(CurrentTarget.Get());
	// 단, 아직 쏘지 않은 일반 고정은 덫 반응 요청이 생기면 아래 덫 우선 선정으로 넘긴다.
	if (CurrentTarget.IsValid() && Hunter->GetCombatComponent()->IsFixedShot() && !Hunter->GetCombatComponent()->IsLockYieldingToTrap())
	{
		if (bTargetVisible)
		{
			ThreatMemory->RememberSighting(*CurrentTarget);
			CurrentTargetSeenTime = BehaviorTime;
		}
		SetFocalPoint(Hunter->GetCombatComponent()->GetAimPoint());
		NoteTargetHold(TEXT("fixed shot"));
		return;
	}
	if (bSearching)
	{
		// 수색 중 현재 표적은 가려져 있다. 다른 플레이어가 보이면 시야 상실 유예가 지난 뒤 그중 최고 점수와 교전을 재개한다.
		const bool bGraceOver = !CurrentTarget.IsValid() || BehaviorTime - CurrentTargetSeenTime >= LostSightGraceSeconds;
		if (!bTargetVisible && bGraceOver)
		{
			if (AActor* Best = SelectBestTarget(EligibleVisible)) { RequestResumeFromSearch(*Best); return; }
		}
	}
	else
	{
		// 3) 덫 반응 요청, 4) 점수 선정.
		UpdateTargetChoice(EligibleVisible);
	}

	AActor* Target = CurrentTarget.Get();
	bTargetVisible = Target && EligibleVisible.Contains(Target);
	if (bTargetVisible)
	{
		ThreatMemory->RememberSighting(*Target);
		CurrentTargetSeenTime = BehaviorTime;
		// 수색 중 현재 표적을 다시 보면 같은 표적으로 교전을 재개한다(유지시간을 새로 세지 않는다).
		if (bSearching) { RequestResumeFromSearch(*Target); return; }
		SearchElapsed = 0.0f;
		// 이탈 중에는 다가가거나 멈추지 않고 이탈 이동을 이어 간다. 덫에 붙잡힌 표적이 생기면 이탈을 끝내고 덫 반응을 한다.
		if (bDisengaging)
		{
			if (!Hunter->GetCombatComponent()->HasTrapShotFor(*Target))
			{
				SetFocalPoint(PDAIAim::GetPoint(*Target, NAME_None));
				return;
			}
			EndDisengage();
		}
		// 돌진 중에는 사거리 안이어도 멈추지 않고 표적에게 달려간다. 끝 조건(8m·시간·덫 반응 등)은 UpdateCharge가 본다.
		if (bCharging && !Hunter->GetCombatComponent()->GetTrapShotTarget())
		{
			SetFocalPoint(PDAIAim::GetPoint(*Target, NAME_None));
			return;
		}
		// 덫에 붙잡힌 표적은 몸이 보여도 머리까지 사선이 막히면 쏠 수 없는 것으로 보고 사격 위치로 옮긴다.
		if (Hunter->GetCombatComponent()->HasTrapShotFor(*Target)
			&& FVector::DistSquared(Hunter->GetActorLocation(), Target->GetActorLocation()) <= FMath::Square(AttackRange)
			&& !HasFiringLine(Hunter->GetPawnViewLocation(), *Target))
		{
			bTargetVisible = false;
			SecureTrapShotPosition(*Target);
			return;
		}
		ApproachTarget(*Target);
		return;
	}
	if (Behavior == EPDHunterBehavior::Chase)
	{
		// 이탈 중 표적이 가려지면 이탈을 마친 뒤(최대 DisengageMaxSeconds) 판단한다. 덫 반응 대상이면 바로 끝낸다.
		if (bDisengaging)
		{
			if (!Target || !Hunter->GetCombatComponent()->HasTrapShotFor(*Target)) return;
			EndDisengage();
		}
		// 추적 조준 중 잠깐 가려진 경우는 공격 컴포넌트가 0.5초 뒤 추적을 멈춘 다음 판단에서 잃는다.
		if (Hunter->GetCombatComponent()->IsTracking()) return;
		// 덫에 붙잡힌 표적은 수색하지 않고 사격할 수 있는 자리로 옮긴다. 속박이 끝나면 다음 판단부터 일반 규칙을 따른다.
		if (Target && Hunter->GetCombatComponent()->HasTrapShotFor(*Target)) { SecureTrapShotPosition(*Target); return; }
		// 다른 플레이어가 보이면 수색으로 빠지지 않고, 시야 상실 유예 뒤 재평가(UpdateTargetChoice)가 그중에서 다시 고른다.
		// 가려진 표적을 따라가는 이동(실제 위치 추적)은 마지막 목격 위치로 바꾼다.
		if (Target && !EligibleVisible.IsEmpty())
		{
			if (MoveGoalActor.Get() == Target) MoveToGoal(ThreatMemory->GetLastSeenLocation(CurrentTarget.Get()), SearchAcceptanceRadius);
			return;
		}
		bTargetLostSignal = true;
		return;
	}

	// 마지막 목격 위치로 이동 중에는 유지 중인 표적을 계속 쫓는다.
	// 이동이 실패·중단되면 더 다가가지 못한 자리에서 살피기로 넘어간다.
	// 마지막 목격 위치는 표적 캡슐 중심이므로 보스도 캡슐 중심으로 비교한다.
	// 주변 이동 수색을 시작한 뒤에는 도착 조건을 다시 보지 않는다(수색 이동이 마지막 목격 위치에서 멀어져도 시간이 흐른다).
	if (!bSearchApproachDone)
	{
		const bool bArrived = bMoveEnded || IsSameFloorNear(Hunter->GetActorLocation(),
			ThreatMemory->GetLastSeenLocation(CurrentTarget.Get()), SearchAcceptanceRadius);
		if (!bArrived) return;
		bSearchApproachDone = true;
		// 중심은 접근을 마친 발밑으로 고정한다. 접근 이동이 아직 진행 중이면 컴포넌트가 그 이동이 끝난 뒤 주변 이동을 요청한다.
		SearchSweep->BeginSearch(Hunter->GetNavAgentLocation());
	}
	// 도착 후 주변을 살피는 동안 유효 플레이어를 발견하면 그 사람과 교전한다.
	if (AActor* Found = SelectBestTarget(EligibleVisible))
	{
		RequestResumeFromSearch(*Found);
		return;
	}
	// 수색 시간은 접근을 마친 판단부터 이동·실패·재시도와 관계없이 흐른다. 새 지점을 골라도 다시 세지 않는다.
	SearchElapsed += DeltaSeconds;
	if (SearchElapsed >= SearchSeconds)
	{
		bSearchFinishedSignal = true;
		return;
	}
	// 교전 진입을 기다리는 동안에는 새 수색 이동을 시작하지 않는다.
	SearchSweep->UpdateSearch(DeltaSeconds, !IsCombatRequestValid());
}

void APDHunterAIController::UpdateReturn()
{
	// 도착하면 Arrived Home 신호를 남긴다. 마무리는 Hunter Idle 진입이 한다.
	// 이 함수는 재발견이 없을 때만 불리므로 같은 판단에서 재발견이 도착보다 먼저다.
	if (HasArrivedHome())
	{
		bArrivedHomeSignal = true;
		return;
	}
	if (!bMoveEnded) return;
	// 이동이 끝났는데 시작 위치에서 멀면(실패·중단·부분 경로 끝) 잠시 뒤 다시 요청한다. 위치를 옮기지 않는다.
	if (NextReturnMoveTime <= 0.0f)
	{
		NextReturnMoveTime = BehaviorTime + ReturnRetrySeconds;
	}
	else if (BehaviorTime >= NextReturnMoveTime)
	{
		NextReturnMoveTime = 0.0f;
		MoveToGoal(Hunter->GetHomeLocation(), HomeAcceptanceRadius);
	}
}

void APDHunterAIController::SetPatrolSpeed(const bool bEnabled)
{
	if (!Hunter.IsValid()) return;
	UCharacterMovementComponent* Movement = Hunter->GetCharacterMovement();
	const float Scale = Hunter->GetMoveSpeedScale();
	if (bEnabled && !SavedWalkSpeed.IsSet())
	{
		SavedWalkSpeed = Movement->MaxWalkSpeed / Scale;
		Movement->MaxWalkSpeed = PatrolSpeed * Scale;
	}
	else if (!bEnabled && SavedWalkSpeed.IsSet())
	{
		Movement->MaxWalkSpeed = SavedWalkSpeed.GetValue() * Scale;
		SavedWalkSpeed.Reset();
	}
}

void APDHunterAIController::UpdatePatrol()
{
	if (bPatrolMoving)
	{
		if (!bMoveEnded) return;
		// 실패·중단·부분 경로 끝은 도착이 아니다. 재시도 간격 뒤 목적지를 다시 고른다.
		WaitBeforePatrol(bMoveReachedGoal);
		return;
	}
	// 레이드 초기화 전·종료 후와 교전 진입을 기다리는 동안에는 새 이동을 시작하지 않는다.
	if (BehaviorTime < NextPatrolTime || !CanEngage() || IsCombatRequestValid()) return;
	FVector Goal;
	if (!FindPatrolGoal(Goal))
	{
		WaitBeforePatrol(false);
		return;
	}
	// 목적지와 경로를 공원 안으로 확인했으므로 부분 경로로는 가지 않는다.
	MoveToGoal(Goal, PatrolAcceptanceRadius, nullptr, false);
	// 요청이 즉시 끝났으면 진행 중 이동의 완료와 같은 규칙으로 도착과 실패를 구분한다.
	if (bMoveEnded) WaitBeforePatrol(bMoveReachedGoal);
	else bPatrolMoving = true;
}

bool APDHunterAIController::FindPatrolGoal(FVector& OutGoal) const
{
	// 경로는 현재 위치에서 시작하므로 공원 밖(공원 미지정 포함)에서는 공원 안 경로가 없다.
	const FVector Feet = Hunter->GetNavAgentLocation();
	if (!Hunter->IsInsidePark(Feet)) return false;
	constexpr int32 MaxAttempts = 8;
	for (int32 Attempt = 0; Attempt < MaxAttempts; ++Attempt)
	{
		// NavMesh가 없으면 실패한다. 결과는 NavMesh 위의 도달 가능한 지점이다.
		if (!UNavigationSystemV1::K2_GetRandomReachablePointInRadius(GetWorld(), Feet, OutGoal, PatrolRadius,
			nullptr, GetDefaultNavigationFilterClass())) return false;
		if (FVector::Dist(Feet, OutGoal) < PatrolMinDistance || !Hunter->IsInsidePark(OutGoal)) continue;
		// 공원은 볼록한 상자라 경로의 꺾임점이 모두 안이면 경로 전체가 안이다. 공원 밖으로 돌아가는 경로는 버린다.
		const UNavigationPath* Path = FindCompletePath(OutGoal);
		if (Path && Algo::AllOf(Path->PathPoints, [this](const FVector& Point) { return Hunter->IsInsidePark(Point); }))
		{
			return true;
		}
	}
	return false;
}

void APDHunterAIController::WaitBeforePatrol(const bool bAfterArrival)
{
	bPatrolMoving = false;
	NextPatrolTime = BehaviorTime + (bAfterArrival ? FMath::FRandRange(PatrolWaitMinSeconds, PatrolWaitMaxSeconds) : PatrolRetrySeconds);
}

bool APDHunterAIController::IsSameFloorNear(const FVector& Location, const FVector& Goal, const float Radius) const
{
	// 수평 거리만 보면 위아래로 겹친 산책로·계단 위층에서 도착으로 판정한다. 높이 차는 캡슐 반 높이까지 허용한다.
	return FVector::Dist2D(Location, Goal) <= Radius &&
		FMath::Abs(Location.Z - Goal.Z) <= Hunter->GetSimpleCollisionHalfHeight();
}

bool APDHunterAIController::IsEligibleTarget(const AActor* Candidate) const
{
	const APDCharacterBase* Body = Cast<APDCharacterBase>(Candidate);
	// 탈출 완료자는 관전으로 빙의가 풀리고, 접속 종료자는 몸이 사라지거나 컨트롤러를 잃는다.
	if (!IsValid(Body) || Body == GetPawn() || !Body->IsPlayerControlled()) return false;
	const UPDHealthComponent* Health = Body->GetHealthComponent();
	return !Health || Health->IsAlive();
}

AActor* APDHunterAIController::UpdateDiscovery(const TArray<AActor*>& EligibleVisible, const float DeltaSeconds,
	const bool bRequirePark)
{
	// 발견 거리·공원 조건을 만족하며 연속으로 본 시간만 센다. 조건을 한 번이라도 벗어나면 처음부터 다시 센다.
	TArray<AActor*> InRange;
	for (AActor* Actor : EligibleVisible)
	{
		if (FVector::Dist(Hunter->GetActorLocation(), Actor->GetActorLocation()) > DetectionRange) continue;
		if (bRequirePark && !Hunter->IsInsidePark(Actor->GetActorLocation())) continue;
		InRange.Add(Actor);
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
		if (Seconds >= DetectionSeconds - KINDA_SMALL_NUMBER) Discovered.Add(Actor);
	}
	return UPDAIThreatMemoryComponent::SelectNearest(*Hunter, Discovered,
		[this](AActor* Candidate) { return IsEligibleTarget(Candidate); }, false);
}

// ---------------------------------------------------------------------------
// 행동

bool APDHunterAIController::Engage(AActor* Target, const bool bStartHold)
{
	// 레이드 초기화 전에는 공통 기반이 교전 전환을 거부하므로 대기에 머문다.
	if (!Target || !Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged)) return false;
	NextReturnMoveTime = 0.0f;
	SwitchTarget(Target, bStartHold, TEXT("engage"));
	Behavior = EPDHunterBehavior::Chase;
	Hunter->PlayVoice(EPDHunterVoice::Engage);
	return true;
}

// ---------------------------------------------------------------------------
// 표적 선정

APDHunterAIController::FTargetScore APDHunterAIController::ScoreTarget(AActor& Candidate) const
{
	FTargetScore Score;
	const float Distance = FVector::Dist(Hunter->GetActorLocation(), Candidate.GetActorLocation());
	if (AttackRange > 0.0f) Score.Distance = DistanceScoreWeight * (1.0f - FMath::Min(Distance / AttackRange, 1.0f));
	if (Distance < CloseThreatRange) Score.CloseThreat = CloseThreatScoreWeight * (1.0f - Distance / CloseThreatRange);
	if (const float* AttackTime = LastAttackTimes.Find(&Candidate))
	{
		const float Age = BehaviorTime - *AttackTime;
		if (Age < RecentAttackSeconds) Score.RecentAttack = RecentAttackScoreWeight * (1.0f - Age / RecentAttackSeconds);
	}
	if (&Candidate == CurrentTarget.Get()) Score.Current = CurrentTargetScoreBonus;
	return Score;
}

AActor* APDHunterAIController::SelectBestTarget(const TArray<AActor*>& Candidates) const
{
	AActor* Best = nullptr;
	float BestScore = 0.0f;
	float BestDistanceSquared = 0.0f;
	for (AActor* Candidate : Candidates)
	{
		if (!IsEligibleTarget(Candidate)) continue;
		const float Score = ScoreTarget(*Candidate).Total();
		const float DistanceSquared = FVector::DistSquared(Hunter->GetActorLocation(), Candidate->GetActorLocation());
		bool bBetter = !Best || Score > BestScore;
		if (Best && Score == BestScore)
		{
			// 동점: 현재 표적 → 가까운 쪽 → 객체 고유 번호. 후보 배열 순서로는 결과가 바뀌지 않는다.
			if (Candidate == CurrentTarget.Get()) bBetter = true;
			else if (Best != CurrentTarget.Get())
			{
				bBetter = DistanceSquared < BestDistanceSquared
					|| (DistanceSquared == BestDistanceSquared && Candidate->GetUniqueID() < Best->GetUniqueID());
			}
		}
		if (!bBetter) continue;
		Best = Candidate;
		BestScore = Score;
		BestDistanceSquared = DistanceSquared;
	}
	return Best;
}

void APDHunterAIController::UpdateTargetChoice(const TArray<AActor*>& EligibleVisible)
{
	// 3) 유효한 덫 반응 요청은 점수와 최소 유지시간보다 먼저다. 순서·해제 판정은 공격 컴포넌트 대기열이 맡는다.
	AActor* TrapTarget = Hunter->GetCombatComponent()->GetTrapShotTarget();
	if (IsEligibleTarget(TrapTarget))
	{
		if (TrapTarget != CurrentTarget.Get()) SwitchTarget(TrapTarget, false, TEXT("trap"));
		else NoteTargetHold(TEXT("trap shot"));
		return;
	}

	// 4) 일반 점수 선정. 표적이 없을 때만 간격을 기다리지 않는다.
	AActor* Current = CurrentTarget.Get();
	if (Current && BehaviorTime < NextTargetEvaluationTime) return;
	NextTargetEvaluationTime = BehaviorTime + TargetEvaluationSeconds;
	// 만료된 공격 이력은 점수에 쓰이지 않으므로 지운다.
	for (auto It = LastAttackTimes.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid() || BehaviorTime - It->Value >= RecentAttackSeconds) It.RemoveCurrent();
	}
	AActor* Best = SelectBestTarget(EligibleVisible);
#if !NO_LOGGING
	if (UE_LOG_ACTIVE(LogPDHunterTarget, VeryVerbose))
	{
		for (AActor* Candidate : EligibleVisible)
		{
			const FTargetScore Score = ScoreTarget(*Candidate);
			UE_LOG(LogPDHunterTarget, VeryVerbose, TEXT("%s candidate %s: distance %.1f + attack %.1f + threat %.1f + current %.1f = %.1f"),
				*GetNameSafe(Hunter.Get()), *GetNameSafe(Candidate), Score.Distance, Score.RecentAttack, Score.CloseThreat,
				Score.Current, Score.Total());
		}
	}
#endif
	if (!Best || Best == Current)
	{
		NoteTargetHold(nullptr);
		return;
	}
	if (!Current)
	{
		SwitchTarget(Best, true, TEXT("no target"));
		return;
	}
	// 가려진 현재 표적은 위치를 모르므로 점수로 비교하지 않는다. 유예가 지나면 보이는 후보 중 최고 점수로 바꾼다.
	if (!EligibleVisible.Contains(Current))
	{
		if (BehaviorTime - CurrentTargetSeenTime < LostSightGraceSeconds) NoteTargetHold(TEXT("lost sight grace"));
		else SwitchTarget(Best, true, TEXT("current target hidden"));
		return;
	}
	if (IsTargetLocked())
	{
		NoteTargetHold(TEXT("min hold"));
		return;
	}
	if (ScoreTarget(*Best).Total() < ScoreTarget(*Current).Total() + TargetSwitchScoreMargin)
	{
		NoteTargetHold(TEXT("score margin"));
		return;
	}
	SwitchTarget(Best, true, TEXT("score"));
}

void APDHunterAIController::SwitchTarget(AActor* Target, const bool bStartHold, const TCHAR* Reason)
{
	// 같은 표적을 다시 고르면 유지시간·재평가·시야 시각을 새로 세지 않는다.
	if (!Target || Target == CurrentTarget.Get()) return;
#if !NO_LOGGING
	if (UE_LOG_ACTIVE(LogPDHunterTarget, Verbose))
	{
		AActor* Previous = CurrentTarget.Get();
		UE_LOG(LogPDHunterTarget, Verbose, TEXT("%s target %s (%.1f) -> %s (%.1f): %s"), *GetNameSafe(Hunter.Get()),
			*GetNameSafe(Previous), Previous ? ScoreTarget(*Previous).Total() : 0.0f, *GetNameSafe(Target),
			ScoreTarget(*Target).Total(), Reason);
	}
#endif
	CurrentTarget = Target;
	TargetHoldEndTime = bStartHold ? BehaviorTime + MinTargetHoldSeconds : 0.0f;
	NextTargetEvaluationTime = BehaviorTime + TargetEvaluationSeconds;
	CurrentTargetSeenTime = BehaviorTime;
	LastTargetHoldReason = nullptr;
	SearchElapsed = 0.0f;
	// 고른 순간의 위치를 기억한다. 피격·덫으로 고른 표적이 보이지 않으면 이 위치부터 수색한다.
	ThreatMemory->RememberSighting(*Target);
}

void APDHunterAIController::NoteTargetHold(const TCHAR* Reason)
{
	if (Reason == LastTargetHoldReason) return;
	LastTargetHoldReason = Reason;
	if (Reason) UE_LOG(LogPDHunterTarget, Verbose, TEXT("%s keeps target %s: %s"), *GetNameSafe(Hunter.Get()),
		*GetNameSafe(CurrentTarget.Get()), Reason);
}

void APDHunterAIController::ApproachTarget(AActor& Target)
{
	// 투척 동작 중에는 덫 목적지를 바라보고 서 있는다. 추격 이동은 투척이 끝난 뒤 다시 요청한다.
	if (Hunter->GetTrapComponent()->IsThrowing()) return;
	const auto* Combat = Hunter->GetCombatComponent();
	SetFocalPoint((Combat->GetPhase() == EPDHunterAttackPhase::Idle
		|| Combat->GetPhase() == EPDHunterAttackPhase::Recovery)
		? PDAIAim::GetPoint(Target, NAME_None) : Combat->GetAimPoint());
	if (FVector::Dist(Hunter->GetActorLocation(), Target.GetActorLocation()) <= AttackRange)
	{
		if (RecoveryMoveRequestID.IsValid() && RecoveryMoveRequestID == ActiveMoveRequestID
			&& (Combat->GetPhase() == EPDHunterAttackPhase::Recovery || Combat->IsTracking())) return;
		// 샷건 사격 중 원형 횡이동은 UpdateShotgunStrafe가 관리한다.
		if (StrafeMoveRequestID.IsValid() && StrafeMoveRequestID == ActiveMoveRequestID
			&& Combat->GetPhase() == EPDHunterAttackPhase::Shotgun) return;

		// 사격 거리 안에서는 멈추고 표적을 주시한다. 수색 이동 중에 다시 발견한 경우도 멈춘다.
		if (GetMoveStatus() != EPathFollowingStatus::Idle) StopMovement();
		MoveGoalActor.Reset();
		NextChaseMoveTime = 0.0f;
		return;
	}
	// 같은 표적을 향한 이동이 진행 중이면 다시 요청하지 않는다. 경로는 공원 밖까지 이어진다.
	if (MoveGoalActor.Get() == &Target)
	{
		if (!bMoveEnded) return;
		// 경로가 없거나 이동이 중단됐거나 부분 경로 끝에서 멈췄는데 여전히 사거리 밖이면 잠시 기다린다.
		// 완전한 경로로 도착한 뒤 표적이 다시 멀어진 경우만 바로 다시 쫓는다.
		if (!bMoveReachedGoal)
		{
			if (NextChaseMoveTime <= 0.0f) NextChaseMoveTime = BehaviorTime + ChaseRetrySeconds;
			if (BehaviorTime < NextChaseMoveTime) return;
		}
	}
	NextChaseMoveTime = 0.0f;
	MoveToGoal(Target.GetActorLocation(), AttackRange * 0.8f, &Target);
}

const UNavigationPath* APDHunterAIController::FindCompletePath(const FVector& Goal) const
{
	// 이동 요청과 같은 필터로 현재 발 위치에서 완전한 경로가 있을 때만 돌려준다. 부분 경로는 도달로 보지 않는다.
	const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Hunter->GetNavAgentLocation(),
		Goal, Hunter.Get(), GetDefaultNavigationFilterClass());
	return Path && Path->IsValid() && !Path->IsPartial() ? Path : nullptr;
}

void APDHunterAIController::SecureTrapShotPosition(AActor& Target)
{
	// 투척 동작 중에는 추격·사격 위치 이동 모두 요청하지 않는다. 투척이 끝난 뒤 다음 판단에서 이어서 한다.
	if (Hunter->GetTrapComponent()->IsThrowing()) return;
	// 사거리 밖이면 기존 추격으로 거리를 좁힌다. 사선 확보는 사거리 안에서 한다.
	if (FVector::DistSquared(Hunter->GetActorLocation(), Target.GetActorLocation()) > FMath::Square(AttackRange))
	{
		ApproachTarget(Target);
		return;
	}
	SetFocalPoint(PDAIAim::GetPoint(Target, TEXT("head")));
	// 이미 사격 위치로 가는 중이면 유지한다. 표적을 향한 추격 이동은 사격 위치 확보로 보지 않는다.
	if (!bMoveEnded && !MoveGoalActor.IsValid()) return;
	if (BehaviorTime < NextChaseMoveTime) return;
	NextChaseMoveTime = BehaviorTime + ChaseRetrySeconds;
	FVector Goal;
	if (FindFiringPosition(Target, Goal)) MoveToGoal(Goal, 50.0f, nullptr, false);
	else StopMovement();
}

bool APDHunterAIController::FindFiringPosition(const AActor& Target, FVector& OutGoal) const
{
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Nav) return false;
	const FVector Feet = Hunter->GetNavAgentLocation();
	const FVector Toward = (Target.GetActorLocation() - Feet).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Toward);
	const float EyeHeight = Hunter->GetSimpleCollisionHalfHeight() + Hunter->BaseEyeHeight;
	// 고정 순서로 본다. 옆으로 3m·6m 비켜선 자리, 다음으로 표적 쪽으로 다가선 자리. 조건을 모두 만족한 첫 자리를 쓴다.
	const FVector Offsets[] = {Side * 300.0f, Side * -300.0f, Side * 600.0f, Side * -600.0f,
		Toward * 300.0f + Side * 300.0f, Toward * 300.0f - Side * 300.0f, Toward * 600.0f};
	for (const FVector& Offset : Offsets)
	{
		FNavLocation Goal;
		if (!Nav->ProjectPointToNavigation(Feet + Offset, Goal, FVector(100.0f, 100.0f, 200.0f))) continue;
		if (FVector::DistSquared(Goal.Location, Target.GetActorLocation()) > FMath::Square(AttackRange)) continue;
		// 사선 검사를 먼저 하고, 통과한 자리만 실제로 갈 수 있는지(완전한 경로) 확인한다.
		if (!HasFiringLine(Goal.Location + FVector::UpVector * EyeHeight, Target) || !FindCompletePath(Goal.Location)) continue;
		OutGoal = Goal.Location;
		return true;
	}
	return false;
}

bool APDHunterAIController::HasFiringLine(const FVector& Eye, const AActor& Target) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDHunterFiringLine), true, Hunter.Get());
	TArray<AActor*> Attached;
	Hunter->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, PDAIAim::GetPoint(Target, TEXT("head")), PDCollisionChannel::Weapon, Params))
		return true;
	const AActor* HitActor = Hit.GetActor();
	return HitActor == &Target || (HitActor && HitActor->IsOwnedBy(&Target));
}

void APDHunterAIController::UpdateRecoveryReposition()
{
	const auto* Combat = Hunter->GetCombatComponent();
	AActor* Target = CurrentTarget.Get();
	// 첫 추적 조준은 기존대로 한다. 실제 발사로 시작한 후딜부터 다음 고정 직전까지 이동한다.
	const bool bMovePhase = Combat->GetPhase() == EPDHunterAttackPhase::Recovery
		|| (bSniperRepositionActive && Combat->IsTracking());
	if (bCharging || !bMovePhase || GetStepBehavior() != EPDHunterBehavior::Chase || !bTargetVisible || !Target
		|| Hunter->GetTrapComponent()->IsThrowing() || Combat->HasTrapShotFor(*Target)
		|| Hunter->GetInventoryComponent()->GetSelectedEquipmentSlot() != Combat->SniperSlot
		|| FVector::DistSquared(Hunter->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(AttackRange))
	{
		if (RecoveryMoveRequestID.IsValid() && RecoveryMoveRequestID == ActiveMoveRequestID) StopMovement();
		RecoveryMoveRequestID = FAIRequestID::InvalidRequest;
		bSniperRepositionActive = false;
		NextRepositionTime = 0.0f;
		return;
	}
	bSniperRepositionActive = true;
	if (RecoveryMoveRequestID.IsValid() && RecoveryMoveRequestID == ActiveMoveRequestID && !bMoveEnded) return;
	if (BehaviorTime < NextRepositionTime) return;
	NextRepositionTime = BehaviorTime + ChaseRetrySeconds;

	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Nav) return;

	const FVector Feet = Hunter->GetNavAgentLocation();
	const FVector Toward = (Target->GetActorLocation() - Feet).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Toward);
	const float Distance = FVector::Dist2D(Feet, Target->GetActorLocation());
	const float HoldDistance = FMath::Max(PreferredSniperDistance, Combat->ShotgunRange + 200.0f);
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		// 멀면 사선으로 접근하고, 교전 거리 안에서는 측면으로 옮긴다. 매번 좌우를 번갈아 강제하지 않는다.
		const float Step = FMath::FRandRange(RepositionStepMin, FMath::Max(RepositionStepMin, RepositionStepMax));
		const float Angle = FMath::DegreesToRadians(FMath::FRandRange(RepositionAngleMin, FMath::Max(RepositionAngleMin, RepositionAngleMax)));
		const float Forward = FMath::Min(Step * FMath::Cos(Angle), FMath::Max(0.0f, Distance - HoldDistance));
		const FVector Candidate = Feet + Toward * Forward
			+ Side * (Step * FMath::Sin(Angle) * (FMath::RandBool() ? 1.0f : -1.0f));
		FNavLocation Goal;
		if (!Nav->ProjectPointToNavigation(Candidate, Goal, FVector(100, 100, 200))) continue;
		if (FVector::DistSquared2D(Feet, Goal.Location) < FMath::Square(150.0f)) continue;
		const FVector GoalCenter = Hunter->GetActorLocation() + Goal.Location - Feet;
		if (FVector::DistSquared(GoalCenter, Target->GetActorLocation()) > FMath::Square(AttackRange)) continue;
		if (FVector::DistSquared2D(Goal.Location, Target->GetActorLocation())
			< FMath::Square(FMath::Min(Distance, Combat->ShotgunRange + 200.0f))) continue;
		if (!HasFiringLine(GoalCenter + FVector::UpVector * Hunter->BaseEyeHeight, *Target)
			|| !FindCompletePath(Goal.Location)) continue;

		MoveToGoal(Goal.Location, 25.0f, nullptr, false);
		if (ActiveMoveRequestID.IsValid())
		{
			RecoveryMoveRequestID = ActiveMoveRequestID;
			return;
		}
	}
}

void APDHunterAIController::UpdateDisengage()
{
	AActor* Target = CurrentTarget.Get();
	if (bDisengaging)
	{
		// 도착·실패·다른 이동으로 교체(이동 요청이 바뀜), 시간 초과, 교전 이탈이면 끝낸다.
		if (GetStepBehavior() != EPDHunterBehavior::Chase || !Target || BehaviorTime >= DisengageEndTime
			|| !DisengageMoveRequestID.IsValid() || DisengageMoveRequestID != ActiveMoveRequestID) EndDisengage();
		return;
	}
	if (!Hunter->GetCombatComponent()->ConsumeShotgunBurstEnded()) return;
	if (GetStepBehavior() == EPDHunterBehavior::Chase && Target) BeginDisengage(*Target);
}

bool APDHunterAIController::BeginDisengage(const AActor& Target)
{
	FVector Goal;
	// 갈 자리가 없으면(막다른 곳) 이탈하지 않는다. 샷건 재교전 금지는 그대로라 그 자리에서 스나이퍼로 싸운다.
	if (!FindDisengageGoal(Target, Goal)) return false;
	EndCharge();
	MoveToGoal(Goal, 100.0f, nullptr, false);
	if (!ActiveMoveRequestID.IsValid()) return false;
	bDisengaging = true;
	DisengageMoveRequestID = ActiveMoveRequestID;
	DisengageEndTime = BehaviorTime + DisengageMaxSeconds;
	// 후딜 재배치 이동으로 보지 않는다(재배치 정리가 이 이동을 멈추지 않게).
	RecoveryMoveRequestID = FAIRequestID::InvalidRequest;
	SetDisengageSpeed(true);
	SetFocalPoint(PDAIAim::GetPoint(Target, NAME_None));
	// 이탈을 시작하는 자리에 덫을 남긴다(쫓아오는 플레이어용). 놓지 못해도 이탈은 그대로다.
	Hunter->GetTrapComponent()->DropTrapAtFeet();
	return true;
}

void APDHunterAIController::EndDisengage()
{
	if (!bDisengaging) return;
	bDisengaging = false;
	SetDisengageSpeed(false);
	// 시간 초과·상태 전환으로 끝나면 남은 이탈 이동을 멈춘다. 다음 판단부터 기존 추격·사격 규칙을 따른다.
	if (DisengageMoveRequestID.IsValid() && DisengageMoveRequestID == ActiveMoveRequestID) StopMovement();
	DisengageMoveRequestID = FAIRequestID::InvalidRequest;
}

void APDHunterAIController::UpdateCharge()
{
	// 신호는 판단마다 비운다(돌진하지 못한 발사의 신호가 나중에 돌진을 시작하지 않게).
	const bool bShotFired = Hunter->GetCombatComponent()->ConsumeSniperShotFired();
	if (bCharging)
	{
		// 도착·실패·다른 이동으로 교체(이동 요청이 바뀜)돼도 끝낸다.
		if (ShouldEndCharge() || !ChargeMoveRequestID.IsValid() || ChargeMoveRequestID != ActiveMoveRequestID) EndCharge();
		return;
	}
	AActor* Target = CurrentTarget.Get();
	if (bShotFired && Target && CanCharge(*Target)) BeginCharge(*Target);
}

bool APDHunterAIController::CanCharge(const AActor& Target) const
{
	const auto* Combat = Hunter->GetCombatComponent();
	if (GetStepBehavior() != EPDHunterBehavior::Chase || bDisengaging || !bTargetVisible || &Target != CurrentTarget.Get()
		|| Combat->GetTrapShotTarget() || Hunter->GetTrapComponent()->IsThrowing()) return false;
	const float DistanceSquared = FVector::DistSquared(Hunter->GetActorLocation(), Target.GetActorLocation());
	return DistanceSquared <= FMath::Square(ChargeMaxDistance) && DistanceSquared > FMath::Square(Combat->ShotgunEquipRange);
}

bool APDHunterAIController::BeginCharge(AActor& Target)
{
	// 표적까지 완전한 경로가 없으면(막힌 곳·다른 층) 돌진하지 않고 기존 후딜 재배치를 한다.
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	FNavLocation Goal;
	if (!Nav || !Nav->ProjectPointToNavigation(Target.GetActorLocation(), Goal, FVector(100.0f, 100.0f, 250.0f))
		|| !FindCompletePath(Goal.Location)) return false;
	MoveToGoal(Goal.Location, 100.0f, &Target, false);
	if (!ActiveMoveRequestID.IsValid()) return false;
	bCharging = true;
	ChargeTarget = &Target;
	ChargeMoveRequestID = ActiveMoveRequestID;
	ChargeEndTime = BehaviorTime + ChargeMaxSeconds;
	// 후딜 재배치 이동으로 보지 않는다(재배치 정리가 이 이동을 멈추지 않게).
	RecoveryMoveRequestID = FAIRequestID::InvalidRequest;
	bSniperRepositionActive = false;
	SetChargeSpeed(true);
	SetFocalPoint(PDAIAim::GetPoint(Target, NAME_None));
	Hunter->PlayVoice(EPDHunterVoice::Charge);
	return true;
}

bool APDHunterAIController::ShouldEndCharge() const
{
	const AActor* Target = ChargeTarget.Get();
	const auto* Combat = Hunter->GetCombatComponent();
	// 교전 이탈, 표적 바뀜·놓침, 시간 초과, 덫 반응(헤드샷이 먼저), 다음 저격 고정, 투척, 샷건 꺼내는 거리 도달.
	return GetStepBehavior() != EPDHunterBehavior::Chase || !Target || Target != CurrentTarget.Get() || !bTargetVisible
		|| BehaviorTime >= ChargeEndTime || Combat->GetTrapShotTarget() || Combat->GetPhase() == EPDHunterAttackPhase::Locked
		|| Hunter->GetTrapComponent()->IsThrowing()
		|| FVector::DistSquared(Hunter->GetActorLocation(), Target->GetActorLocation()) <= FMath::Square(Combat->ShotgunEquipRange);
}

void APDHunterAIController::EndCharge()
{
	if (!bCharging) return;
	bCharging = false;
	SetChargeSpeed(false);
	ChargeTarget.Reset();
	// 남은 돌진 이동을 멈춘다. 다음 판단부터 기존 추격·사격 규칙(8m 안이면 샷건)을 따른다.
	if (ChargeMoveRequestID.IsValid() && ChargeMoveRequestID == ActiveMoveRequestID) StopMovement();
	ChargeMoveRequestID = FAIRequestID::InvalidRequest;
}

void APDHunterAIController::SetChargeSpeed(const bool bEnabled)
{
	if (!Hunter.IsValid() || bEnabled == bChargeSpeedApplied) return;
	UCharacterMovementComponent* Movement = Hunter->GetCharacterMovement();
	const float Multiplier = FMath::Max(0.1f, ChargeSpeedMultiplier);
	Movement->MaxWalkSpeed = bEnabled ? Movement->MaxWalkSpeed * Multiplier : Movement->MaxWalkSpeed / Multiplier;
	bChargeSpeedApplied = bEnabled;
}

void APDHunterAIController::UpdateShotgunStrafe()
{
	const auto* Combat = Hunter->GetCombatComponent();
	AActor* Target = CurrentTarget.Get();
	const bool bActive = Combat->GetPhase() == EPDHunterAttackPhase::Shotgun && GetStepBehavior() == EPDHunterBehavior::Chase
		&& bTargetVisible && Target && !bDisengaging && !bCharging && !Combat->GetTrapShotTarget()
		&& !Hunter->GetTrapComponent()->IsThrowing();
	if (!bActive) { EndShotgunStrafe(); return; }
	// 방향은 StrafeTurnSeconds마다 좌우를 무작위로 다시 고른다. 방향이 그대로면 걷던 걸음을 마친다.
	const bool bMoving = StrafeMoveRequestID.IsValid() && StrafeMoveRequestID == ActiveMoveRequestID && !bMoveEnded;
	if (BehaviorTime >= NextStrafeTurnTime)
	{
		const float Previous = StrafeDirection;
		StrafeDirection = FMath::RandBool() ? 1.0f : -1.0f;
		NextStrafeTurnTime = BehaviorTime + StrafeTurnSeconds;
		if (bMoving && StrafeDirection == Previous) return;
	}
	else if (bMoving) return;
	// 갈 자리가 없을 때 판단마다 경로를 찾지 않는다.
	if (BehaviorTime < NextStrafeMoveTime) return;
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Nav) return;
	const FVector Feet = Hunter->GetNavAgentLocation();
	// 고른 방향이 막혔으면 반대 방향으로 돈다.
	for (const float Sign : {StrafeDirection, -StrafeDirection})
	{
		FNavLocation Goal;
		if (!Nav->ProjectPointToNavigation(GetStrafePoint(Feet, Target->GetActorLocation(), Sign), Goal, FVector(100.0f, 100.0f, 250.0f))) continue;
		if (FVector::DistSquared2D(Feet, Goal.Location) < FMath::Square(100.0f) || !FindCompletePath(Goal.Location)) continue;
		MoveToGoal(Goal.Location, 50.0f, nullptr, false);
		if (!ActiveMoveRequestID.IsValid()) continue;
		StrafeMoveRequestID = ActiveMoveRequestID;
		StrafeDirection = Sign;
		return;
	}
	NextStrafeMoveTime = BehaviorTime + 0.5f;
}

FVector APDHunterAIController::GetStrafePoint(const FVector& Feet, const FVector& Center, const float Sign) const
{
	FVector FromTarget(Feet.X - Center.X, Feet.Y - Center.Y, 0.0f);
	const float Distance = FromTarget.Size();
	FromTarget = Distance > KINDA_SMALL_NUMBER ? FromTarget / Distance : -Hunter->GetActorForwardVector().GetSafeNormal2D();
	// 지금 거리를 원 반경 범위로 맞춘다(멀면 안쪽으로, 가까우면 바깥으로 비스듬히 돈다).
	const float MinRadius = FMath::Max(100.0f, StrafeMinRadius);
	const float Radius = FMath::Clamp(Distance, MinRadius, FMath::Max(MinRadius, StrafeMaxRadius));
	const float AngleDegrees = FMath::RadiansToDegrees(StrafeStepDistance / Radius) * (Sign >= 0.0f ? 1.0f : -1.0f);
	const FVector Point = FVector(Center.X, Center.Y, 0.0f) + FromTarget.RotateAngleAxis(AngleDegrees, FVector::UpVector) * Radius;
	return FVector(Point.X, Point.Y, Feet.Z);
}

void APDHunterAIController::EndShotgunStrafe()
{
	if (StrafeMoveRequestID.IsValid() && StrafeMoveRequestID == ActiveMoveRequestID) StopMovement();
	StrafeMoveRequestID = FAIRequestID::InvalidRequest;
	NextStrafeTurnTime = 0.0f;
	NextStrafeMoveTime = 0.0f;
}

bool APDHunterAIController::FindDisengageGoal(const AActor& Target, FVector& OutGoal) const
{
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Nav) return false;
	const FVector Feet = Hunter->GetNavAgentLocation();
	const FVector TargetLocation = Target.GetActorLocation();
	FVector Away = (Feet - TargetLocation).GetSafeNormal2D();
	if (Away.IsNearlyZero()) Away = -Hunter->GetActorForwardVector().GetSafeNormal2D();
	// 도착 자리는 샷건 사거리 밖이어야 한다.
	const float MinTargetDistance = Hunter->GetCombatComponent()->ShotgunRange + 200.0f;
	// 대상 반대쪽부터 좌우로 벌려 본다.
	for (const float Yaw : {0.0f, 30.0f, -30.0f, 60.0f, -60.0f, 90.0f, -90.0f})
	{
		const FVector Candidate = TargetLocation + Away.RotateAngleAxis(Yaw, FVector::UpVector) * PreferredSniperDistance;
		FNavLocation Goal;
		if (!Nav->ProjectPointToNavigation(Candidate, Goal, FVector(200.0f, 200.0f, 500.0f))) continue;
		if (FVector::DistSquared2D(Goal.Location, TargetLocation) < FMath::Square(MinTargetDistance)) continue;
		if (FVector::DistSquared2D(Goal.Location, Feet) < FMath::Square(300.0f)) continue;
		if (!FindCompletePath(Goal.Location)) continue;
		OutGoal = Goal.Location;
		return true;
	}
	return false;
}

void APDHunterAIController::SetDisengageSpeed(const bool bEnabled)
{
	if (!Hunter.IsValid() || bEnabled == bDisengageSpeedApplied) return;
	UCharacterMovementComponent* Movement = Hunter->GetCharacterMovement();
	const float Multiplier = FMath::Max(0.1f, DisengageSpeedMultiplier);
	Movement->MaxWalkSpeed = bEnabled ? Movement->MaxWalkSpeed * Multiplier : Movement->MaxWalkSpeed / Multiplier;
	bDisengageSpeedApplied = bEnabled;
}

void APDHunterAIController::BeginSearch()
{
	// 주변 이동은 마지막 목격 위치 접근을 마친 판단에서 시작한다.
	SearchSweep->EndSearch();
	bSearchApproachDone = false;
	Behavior = EPDHunterBehavior::Search;
	bTargetVisible = false;
	SearchElapsed = 0.0f;
	ClearFocus(EAIFocusPriority::Gameplay);
	MoveToGoal(ThreatMemory->GetLastSeenLocation(CurrentTarget.Get()), SearchAcceptanceRadius);
}

void APDHunterAIController::BeginReturn()
{
	ClearTarget();
	ThreatMemory->ForgetAll();
	SetAllAroundSight(false);
	Behavior = EPDHunterBehavior::Return;
	NextReturnMoveTime = 0.0f;
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Returning);
	MoveToGoal(Hunter->GetHomeLocation(), HomeAcceptanceRadius);
}

void APDHunterAIController::FinishReturn()
{
	StopMovement();
	MoveGoalActor.Reset();
	Hunter->SetActorRotation(Hunter->GetHomeRotation());
	SetControlRotation(Hunter->GetHomeRotation());
	// 체력은 유지하고 이번 전투의 피해 참여만 정리한다. 이후 단계의 덫·속박·공격 정리도 이 경로를 쓴다.
	Hunter->ResetEncounterAtHome();
	// 귀환 완료로 이번 전투가 끝났다. 귀환을 시작할 때는 남겨 두어 귀환 중 재교전이 이어서 쓴다(5초 뒤 만료).
	LastAttackTimes.Reset();
	SightSeconds.Reset();
	Behavior = EPDHunterBehavior::Idle;
}

void APDHunterAIController::MoveToGoal(const FVector& Goal, const float AcceptanceRadius, AActor* GoalActor,
	const bool bAllowPartialPath)
{
	MoveGoalActor = GoalActor;
	// 새 요청이 이전 요청을 중단시키며 보내는 완료 알림이 새 요청의 상태를 덮지 않게 먼저 비운다.
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	bMoveEnded = false;
	bMoveReachedGoal = false;
	const EPathFollowingRequestResult::Type Result = GoalActor
		? MoveToActor(GoalActor, AcceptanceRadius)
		: MoveToLocation(Goal, AcceptanceRadius, false, true, false, true,
			TSubclassOf<UNavigationQueryFilter>(), bAllowPartialPath);
	if (Result == EPathFollowingRequestResult::RequestSuccessful)
	{
		ActiveMoveRequestID = GetCurrentMoveRequestID();
		return;
	}
	// 경로를 만들 수 없거나 이미 도착했으면 요청 즉시 끝난 것으로 본다.
	bMoveEnded = true;
	bMoveReachedGoal = Result == EPathFollowingRequestResult::AlreadyAtGoal;
}

void APDHunterAIController::OnMoveCompleted(const FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	// 새 요청으로 교체된 이전 이동의 종료는 무시한다.
	if (!RequestID.IsEquivalent(ActiveMoveRequestID)) return;
	// 현재 요청은 도착·실패·중단(경로 차단, 외부 정지 등) 모두 끝난 것으로 기록해 다음 판단이 기다리지 않게 한다.
	ActiveMoveRequestID = FAIRequestID::InvalidRequest;
	bMoveEnded = true;
	// 경로 추종 컴포넌트가 완료 알림 직전에 최종 경로로 기록한 도착 여부다(성공이면서 부분 경로가 아님).
	// 움직이는 표적을 따라 경로를 다시 계산했어도 끝난 시점의 경로를 기준으로 한다.
	const UPathFollowingComponent* PathFollowing = GetPathFollowingComponent();
	bMoveReachedGoal = Result.IsSuccess() && PathFollowing && PathFollowing->DidMoveReachGoal();
}

void APDHunterAIController::ClearTarget()
{
	bSniperRepositionActive = false;
	NextRepositionTime = 0.0f;
	if (Hunter.IsValid()) Hunter->GetCombatComponent()->StopAttack();
	CurrentTarget.Reset();
	bTargetVisible = false;
	TargetHoldEndTime = 0.0f;
	NextTargetEvaluationTime = 0.0f;
	CurrentTargetSeenTime = 0.0f;
	LastTargetHoldReason = nullptr;
	ClearFocus(EAIFocusPriority::Gameplay);
}

// ---------------------------------------------------------------------------
// 피격·종료

void APDHunterAIController::HandleDamaged(const FPDDamageEvent& Event)
{
	if (!HasAuthority() || !Hunter.IsValid() || Event.Damage <= 0.0f || Event.NewHealth <= 0.0f) return;
	const APlayerState* InstigatorState = Cast<APlayerState>(Event.Instigator);
	AActor* Attacker = InstigatorState ? InstigatorState->GetPawn() : Event.Instigator;
	if (!IsEligibleTarget(Attacker) && Event.EffectCauser) Attacker = Event.EffectCauser->GetOwner();
	if (!IsEligibleTarget(Attacker)) return;
	// 최근 공격 시각만 남긴다(피해량·횟수 누적 없음). 같은 판단 사이의 여러 펠릿·피해 이벤트는 같은 값으로 덮어쓴다.
	// 교전·고정 사격·전환 보류 중에도 기록하고, 점수는 보이는 후보에만 쓰므로 가려진 공격자의 위치를 주지 않는다.
	LastAttackTimes.Add(Attacker, BehaviorTime);
	// 이미 싸우는 중일 때만 피격 대사를 낸다. 대기·귀환 중 첫 피격은 교전 시작 대사가 대신한다.
	if (Behavior == EPDHunterBehavior::Chase || Behavior == EPDHunterBehavior::Search) Hunter->PlayVoice(EPDHunterVoice::Hit);
	// 보이지 않는 곳에서 맞으면 잠깐 전방위로 본다. 이미 보고 있는 공격자면 넓히지 않는다.
	TArray<AActor*> Spotted;
	ThreatMemory->GetSpottedActors(Spotted);
	if (HitAllAroundSightSeconds > 0.0f && !Spotted.Contains(Attacker))
	{
		AllAroundAttacker = Attacker;
		AllAroundSightEndTime = BehaviorTime + HitAllAroundSightSeconds;
		SetAllAroundSight(true);
	}

	// 대기·귀환 중 유효 피격은 공격자와 교전을 시작한다. 보이지 않으면 피격 순간 위치부터 수색한다.
	// 교전 요청만 남기고, 다음 StateTree 갱신의 Combat Requested 전환이 교전 상태로 보낸다.
	if (Behavior == EPDHunterBehavior::Idle || Behavior == EPDHunterBehavior::Return)
	{
		RequestEngage(Attacker, false);
	}
	else if (!CurrentTarget.IsValid() && Behavior == EPDHunterBehavior::Search)
	{
		RequestCombat(Attacker, false, ECombatRequestSource::Damage);
	}
	else if (Behavior == EPDHunterBehavior::Search)
	{
		// 표적을 찾는 중에 맞으면(같은 표적이든 다른 플레이어든) 공격자가 있던 곳을 수색한다.
		RedirectSearchToAttacker(*Attacker);
	}
}

void APDHunterAIController::RedirectSearchToAttacker(AActor& Attacker)
{
	// 같은 표적이 기존 수색 위치 근처에서 쐈으면 다시 잡지 않는다(펠릿·연사마다 수색을 처음부터 하지 않게).
	if (&Attacker == CurrentTarget.Get() && FVector::DistSquared(ThreatMemory->GetLastSeenLocation(&Attacker),
		Attacker.GetActorLocation()) <= FMath::Square(HitSearchRedirectDistance)) return;
	// 표적을 잃은 상태라 유지시간 없이 바꾼다. 같은 표적이면 위치만 피격 순간 위치로 새로 기억한다.
	if (&Attacker == CurrentTarget.Get()) ThreatMemory->RememberSighting(Attacker);
	else SwitchTarget(&Attacker, false, TEXT("hit while searching"));
	// 새 위치로 수색을 다시 시작한다(수색 시간도 다시 센다).
	BeginSearch();
}

void APDHunterAIController::UpdateAllAroundSight(const TArray<AActor*>& VisibleActors)
{
	if (!bAllAroundSight) return;
	// 공격자를 발견했거나 시간이 지나면 원래 시야각으로 돌린다.
	if (BehaviorTime >= AllAroundSightEndTime || !AllAroundAttacker.IsValid() || VisibleActors.Contains(AllAroundAttacker.Get()))
		SetAllAroundSight(false);
}

void APDHunterAIController::SetAllAroundSight(const bool bEnabled)
{
	UAISenseConfig_Sight* Sight = Perception
		? Cast<UAISenseConfig_Sight>(Perception->GetSenseConfig(UAISense::GetSenseID<UAISense_Sight>())) : nullptr;
	if (!Sight || bEnabled == bAllAroundSight)
	{
		if (!bEnabled) { bAllAroundSight = false; AllAroundAttacker.Reset(); }
		return;
	}
	if (bEnabled) SavedPeripheralVisionAngle = Sight->PeripheralVisionAngleDegrees;
	Sight->PeripheralVisionAngleDegrees = bEnabled ? 180.0f : SavedPeripheralVisionAngle;
	Perception->ConfigureSense(*Sight);
	bAllAroundSight = bEnabled;
	if (!bEnabled) AllAroundAttacker.Reset();
}

void APDHunterAIController::HandleBossDied(APDBossCharacterBase* DeadBoss)
{
	// 최종 보스 처치가 엔딩 영상으로 바로 이어지면 영상이 사망 연출을 대신하므로 말하지 않는다.
	if (Hunter.IsValid() && !Hunter->ShouldSkipDeathPresentation()) Hunter->PlayVoice(EPDHunterVoice::Death);
	StopBehavior();
}

void APDHunterAIController::StopBehavior()
{
	if (Behavior == EPDHunterBehavior::Stopped) return;
	SearchSweep->EndSearch();
	EndDisengage();
	EndCharge();
	EndShotgunStrafe();
	SetAllAroundSight(false);
	SetPatrolSpeed(false);
	Behavior = EPDHunterBehavior::Stopped;
	StateTreeAI->StopLogic(TEXT("Hunter stopped"));
	if (Hunter.IsValid())
	{
		Hunter->OnBossDied.RemoveDynamic(this, &ThisClass::HandleBossDied);
		if (const UPDAbilitySystemComponent* ASC = Hunter->GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
			{
				HealthSet->OnDamaged.Remove(DamagedHandle);
			}
		}
	}
	DamagedHandle.Reset();
	ClearTransitionSignals();
	ClearTarget();
	MoveGoalActor.Reset();
	StopMovement();
	SightSeconds.Reset();
	LastAttackTimes.Reset();
}
