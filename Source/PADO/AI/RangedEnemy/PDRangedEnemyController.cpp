#include "PDRangedEnemyController.h"
#include "AI/PDAIAim.h"
#include "PDRangedEnemy.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense.h"
#include "Perception/AISense_Hearing.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

APDRangedEnemyController::APDRangedEnemyController()
{
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	TargetSensing = CreateDefaultSubobject<UPDAITargetSensingComponent>(TEXT("TargetSensing"));
	SearchSweep = CreateDefaultSubobject<UPDAISearchSweepComponent>(TEXT("SearchSweep"));
	Cover = CreateDefaultSubobject<UPDRangedCoverComponent>(TEXT("Cover"));
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &APDRangedEnemyController::OnTargetPerceptionUpdated);
	// 웅크림 캡슐(반높이 40)에 맞춘 대표 위치. 무릎은 앞으로 접혀 몸통 가까이 올라오고 좌우로 벌어진다.
	CrouchingCoverProbes.ElbowHeightRatio = 0.55f;
	CrouchingCoverProbes.KneeHeightRatio = 0.45f;
	CrouchingCoverProbes.KneeHalfWidthCm = 25.0f;
}

void APDRangedEnemyController::SetShotSpread(const float HalfAngleDegrees)
{
	SetShotSpread(HalfAngleDegrees, GetPawn() && CurrentTarget ? PDAIAim::SelectBone(*GetPawn(), *CurrentTarget) : NAME_None);
}

void APDRangedEnemyController::SetShotSpread(const float HalfAngleDegrees, const FName AimBone)
{
	WarningShotTarget.Reset();
	ShotAimTarget = CurrentTarget;
	ShotAimBone = AimBone;
	ShotSpreadHalfAngle = FMath::Clamp(HalfAngleDegrees, 0.0f, 45.0f);
}

void APDRangedEnemyController::SetWarningShotAim(AActor* Target, const float MissAngleDegrees, const float ClearanceCm)
{
	ShotAimTarget.Reset();
	ShotSpreadHalfAngle = 0.0f;
	WarningShotTarget = Target;
	WarningShotMissAngle = FMath::Clamp(MissAngleDegrees, 0.0f, 89.0f);
	WarningShotClearance = FMath::Max(0.0f, ClearanceCm);
}

void APDRangedEnemyController::ClearShotAim()
{
	ShotAimTarget.Reset();
	ShotSpreadHalfAngle = 0.0f;
	WarningShotTarget.Reset();
}

void APDRangedEnemyController::GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	Super::GetPlayerViewPoint(OutLocation, OutRotation);
	if (const AActor* Target = WarningShotTarget.Get())
	{
		// 머리 꼭대기 위로, 거리에 비례한 각도 여유(무기 퍼짐 포함)와 총구 높이 차이만큼 띄운 점을 겨눈다.
		float Radius = 0.0f;
		float HalfHeight = 0.0f;
		Target->GetSimpleCollisionCylinder(Radius, HalfHeight);
		const FVector Center = Target->GetActorLocation();
		const float Distance = FVector::Dist(OutLocation, Center);
		const float Lift = HalfHeight + Radius + WarningShotClearance +
			Distance * FMath::Tan(FMath::DegreesToRadians(WarningShotMissAngle));
		OutRotation = (Center + FVector::UpVector * Lift - OutLocation).Rotation();
		return;
	}
	if (const AActor* Target = ShotAimTarget.Get())
		OutRotation = (PDAIAim::GetPoint(*Target, ShotAimBone) - OutLocation).Rotation();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	const float Spread = FMath::Clamp(ShotSpreadHalfAngle + (Enemy ? Enemy->GetHitAimPunchSpreadDegrees() : 0.0f), 0.0f, 45.0f);
	if (Spread > 0.0f)
	{
		// 매 발 현재 추가 퍼짐을 읽어 연발 도중의 피격도 반영한다. 지각/몸 회전은 바꾸지 않는다.
		OutRotation = FMath::VRandCone(OutRotation.Vector(), FMath::DegreesToRadians(Spread)).Rotation();
	}
}

FVector APDRangedEnemyController::GetFocalPointOnActor(const AActor* Actor) const
{
	if (Actor && Actor == CurrentTarget)
		return PDAIAim::GetPoint(*Actor, Actor == ShotAimTarget.Get() ? ShotAimBone : NAME_None);
	return Super::GetFocalPointOnActor(Actor);
}

void APDRangedEnemyController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(InPawn))
	{
		Enemy->OnEnemyDied.AddDynamic(this, &APDRangedEnemyController::OnControlledEnemyDied);
		StateTreeAI->StartLogic();
		GetWorldTimerManager().SetTimer(TargetRefreshTimer, this, &APDRangedEnemyController::RequestTargetRefresh, 0.25f, true);
	}
}

void APDRangedEnemyController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ResetHitCoverSearch();
	ResetCombatCover();
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	CancelPendingTargetRefresh();
	EndInvestigationScan();
	EndSearchSweep();
	EndCombatFocus();
	ResetAllyAlertResponse();
	Super::EndPlay(EndPlayReason);
}

void APDRangedEnemyController::OnUnPossess()
{
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn()))
	{
		Enemy->OnEnemyDied.RemoveDynamic(this, &APDRangedEnemyController::OnControlledEnemyDied);
		Enemy->StopAttack();
		Enemy->SetCoverHold(false);
	}
	// 빙의가 풀리기 전에 수색 속도를 원래 몸에 되돌린다.
	EndSearchSweep();
	EndCombatFocus();
	Cover->ResetCoverState();
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	CancelPendingTargetRefresh();
	StopMovement();
	CurrentTarget = nullptr;
	bHasHitDirectionToInvestigate = false;
	TargetSensing->ClearNoise();
	TargetSensing->ClearLastSeen();
	ResetAllyAlertResponse();
	Super::OnUnPossess();
}

bool APDRangedEnemyController::HasSelectedCover() const
{
	return this->Cover->HasSelectedCover();
}

void APDRangedEnemyController::ResetCombatCover()
{
	this->Cover->ResetCombatCover();
}

uint32 APDRangedEnemyController::BeginCoverCycle()
{
	return this->Cover->BeginCoverCycle();
}

bool APDRangedEnemyController::IsCoverCycleCurrent(const uint32 Revision) const
{
	return this->Cover->IsCoverCycleCurrent(Revision);
}

void APDRangedEnemyController::FinishCoverCycle(const uint32 Revision)
{
	this->Cover->FinishCoverCycle(Revision);
}

void APDRangedEnemyController::RefreshSelectedCover()
{
	this->Cover->RefreshSelectedCover();
}

bool APDRangedEnemyController::CanFireFromCurrentPosition(FName* OutBone) const
{
	return this->Cover->CanFireFromCurrentPosition(OutBone);
}

bool APDRangedEnemyController::IsMovingToFirePosition() const
{
	return this->Cover->IsMovingToFirePosition();
}

void APDRangedEnemyController::StopFirePositionMove()
{
	this->Cover->StopFirePositionMove();
}

bool APDRangedEnemyController::TryMoveToFirePosition()
{
	return this->Cover->TryMoveToFirePosition();
}

bool APDRangedEnemyController::HasSelectedHitCover() const
{
	return this->Cover->HasSelectedHitCover();
}

bool APDRangedEnemyController::GetHitCoverQueryThreat(const int32 QueryID, FVector& OutLocation) const
{
	return this->Cover->GetHitCoverQueryThreat(QueryID, OutLocation);
}

void APDRangedEnemyController::ResetHitCoverSearch()
{
	this->Cover->ResetHitCoverSearch();
}

void APDRangedEnemyController::FailHitCoverResponse(const bool bNotify)
{
	this->Cover->FailHitCoverResponse(bNotify);
}

void APDRangedEnemyController::ContinueHitApproach()
{
	if (HasSelectedHitCover()) VisitedHitCover.Add(Cover->GetSelectedHitCover().HideLocation);
	ResetHitCoverSearch();
	bHitApproaching = true;
	StartHitCoverSearch();
}

bool APDRangedEnemyController::FindHitApproachGoal(FVector& OutGoal, const bool bEvade) const
{
	return this->Cover->FindHitApproachGoal(OutGoal, bEvade);
}

void APDRangedEnemyController::StartHitCoverSearch()
{
	this->Cover->StartHitCoverSearch();
}

void APDRangedEnemyController::StartCoverSearch(AActor* Target)
{
	this->Cover->StartCoverSearch(Target);
}

bool APDRangedEnemyController::IsHostile_Implementation(AActor* Candidate) const
{
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	return CandidatePawn && CandidatePawn->IsPlayerControlled();
}

void APDRangedEnemyController::BeginCombatFocus()
{
	if (bCombatFocusActive || !IsValid(CurrentTarget)) return;
	EndInvestigationScan();
	// 교전으로 넘어가면 수색 이동·속도를 남기지 않는다(수색 상태의 종료보다 먼저 올 수 있다).
	EndSearchSweep();
	ACharacter* EnemyCharacter = Cast<ACharacter>(GetPawn());
	UCharacterMovementComponent* Movement = EnemyCharacter ? EnemyCharacter->GetCharacterMovement() : nullptr;
	if (!Movement) return;

	bPreviousOrientRotationToMovement = Movement->bOrientRotationToMovement;
	bPreviousUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
	bCombatFocusActive = true;
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(EnemyCharacter))
	{
		// Combat 진입만 새 교전을 시작한다. 표적 교체·수색 후 복귀는 같은 교전을 유지한다.
		Enemy->BeginEngagement();
		Enemy->SetCombatAiming(true);
	}
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = true;
	SetFocus(CurrentTarget.Get());
	// 직접 발견으로 시작한 교전이면 주변 동료에게 한 번 알린다(재진입·지원 대응은 SendAllyAlert가 거른다).
	SendAllyAlert(*CurrentTarget);
}

void APDRangedEnemyController::SendAllyAlert(AActor& Target)
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || !Enemy->IsEngagementActive() || !Enemy->CanSendAllyAlert()) return;
	Enemy->MarkAllyAlertSent();
	// 교전 표적은 시야 안에서만 고르므로, 마지막 관측 위치가 곧 발견 당시 위치다(수색 코드와 같은 액터 위치 기준).
	const FVector SeenLocation = TargetSensing->GetLastSeenLocation();
	const FVector Origin = Enemy->GetActorLocation();
	const float RadiusSquared = FMath::Square(FMath::Max(0.0f, AllyAlertRadiusCm));
	TArray<APDRangedEnemyController*> Receivers;
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Ally = *It;
		if (Ally == Enemy || !IsValid(Ally) || !Ally->IsAlive() || IsHostile(Ally)) continue;
		if (FVector::DistSquared(Ally->GetActorLocation(), Origin) > RadiusSquared) continue;
		if (APDRangedEnemyController* AllyAI = Cast<APDRangedEnemyController>(Ally->GetController()))
		{
			Receivers.Add(AllyAI);
		}
	}
	// 수신 처리(표적 재선정)가 액터 목록을 바꾸지 않도록 순회를 마친 뒤 전달한다.
	for (APDRangedEnemyController* AllyAI : Receivers)
	{
		if (IsValid(AllyAI)) AllyAI->ReceiveAllyAlert(*Enemy, Target, SeenLocation);
	}
}

bool APDRangedEnemyController::ReceiveAllyAlert(const APawn& Sender, AActor& Target, const FVector& SeenLocation)
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || Enemy == &Sender) return false;
	const APDCharacterBase* TargetCharacter = Cast<APDCharacterBase>(&Target);
	const UPDHealthComponent* TargetHealth = TargetCharacter ? TargetCharacter->GetHealthComponent() : nullptr;
	if (!IsValid(&Target) || !IsHostile(&Target) || (TargetHealth && !TargetHealth->IsAlive())) return false;
	// 단서 우선순위: 직접 관측·진행 중 교전 > 피격 대응 > 소리·직접 목격 단서 > 동료 알림.
	// 이미 대응 중이면 추가 알림을 무시해 이동·수색을 다시 시작하지 않는다.
	if (HasVisibleTarget() || Enemy->IsEngagementActive() || Enemy->HasJoinedByAllyAlert() || bHasAllyAlert
		|| bHasHitDirectionToInvestigate || TargetSensing->HasNoise() || TargetSensing->HasLastSeenLocation()) return false;
	// 이번 교전에서 이 적은 다시 알리지 않는다(직접 재발견해도 같은 지원 대응이다).
	Enemy->MarkJoinedByAllyAlert();
	// 지금 직접 보이면 기존 표적 선정 규칙으로 교전한다. 알림은 시야 판정을 바꾸지 않는다.
	SelectVisibleTarget();
	if (HasVisibleTarget()) return true;
	bHasAllyAlert = true;
	AllyAlertLocation = SeenLocation;
	AllyAlertTarget = &Target;
	OnDecisionChanged.Broadcast();
	return true;
}

void APDRangedEnemyController::ResetAllyAlertResponse()
{
	bHasAllyAlert = false;
	AllyAlertLocation = FVector::ZeroVector;
	AllyAlertTarget.Reset();
}

void APDRangedEnemyController::BeginInvestigationScan()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || bCombatFocusActive) return;
	InvestigationScanStartTime = GetWorld()->GetTimeSeconds();
	InvestigationNoiseLocation = GetInvestigateLocation();
	InvestigationScanDirection = -InvestigationScanDirection;
	Enemy->SetInvestigationScan(0.0f, true);
	GetWorldTimerManager().SetTimer(InvestigationScanTimer, this,
		&APDRangedEnemyController::UpdateInvestigationScan, 0.05f, true);
}

void APDRangedEnemyController::EndInvestigationScan()
{
	GetWorldTimerManager().ClearTimer(InvestigationScanTimer);
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn()))
	{
		Enemy->SetInvestigationScan(0.0f, false);
	}
}

void APDRangedEnemyController::UpdateInvestigationScan()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!IsValid(Enemy) || !Enemy->IsAlive() || bCombatFocusActive)
	{
		EndInvestigationScan();
		return;
	}
	const float ElapsedSeconds = GetWorld()->GetTimeSeconds() - InvestigationScanStartTime;
	Enemy->SetInvestigationScan(InvestigationScanDirection * 45.0f * FMath::Sin(ElapsedSeconds), true);
}

void APDRangedEnemyController::BeginSearchSweep(const FVector& Center)
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!IsValid(Enemy) || !Enemy->IsAlive()) return;
	SearchSweep->BeginSearch(Center);
}

void APDRangedEnemyController::UpdateSearchSweep(const float DeltaSeconds)
{
	if (!SearchSweep->IsSearching()) return;
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!IsValid(Enemy) || !Enemy->IsAlive())
	{
		EndSearchSweep();
		return;
	}
	SearchSweep->UpdateSearch(DeltaSeconds);
}

void APDRangedEnemyController::EndSearchSweep()
{
	SearchSweep->EndSearch();
}

void APDRangedEnemyController::EndCombatFocus()
{
	// 엄폐 무효화가 상위 전투 상태까지 종료시켜도, 재관측 중인 표적의 재탐색 요청은 유지한다.
	const APDRangedEnemy* ControlledEnemy = Cast<APDRangedEnemy>(GetPawn());
	Cover->EndCombatCover(IsValid(CurrentTarget) && ControlledEnemy && ControlledEnemy->IsAlive());
	if (!bCombatFocusActive) return;
	ClearFocus(EAIFocusPriority::Gameplay);
	if (ACharacter* EnemyCharacter = Cast<ACharacter>(GetPawn()))
	{
		if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(EnemyCharacter))
		{
			Enemy->SetCombatAiming(false);
		}
		if (UCharacterMovementComponent* Movement = EnemyCharacter->GetCharacterMovement())
		{
			Movement->bOrientRotationToMovement = bPreviousOrientRotationToMovement;
			Movement->bUseControllerDesiredRotation = bPreviousUseControllerDesiredRotation;
		}
	}
	bCombatFocusActive = false;
}

void APDRangedEnemyController::SelectVisibleTarget()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PDRangedTarget_Refresh);
	const APDRangedEnemy* ControlledEnemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(ControlledEnemy) || !ControlledEnemy->IsAlive()) return;
#if WITH_DEV_AUTOMATION_TESTS
	++TargetRefreshCountForTests;
#endif
	TArray<AActor*> SeenActors;
	TargetSensing->CollectVisibleTargets(*this, *ControlledEnemy, *Perception, CurrentTarget.Get(),
		[this](AActor* Candidate) { return IsHostile(Candidate); }, SeenActors);

	// 기절한 플레이어는 공격 대상이 아니다. 활동 가능한 표적이 없어도 기절자를 대신 고르지 않는다.
	AActor* NewTarget = TargetSensing->SelectNearestTarget(*ControlledEnemy, SeenActors,
		[this](AActor* Candidate) { return IsHostile(Candidate); }, false);
	const bool bLostSightOfTarget = IsValid(CurrentTarget) && !SeenActors.Contains(CurrentTarget.Get());
	if (NewTarget)
	{
		// 관측으로 교전을 시작하면 피격 전용 탐색 결과/늦은 콜백을 더 이상 사용하지 않는다.
		ResetHitCoverSearch();
		// 시야 안에서 선택한 표적의 위치만 기록한다. 시야 상실 후 위치는 갱신하지 않는다.
		TargetSensing->RememberVisibleTarget(*NewTarget);
		// 직접 관측이 동료 알림 위치보다 우선한다. 지원 대응 여부(재전파 금지)는 교전 끝까지 유지한다.
		ResetAllyAlertResponse();
		bHasHitDirectionToInvestigate = false;
		HitDirectionLocation = FVector::ZeroVector;
	}
	// 엄폐 이동·대기 중 벽에 가려진 것은 표적 상실이 아니다. 마지막 목격 위치는 갱신하지 않고 표적만 유지한다.
	// 사격 위치에서 보류가 풀린 뒤에도 보이지 않으면 그때 표적 상실로 처리한다.
	if (!NewTarget && IsValid(CurrentTarget))
	{
		const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
		const APDCharacterBase* TargetCharacter = Cast<APDCharacterBase>(CurrentTarget.Get());
		const UPDHealthComponent* TargetHealth = TargetCharacter ? TargetCharacter->GetHealthComponent() : nullptr;
		// 기절·사망한 표적은 가려져 있어도 유지하지 않는다.
		if (Enemy && (Enemy->IsCoverHoldActive() || IsMovingToFirePosition()) && !(TargetHealth && !TargetHealth->IsAlive()))
		{
			NewTarget = CurrentTarget;
		}
	}
	if (CurrentTarget != NewTarget)
	{
		StopFirePositionMove();
		Cover->ResetFirePositionRetry();
		if (bLostSightOfTarget && !NewTarget)
		{
			TargetSensing->MarkTargetLost();
		}
		CurrentTarget = NewTarget;
		StartCoverSearch(NewTarget);
		if (bCombatFocusActive)
		{
			if (NewTarget) SetFocus(NewTarget);
			else ClearFocus(EAIFocusPriority::Gameplay);
		}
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
	RefreshSelectedCover();
	if (Cover->NeedsCoverRefresh() && IsValid(CurrentTarget)
		&& SeenActors.Contains(CurrentTarget.Get()))
	{
		StartCoverSearch(CurrentTarget);
		OnDecisionChanged.Broadcast();
	}
}

void APDRangedEnemyController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!HasAuthority() || !GetPawn()) return;
	// 동료 총성 등 비적대 자극은 표적 선정·엄폐 유지 검사까지 다시 실행할 이유가 없다.
	if (!IsHostile(Actor)) return;
	if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>())
	{
		if (!Stimulus.WasSuccessfullySensed()) return;
		TargetSensing->RememberNoise(Stimulus.StimulusLocation);
		OnDecisionChanged.Broadcast();
	}
	RequestTargetRefresh();
}

void APDRangedEnemyController::RequestTargetRefresh()
{
	if (!HasAuthority() || bTargetRefreshQueued) return;
	bTargetRefreshQueued = true;
	TargetRefreshRequestTimer = GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::FlushTargetRefresh);
}

void APDRangedEnemyController::FlushTargetRefresh()
{
	bTargetRefreshQueued = false;
	TargetRefreshRequestTimer.Invalidate();
	SelectVisibleTarget();
}

void APDRangedEnemyController::CancelPendingTargetRefresh()
{
	GetWorldTimerManager().ClearTimer(TargetRefreshRequestTimer);
	bTargetRefreshQueued = false;
}

void APDRangedEnemyController::ClearInvestigateNoise()
{
	EndInvestigationScan();
	TargetSensing->ClearNoise();
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::ClearLastSeenInvestigation()
{
	EndInvestigationScan();
	const bool bHadAllyAlert = bHasAllyAlert;
	ResetAllyAlertResponse();
	if (!TargetSensing->HasLastSeenLocation())
	{
		// 동료 알림만 조사했다면 직접 목격 기록(과 그 시점의 소리 기준)은 건드리지 않는다.
		if (bHadAllyAlert) OnDecisionChanged.Broadcast();
		return;
	}
	// 교전 이전에 남은 소리만 함께 소비하고, 시야 상실 뒤 들린 새 소리는 유지한다.
	TargetSensing->ClearLastSeenInvestigation();
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::RecordHitDirection(AActor* Attacker)
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || !IsValid(Attacker) ||
		!IsHostile(Attacker) || HasVisibleTarget()) return;
	if (!bHasHitDirectionToInvestigate)
	{
		HitApproachOrigin = Enemy->GetNavAgentLocation();
		VisitedHitCover.Reset();
	}
	ResetHitCoverSearch();
	bHitApproaching = false;
	HitDirectionLocation = Attacker->GetActorLocation();
	if (FVector::DistSquared2D(GetPawn()->GetActorLocation(), HitDirectionLocation) < 1.0f) return;
	FRotator ThreatRotation;
	Attacker->GetActorEyesViewPoint(HitThreatEyeLocation, ThreatRotation);
	HitThreatActor = Attacker;
	bHasHitDirectionToInvestigate = true;
	++HitRevision;
	StartHitCoverSearch();
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::ClearHitDirectionInvestigation()
{
	if (!HasAuthority()) return;
	EndInvestigationScan();
	ResetHitCoverSearch();
	bHasHitDirectionToInvestigate = false;
	bHitApproaching = false;
	VisitedHitCover.Reset();
	HitThreatActor.Reset();
	HitThreatEyeLocation = FVector::ZeroVector;
	HitDirectionLocation = FVector::ZeroVector;
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::OnControlledEnemyDied(AActor* Killer)
{
	ResetHitCoverSearch();
	ResetCombatCover();
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	CancelPendingTargetRefresh();
	EndInvestigationScan();
	EndSearchSweep();
	EndCombatFocus();
	CurrentTarget = nullptr;
	TargetSensing->ClearLastSeen();
	bHasHitDirectionToInvestigate = false;
	TargetSensing->ClearNoise();
	ResetAllyAlertResponse();
	StopMovement();
	StateTreeAI->StopLogic(TEXT("Enemy died"));
	Cover->ResetCoverState();
	// 컴포넌트 틱만 꺼서는 공용 지각 시스템의 감지가 중단되지 않는다.
	Perception->UnregisterComponent();
	SetActorTickEnabled(false);
}
