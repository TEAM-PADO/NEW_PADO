#include "PDRangedEnemyController.h"
#include "PDRangedBrainComponent.h"
#include "PDRangedEnemy.h"
#include "PDRangedPositionQuery.h"
#include "PADO/AI/PDAIAim.h"
#include "PADO/AI/Noise/PDAIShotReconstruction.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "PADO/AI/Components/PDAIUtilityOption.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDCharacterVoiceComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "DrawDebugHelpers.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace PDRangedEnemyDebug
{
	static TAutoConsoleVariable<int32> CVarDraw(
		TEXT("pd.AI.Ranged.Debug"), 0,
		TEXT("1: 원거리 적의 현재 행동·후보 점수·추정 위협 위치(오차 원)를 화면에 그린다(서버 월드)."),
		ECVF_Cheat);
}

APDRangedEnemyController::APDRangedEnemyController()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	ThreatMemory = CreateDefaultSubobject<UPDAIThreatMemoryComponent>(TEXT("ThreatMemory"));
	Brain = CreateDefaultSubobject<UPDRangedBrainComponent>(TEXT("Brain"));
	SearchSweep = CreateDefaultSubobject<UPDAISearchSweepComponent>(TEXT("SearchSweep"));
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &APDRangedEnemyController::OnTargetPerceptionUpdated);
}

APDRangedEnemy* APDRangedEnemyController::GetEnemy() const
{
	return Cast<APDRangedEnemy>(GetPawn());
}

bool APDRangedEnemyController::IsHostile_Implementation(AActor* Candidate) const
{
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	return CandidatePawn && CandidatePawn->IsPlayerControlled();
}

void APDRangedEnemyController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(InPawn);
	if (!Enemy) return;
	Enemy->OnEnemyDied.AddDynamic(this, &APDRangedEnemyController::OnControlledEnemyDied);
	if (const UCharacterMovementComponent* Movement = Enemy->GetCharacterMovement())
	{
		bDefaultOrientToMovement = Movement->bOrientRotationToMovement;
		bDefaultUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
	}
	ThreatMemory->SetHostilityFilter([this](AActor* Candidate) { return IsHostile(Candidate); });
	ThreatMemory->OnThreatEvent.AddUObject(this, &APDRangedEnemyController::HandleThreatEvent);
	NextSenseInterval = FMath::FRandRange(0.0f, SenseIntervalSeconds.Y);
	SenseElapsed = 0.0f;
	if (HasAuthority())
	{
		if (Enemy->UsesTacticalFireControl()) Enemy->StartAttack();
		Brain->RequestDecision(false);
	}
}

void APDRangedEnemyController::ShutdownBrain()
{
	Brain->Stop();
	ThreatMemory->OnThreatEvent.RemoveAll(this);
	ThreatMemory->ForgetAll();
	PendingShares.Reset();
	PendingPulls.Reset();
	ClearSquadRole();
	EndHeadScan();
	SearchSweep->EndSearch();
	LookAlongMovement();
	ClearShotAim();
	FireOrder = FPDRangedFireOrder::Hold();
	CurrentTarget = nullptr;
	Situation = FPDRangedSituation();
	CoverCheckThreat.Reset();
	bCachedInCover = false;
	bCachedCoverNeedsCrouch = false;
	MoveGoalId = FAIRequestID::InvalidRequest;
	LastAlarmTime = -1.0;
	ThreatHoldUntil = -1.0;
	SetShotCheckActive(false);
}

void APDRangedEnemyController::OnUnPossess()
{
	if (APDRangedEnemy* Enemy = GetEnemy())
	{
		Enemy->OnEnemyDied.RemoveDynamic(this, &APDRangedEnemyController::OnControlledEnemyDied);
		Enemy->StopAttack();
		Enemy->SetCrouchStance(false);
	}
	ShutdownBrain();
	StopMovement();
	Super::OnUnPossess();
}

void APDRangedEnemyController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ShutdownBrain();
	Super::EndPlay(EndPlayReason);
}

void APDRangedEnemyController::OnControlledEnemyDied(AActor* Killer)
{
	ShutdownBrain();
	StopMovement();
	// 컴포넌트 틱만 꺼서는 공용 지각 시스템의 감지가 중단되지 않는다.
	Perception->UnregisterComponent();
	SetActorTickEnabled(false);
}

// ---------------------------------------------------------------------------
// 입력: 지각·피격·동료

void APDRangedEnemyController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!HasAuthority() || !GetPawn() || !Stimulus.WasSuccessfullySensed()) return;
	// 시야는 기억 컴포넌트가 직접 판정한다. 지각 시스템에서는 소리만 받는다.
	if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>())
	{
		ThreatMemory->ReportHeardNoise(Actor, Stimulus.StimulusLocation, Stimulus.Tag);
	}
}

void APDRangedEnemyController::NotifyDamaged(AActor* Attacker, const float Damage)
{
	if (!HasAuthority()) return;
	ThreatMemory->ReportDamage(Attacker, Damage);
}

void APDRangedEnemyController::RecordHitDirection(AActor* Attacker)
{
	if (!HasAuthority()) return;
	ThreatMemory->ReportDamage(Attacker, 0.0f);
}

bool APDRangedEnemyController::ReceiveAllyAlert(const APawn& Sender, AActor& Target, const FVector& SeenLocation, const float SenderError)
{
	const APDRangedEnemy* Enemy = GetEnemy();
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || Enemy == &Sender || !IsHostile(&Target)) return false;
	// 말로 전해 들은 위치다. 알려 준 동료에게서 먼 곳일수록, 동료도 정확히 모르는 위치일수록 부정확하다.
	const float Error = 150.0f + FVector::Dist(Sender.GetActorLocation(), SeenLocation) * 0.08f + FMath::Max(0.0f, SenderError);
	ThreatMemory->ReportFromAlly(&Target, SeenLocation, Error);
	return true;
}

void APDRangedEnemyController::HandleThreatEvent(AActor* Threat, const EPDAIThreatEvent Event)
{
	switch (Event)
	{
	case EPDAIThreatEvent::Spotted:
	case EPDAIThreatEvent::Damaged:
	case EPDAIThreatEvent::NearMiss:
		Brain->RequestDecision(true);
		break;
	default:
		Brain->RequestDecision(false);
		break;
	}
	if (!IsValid(Threat)) return;
	// 동료에게 알린다: 발견했을 때, 보이지 않는 곳에서 맞았을 때(쏜 쪽), 교전 중 놓쳤을 때(마지막으로 본 곳).
	switch (Event)
	{
	case EPDAIThreatEvent::Spotted:
		QueueAllyShare(Threat, AllyAlertTimes, AllyAlertRepeatSeconds);
		// 발견 외침. 자기 쿨다운과 근처 동료의 최근 외침은 목소리 컴포넌트가 본다.
		if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn()); Enemy && Enemy->GetCharacterVoice())
		{
			Enemy->GetCharacterVoice()->PlaySpotted();
		}
		break;
	case EPDAIThreatEvent::Damaged:
		if (const FPDAIThreatRecord* Record = ThreatMemory->Find(Threat); Record && !Record->IsSpotted())
		{
			QueueAllyShare(Threat, DamageShareTimes, ShareRepeatSeconds);
		}
		break;
	case EPDAIThreatEvent::Lost:
		QueueAllyShare(Threat, LostShareTimes, ShareRepeatSeconds);
		break;
	default:
		break;
	}
}

float APDRangedEnemyController::RandomAllyDelay() const
{
	return FMath::FRandRange(FMath::Min(AllyAlertDelaySeconds.X, AllyAlertDelaySeconds.Y), FMath::Max(AllyAlertDelaySeconds.X, AllyAlertDelaySeconds.Y));
}

void APDRangedEnemyController::QueueAllyShare(AActor* Threat, TMap<TWeakObjectPtr<AActor>, double>& LastTimes, const float RepeatSeconds)
{
	const double Time = GetWorld()->GetTimeSeconds();
	if (const double* Last = LastTimes.Find(Threat); Last && Time - *Last < RepeatSeconds) return;
	LastTimes.Add(Threat, Time);
	// 사람이 외치기까지 걸리는 시간만큼 늦게 알린다.
	PendingShares.Add({Threat, Time + RandomAllyDelay()});
}

void APDRangedEnemyController::ProcessAllyQueues()
{
	const double Time = GetWorld()->GetTimeSeconds();
	for (int32 Index = PendingShares.Num() - 1; Index >= 0; --Index)
	{
		if (PendingShares[Index].DueTime > Time) continue;
		AActor* Target = PendingShares[Index].Target.Get();
		PendingShares.RemoveAtSwap(Index);
		if (Target) SendAllyAlert(Target);
	}
	for (int32 Index = PendingPulls.Num() - 1; Index >= 0; --Index)
	{
		if (PendingPulls[Index].DueTime > Time) continue;
		APDRangedEnemyController* Ally = PendingPulls[Index].Ally.Get();
		PendingPulls.RemoveAtSwap(Index);
		if (!IsValid(Ally)) continue;
		// 총을 쏘던 동료가 그때 알고 있는 위협을 전해 받는다.
		const FPDRangedSituation& AllySituation = Ally->GetSituation();
		AActor* Target = AllySituation.Threat.Get();
		const APawn* AllyPawn = Ally->GetPawn();
		if (AllySituation.bHasThreat && Target && AllyPawn)
		{
			ReceiveAllyAlert(*AllyPawn, *Target, AllySituation.ThreatLocation, AllySituation.ThreatError);
		}
	}
}

void APDRangedEnemyController::SendAllyAlert(AActor* Target)
{
	APDRangedEnemy* Enemy = GetEnemy();
	const FPDAIThreatRecord* Record = ThreatMemory->Find(Target);
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || !IsValid(Target) || !Record) return;
	// 알릴 때 내가 아는 위치와 그 오차를 전한다(그 사이 놓쳤으면 마지막으로 본 곳).
	const FVector Location = ThreatMemory->GetEstimatedLocation(*Record);
	const float SenderError = ThreatMemory->GetLocationError(*Record);
	const float RadiusSquared = FMath::Square(FMath::Max(0.0f, AllyAlertRadiusCm));
	TArray<APDRangedEnemyController*> Receivers;
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Ally = *It;
		if (Ally == Enemy || !IsValid(Ally) || !Ally->IsAlive() || IsHostile(Ally)) continue;
		if (FVector::DistSquared(Ally->GetActorLocation(), Enemy->GetActorLocation()) > RadiusSquared) continue;
		if (APDRangedEnemyController* AllyAI = Cast<APDRangedEnemyController>(Ally->GetController())) Receivers.Add(AllyAI);
	}
	for (APDRangedEnemyController* AllyAI : Receivers)
	{
		if (IsValid(AllyAI)) AllyAI->ReceiveAllyAlert(*Enemy, *Target, Location, SenderError);
	}
}

void APDRangedEnemyController::NotifyAlliesOfOwnShot()
{
	APDRangedEnemy* Enemy = GetEnemy();
	if (!HasAuthority() || !IsValid(Enemy) || !Situation.bHasThreat) return;
	const double Time = GetWorld()->GetTimeSeconds();
	if (LastShotShareTime >= 0.0 && Time - LastShotShareTime < AllyGunshotRepeatSeconds) return;
	LastShotShareTime = Time;
	const float RadiusSquared = FMath::Square(FMath::Max(0.0f, AllyGunshotHearingCm));
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Ally = *It;
		if (Ally == Enemy || !IsValid(Ally) || !Ally->IsAlive() || IsHostile(Ally)) continue;
		if (FVector::DistSquared(Ally->GetActorLocation(), Enemy->GetActorLocation()) > RadiusSquared) continue;
		if (APDRangedEnemyController* AllyAI = Cast<APDRangedEnemyController>(Ally->GetController())) AllyAI->HearAllyGunfire(*this);
	}
}

void APDRangedEnemyController::HearAllyGunfire(APDRangedEnemyController& Shooter)
{
	if (!HasAuthority() || &Shooter == this) return;
	const double Time = GetWorld()->GetTimeSeconds();
	if (const double* Last = AllyGunfireTimes.Find(&Shooter); Last && Time - *Last < AllyGunshotRepeatSeconds) return;
	AllyGunfireTimes.Add(&Shooter, Time);
	PendingPulls.Add({&Shooter, Time + RandomAllyDelay()});
}

void APDRangedEnemyController::SetSquadRole(const EPDRangedSquadRole NewRole, AActor* Threat, const FVector& Goal)
{
	SquadRole = NewRole;
	SquadRoleThreat = Threat;
	SquadRoleGoal = Goal;
}

void APDRangedEnemyController::ClearSquadRole()
{
	SquadRole = EPDRangedSquadRole::None;
	SquadRoleThreat.Reset();
}

// ---------------------------------------------------------------------------
// 갱신

void APDRangedEnemyController::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APDRangedEnemy* Enemy = GetEnemy();
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive()) return;
	SenseElapsed += DeltaSeconds;
	const bool bSense = SenseElapsed >= NextSenseInterval;
	if (bSense)
	{
		ThreatMemory->SenseUpdate(SenseElapsed);
		SenseElapsed = 0.0f;
		NextSenseInterval = FMath::FRandRange(FMath::Min(SenseIntervalSeconds.X, SenseIntervalSeconds.Y),
			FMath::Max(SenseIntervalSeconds.X, SenseIntervalSeconds.Y));
	}
	ProcessAllyQueues();
	RefreshSituation();
	if (bSense)
	{
		RefreshFireLine();
		// 기본 사격 제어는 늘 켜 두고 지시만 바꾼다. 다른 공격(화염 등)은 표적이 보일 때 켠다(스스로 끝난다).
		if (Enemy->UsesTacticalFireControl() || IsValid(CurrentTarget)) Enemy->StartAttack();
	}
	if (bHeadScanActive) UpdateHeadScan();
	if (SearchSweep->IsSearching()) SearchSweep->UpdateSearch(DeltaSeconds);
	Brain->Update(DeltaSeconds);
	if (PDRangedEnemyDebug::CVarDraw.GetValueOnGameThread() > 0) DrawDebug();
}

void APDRangedEnemyController::RefreshSituation()
{
	APDRangedEnemy* Enemy = GetEnemy();
	if (!Enemy) return;
	const UWorld* World = GetWorld();
	FPDRangedSituation& S = Situation;
	const TWeakObjectPtr<AActor> PreviousThreat = S.Threat;
	const bool bPreviousFireLine = S.bHasFireLine;
	const FName PreviousBone = S.FireLineBone;
	S = FPDRangedSituation();
	S.Time = World->GetTimeSeconds();

	// 몸
	if (const UPDAbilitySystemComponent* ASC = Enemy->GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* Health = ASC->GetSet<UPDHealthAttributeSet>(); Health && Health->GetMaxHealth() > 0.0f)
		{
			S.MaxHealth = Health->GetMaxHealth();
			S.HealthRatio = FMath::Clamp(Health->GetHealth() / S.MaxHealth, 0.0f, 1.0f);
		}
	}
	if (const UPDAIWeaponControlComponent* Weapon = Enemy->GetAIWeaponControl())
	{
		S.bHasWeapon = IsValid(Weapon->GetHeldWeapon());
		if (const UPDWeaponMagazineComponent* Magazine = Weapon->GetHeldMagazine())
		{
			S.bReloading = Magazine->IsReloading();
			S.MagazineRatio = Magazine->GetMagazineCapacity() > 0
				? static_cast<float>(Magazine->GetCurrentMagazineAmmo()) / Magazine->GetMagazineCapacity() : 1.0f;
		}
	}
	S.MoveSpeed = Enemy->GetVelocity().Size2D();
	S.bCrouched = Enemy->bIsCrouched;
	S.AlertLevel = ThreatMemory->GetAlertLevel();

	// 주 위협: 보이는 활동 가능한 위협 > 최근 정보가 확실한 위협 > 무언가 보인 곳. 최근 많이 때린 쪽에 점수를 더한다(어그로).
	const FPDAIThreatRecord* Best = nullptr;
	const FPDAIThreatRecord* Previous = nullptr;
	float BestScore = 0.0f;
	for (const FPDAIThreatRecord& Record : ThreatMemory->GetRecords())
	{
		const AActor* Actor = Record.Actor.Get();
		if (!Actor || Record.bIncapacitated || (Record.InfoTime < 0.0 && !Record.IsSpotted())) continue;
		const float Distance = FVector::Dist(Enemy->GetActorLocation(), ThreatMemory->GetEstimatedLocation(Record));
		const bool bAttacking = Record.LastHostileActTime >= 0.0 && S.Time - Record.LastHostileActTime < 3.0;
		float Score = 0.0f;
		if (Record.IsSpotted()) Score = 100.0f - FMath::Min(Distance / 100.0f, 60.0f) + (bAttacking ? 20.0f : 0.0f);
		else if (Record.State == EPDAIThreatState::Unseen) Score = 50.0f * ThreatMemory->GetConfidence(Record) + (bAttacking ? 15.0f : 0.0f);
		else Score = 30.0f * Record.Awareness;
		Score += GetDamageAggro(Record.RecentDamage, S.MaxHealth);
		if (Actor == PreviousThreat.Get())
		{
			Score += GetCurrentThreatBonus(Record, S.Time);
			Previous = &Record;
		}
		if (Score > BestScore) { BestScore = Score; Best = &Record; }
	}
	// 갈팡질팡 방지: 주 위협을 바꾼 지 얼마 안 됐으면 지금 주 위협을 유지한다.
	// 지금 주 위협이 쓰러졌거나 기억에서 사라졌으면 위 반복에서 빠져 Previous가 없으므로 바로 바꾼다.
	if (Previous && Best != Previous && S.Time < ThreatHoldUntil) Best = Previous;
	// 다른 위협으로 바꿨을 때만 유지 시간을 건다(처음 위협을 고를 때는 걸지 않는다).
	if (Best && PreviousThreat.IsValid() && Best->Actor != PreviousThreat) ThreatHoldUntil = S.Time + ThreatSwitchHoldSeconds;
	if (Best)
	{
		AActor* Actor = Best->Actor.Get();
		S.Threat = Actor;
		S.bHasThreat = true;
		S.ThreatState = Best->State;
		S.ThreatSource = Best->Source;
		S.bThreatSpotted = Best->IsSpotted();
		S.ThreatAwareness = Best->Awareness;
		S.ThreatLocation = ThreatMemory->GetEstimatedLocation(*Best);
		S.ThreatError = ThreatMemory->GetLocationError(*Best);
		S.ThreatConfidence = ThreatMemory->GetConfidence(*Best);
		S.ThreatDistance = FVector::Dist(Enemy->GetActorLocation(), S.ThreatLocation);
		S.bThreatEverSeen = Best->LastSeenTime >= 0.0;
		S.ThreatLastSeenLocation = S.bThreatEverSeen ? Best->LastSeenLocation : S.ThreatLocation;
		S.SinceThreatSeen = S.bThreatEverSeen ? static_cast<float>(S.Time - Best->LastSeenTime) : FPDRangedSituation::Never;
		S.SinceThreatInfo = Best->InfoTime >= 0.0 ? static_cast<float>(S.Time - Best->InfoTime) : FPDRangedSituation::Never;
		S.ThreatReacquires = ThreatMemory->CountRecentReacquires(*Best, 6.0f);
		S.bThreatHasAttacked = Best->LastHostileActTime >= 0.0;
		S.SinceThreatAttacked = S.bThreatHasAttacked ? static_cast<float>(S.Time - Best->LastHostileActTime) : FPDRangedSituation::Never;
		S.ThreatNoiseTag = Best->LastNoiseTag;
		S.ThreatHeardCount = ThreatMemory->CountRecentHeard(*Best, 10.0f);
		S.bThreatNoiseIsGunshot = Best->LastNoiseTag != NAME_None && Best->LastNoiseTag == ThreatMemory->GunshotTag;
		LastAlarmLocation = S.ThreatLocation;
		LastAlarmTime = S.Time;
		if (Actor == PreviousThreat.Get())
		{
			S.bHasFireLine = bPreviousFireLine && S.bThreatSpotted;
			S.FireLineBone = PreviousBone;
		}
		// 엄폐 여부는 시야 갱신 주기에 잰 값을 쓴다(그 사이 위협이 바뀌었으면 다음 갱신까지 모른다고 본다).
		if (Actor == CoverCheckThreat.Get())
		{
			S.bInCover = bCachedInCover;
			S.bCoverNeedsCrouch = bCachedCoverNeedsCrouch;
		}
	}
	// 옆 위협: 주 위협이 아니면서 최근 나를 쏜 보이지 않는 위협 중 가장 최근에 쏜 쪽.
	const FPDAIThreatRecord* Side = nullptr;
	for (const FPDAIThreatRecord& Record : ThreatMemory->GetRecords())
	{
		if (&Record == Best || !Record.Actor.IsValid() || Record.IsSpotted() || Record.bIncapacitated || Record.InfoTime < 0.0) continue;
		if (Record.LastHostileActTime < 0.0 || S.Time - Record.LastHostileActTime > SideShooterMemorySeconds) continue;
		if (!Side || Record.LastHostileActTime > Side->LastHostileActTime) Side = &Record;
	}
	if (Side)
	{
		S.SideShooter = Side->Actor;
		S.bHasSideShooter = true;
		S.SideShooterLocation = ThreatMemory->GetEstimatedLocation(*Side);
		S.SideShooterError = ThreatMemory->GetLocationError(*Side);
		S.SideShooterDistance = FVector::Dist(Enemy->GetActorLocation(), S.SideShooterLocation);
		S.SinceSideShooterAttacked = static_cast<float>(S.Time - Side->LastHostileActTime);
		S.SideShooterRecentDamage = Side->RecentDamage;
		S.bSideShooterSeenSinceAttack = Side->LastSeenTime >= Side->LastHostileActTime;
		S.bSideShooterOutOfView = IsOutOfView(S.SideShooterLocation);
	}
	// 다른 위협: 주 위협 말고 기억에 남은 보이지 않는 위협 중 가장 확실한 쪽.
	const FPDAIThreatRecord* Other = nullptr;
	for (const FPDAIThreatRecord& Record : ThreatMemory->GetRecords())
	{
		if (&Record == Best || !Record.Actor.IsValid() || Record.IsSpotted() || Record.bIncapacitated || Record.InfoTime < 0.0) continue;
		if (!Other || ThreatMemory->GetConfidence(Record) > ThreatMemory->GetConfidence(*Other)) Other = &Record;
	}
	if (Best && Other)
	{
		S.OtherThreat = Other->Actor;
		S.bHasOtherThreat = true;
		S.OtherThreatLocation = ThreatMemory->GetEstimatedLocation(*Other);
		S.OtherThreatConfidence = ThreatMemory->GetConfidence(*Other);
		S.bOtherThreatOutOfView = IsOutOfView(S.OtherThreatLocation);
	}
	// 위험은 모든 위협을 합친다(보이지 않는 저격수도 포함).
	for (const FPDAIThreatRecord& Record : ThreatMemory->GetRecords())
	{
		if (Record.LastHostileActTime >= 0.0) S.SinceShotAt = FMath::Min(S.SinceShotAt, static_cast<float>(S.Time - Record.LastHostileActTime));
		if (Record.LastDamageTime >= 0.0) S.SinceDamaged = FMath::Min(S.SinceDamaged, static_cast<float>(S.Time - Record.LastDamageTime));
		S.RecentDamage += Record.RecentDamage;
	}
	S.NearbyAllies = CachedNearbyAllies;
	S.bHasAlarm = LastAlarmTime >= 0.0;
	S.LastAlarmLocation = LastAlarmLocation;
	S.SinceAlarm = S.bHasAlarm ? static_cast<float>(S.Time - LastAlarmTime) : FPDRangedSituation::Never;

	AActor* NewTarget = S.bThreatSpotted ? S.Threat.Get() : nullptr;
	if (CurrentTarget != NewTarget)
	{
		CurrentTarget = NewTarget;
		Enemy->SetAttackTarget(NewTarget);
		if (bFaceFocus && GetFocusActor() && GetFocusActor() != NewTarget) ClearFocus(EAIFocusPriority::Gameplay);
	}
}

float APDRangedEnemyController::GetDamageAggro(const float RecentDamage, const float MaxHealth) const
{
	if (MaxHealth <= 0.0f || RecentDamage <= 0.0f) return 0.0f;
	return FMath::Min(RecentDamage / MaxHealth * 100.0f * DamageAggroPerPercent, MaxDamageAggro);
}

float APDRangedEnemyController::GetCurrentThreatBonus(const FPDAIThreatRecord& Record, const double Time) const
{
	if (Record.IsSpotted()) return CurrentThreatBonus;
	double Last = FMath::Max(Record.LastSeenTime, Record.LastHostileActTime);
	if (Last < 0.0) Last = Record.InfoTime;
	const double Age = FMath::Max(0.0, Time - Last);
	return CurrentThreatBonus * static_cast<float>(FMath::Clamp(1.0 - Age / FMath::Max(UnseenBonusFadeSeconds, 0.1f), 0.0, 1.0));
}

bool APDRangedEnemyController::IsOutOfView(const FVector& Location) const
{
	const APDRangedEnemy* Enemy = GetEnemy();
	if (!Enemy) return false;
	// 눈 방향은 몸 방향을 따른다. 원거리 적은 AIPerception 시야 설정을 쓰지 않는다.
	FVector Eye;
	FRotator EyeRotation;
	Enemy->GetActorEyesViewPoint(Eye, EyeRotation);
	const FVector ToLocation = Location - Eye;
	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(ThreatMemory->PeripheralHalfAngle, 0.0f, 180.0f)));
	return ToLocation.Size() > ThreatMemory->CloseAwarenessRadius
		&& FVector::DotProduct(EyeRotation.Vector(), ToLocation.GetSafeNormal()) < CosHalfAngle;
}

void APDRangedEnemyController::RefreshFireLine()
{
	// 주변 동료 수도 시야 갱신 주기에만 센다(모든 적을 도는 반복이라 매 프레임 하지 않는다).
	CachedNearbyAllies = 0;
	if (const APDRangedEnemy* Enemy = GetEnemy())
	{
		for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
		{
			if (*It != Enemy && It->IsAlive() && FVector::DistSquared(It->GetActorLocation(), Enemy->GetActorLocation()) < FMath::Square(2000.0f)) ++CachedNearbyAllies;
		}
		Situation.NearbyAllies = CachedNearbyAllies;
	}
	AActor* Target = Situation.bThreatSpotted ? Situation.Threat.Get() : nullptr;
	// 같은 표적이면 지금 공격 묶음에서 겨누던 부위를 먼저 본다. 가려졌거나 묶음이 끝났으면(ReleaseFireBone) 새로 고른다.
	FName Bone = Target && Target == HeldFireBoneTarget.Get() ? HeldFireBone : NAME_None;
	Situation.bHasFireLine = Target && KeepOrFindFireLine(*Target, Bone, false);
	// 눈에서는 보여도 총구 앞이 막혔으면 쏴도 맞지 않는다. 총구에서도 열린 부위를 먼저 고르고, 없는 채로 이어지면 사선이 없는 것으로 본다.
	if (Situation.bHasFireLine && bShotCheckActive)
	{
		FName MuzzleBone = Bone;
		if (KeepOrFindFireLine(*Target, MuzzleBone, true))
		{
			Bone = MuzzleBone;
			ShotBlockedSince = -1.0;
		}
		else
		{
			const double Time = GetWorld()->GetTimeSeconds();
			if (ShotBlockedSince < 0.0) ShotBlockedSince = Time;
			if (Time - ShotBlockedSince >= ShotBlockedToleranceSeconds) Situation.bHasFireLine = false;
		}
	}
	else
	{
		ShotBlockedSince = -1.0;
	}
	Situation.FireLineBone = Situation.bHasFireLine ? Bone : NAME_None;
	HeldFireBone = Situation.FireLineBone;
	HeldFireBoneTarget = Target;
	RefreshCover();
}

void APDRangedEnemyController::RefreshCover()
{
	bCachedInCover = false;
	bCachedCoverNeedsCrouch = false;
	CoverCheckThreat = Situation.Threat;
	const APDRangedEnemy* Enemy = GetEnemy();
	if (!Enemy || !Situation.bHasThreat) return;
	// 보이면 실제 눈, 아니면 내가 아는 추정 위치에서 본다. 틀린 추정이면 엄폐 판단도 틀린다(사람도 그렇다).
	FVector ThreatEye = Situation.ThreatLocation + FVector(0.0f, 0.0f, 70.0f);
	if (const AActor* Threat = Situation.Threat.Get(); Threat && Situation.bThreatSpotted)
	{
		FRotator Rotation;
		Threat->GetActorEyesViewPoint(ThreatEye, Rotation);
	}
	const PDRangedPositionQuery::FCoverInfo Info = PDRangedPositionQuery::EvaluateCover(*Enemy, Enemy->GetNavAgentLocation(),
		ThreatEye, Situation.Threat.Get(), false, Situation.GetCoverSpread());
	bCachedInCover = Info.IsHidden();
	bCachedCoverNeedsCrouch = !Info.bHiddenStanding && Info.bHiddenCrouched;
	Situation.bInCover = bCachedInCover;
	Situation.bCoverNeedsCrouch = bCachedCoverNeedsCrouch;
}

void APDRangedEnemyController::SetShotCheckActive(const bool bActive)
{
	bShotCheckActive = bActive;
	if (!bActive) ShotBlockedSince = -1.0;
}

bool APDRangedEnemyController::FindFireLine(const AActor& Target, FName& OutBone, const bool bFromMuzzle) const
{
	if (!GetPawn()) return false;
	return PDAIAim::SelectReachableBone(Target, [&](const FVector& Point)
	{
		return IsFirePointReachable(Target, Point, bFromMuzzle);
	}, &OutBone);
}

bool APDRangedEnemyController::IsFirePointReachable(const AActor& Target, const FVector& Point, const bool bFromMuzzle) const
{
	APawn* Body = GetPawn();
	UWorld* World = GetWorld();
	if (!Body || !World) return false;
	FVector Eye;
	FRotator Rotation;
	Body->GetActorEyesViewPoint(Eye, Rotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDRangedFireLine), true, Body);
	TArray<AActor*> Attached;
	Body->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	FHitResult Hit;
	const bool bBlocked = World->LineTraceSingleByChannel(Hit, Eye, Point, ECC_GameTraceChannel1, Params);
	const AActor* HitActor = Hit.GetActor();
	if (bBlocked && HitActor != &Target && !(HitActor && HitActor->IsOwnedBy(&Target))) return false;
	return !bFromMuzzle || PDAIShotReconstruction::CanShotReach(*Body, Target, Point);
}

bool APDRangedEnemyController::KeepOrFindFireLine(const AActor& Target, FName& InOutBone, const bool bFromMuzzle) const
{
	if (!InOutBone.IsNone() && IsFirePointReachable(Target, PDAIAim::GetPoint(Target, InOutBone), bFromMuzzle)) return true;
	return FindFireLine(Target, InOutBone, bFromMuzzle);
}

// ---------------------------------------------------------------------------
// 시선·이동

void APDRangedEnemyController::SetCombatRotation(const bool bInFaceFocus)
{
	bFaceFocus = bInFaceFocus;
	ACharacter* Body = Cast<ACharacter>(GetPawn());
	UCharacterMovementComponent* Movement = Body ? Body->GetCharacterMovement() : nullptr;
	if (!Movement) return;
	Movement->bOrientRotationToMovement = bInFaceFocus ? false : bDefaultOrientToMovement;
	Movement->bUseControllerDesiredRotation = bInFaceFocus ? true : bDefaultUseControllerDesiredRotation;
}

void APDRangedEnemyController::LookAtActor(AActor* Actor)
{
	if (!IsValid(Actor)) { LookAlongMovement(); return; }
	if (GetFocusActor() != Actor) SetFocus(Actor, EAIFocusPriority::Gameplay);
	SetCombatRotation(true);
}

void APDRangedEnemyController::LookAtPoint(const FVector& Point)
{
	SetFocalPoint(Point, EAIFocusPriority::Gameplay);
	SetCombatRotation(true);
}

void APDRangedEnemyController::LookAlongMovement()
{
	ClearFocus(EAIFocusPriority::Gameplay);
	SetCombatRotation(false);
}

void APDRangedEnemyController::BeginHeadScan(const float AmplitudeDegrees)
{
	APDRangedEnemy* Enemy = GetEnemy();
	if (!HasAuthority() || !IsValid(Enemy)) return;
	bHeadScanActive = true;
	HeadScanAmplitude = AmplitudeDegrees;
	HeadScanStart = GetWorld()->GetTimeSeconds();
	HeadScanDirection = FMath::RandBool() ? 1.0f : -1.0f;
	Enemy->SetInvestigationScan(0.0f, true);
}

void APDRangedEnemyController::EndHeadScan()
{
	if (!bHeadScanActive) return;
	bHeadScanActive = false;
	if (APDRangedEnemy* Enemy = GetEnemy()) Enemy->SetInvestigationScan(0.0f, false);
}

void APDRangedEnemyController::UpdateHeadScan()
{
	APDRangedEnemy* Enemy = GetEnemy();
	if (!Enemy) return;
	// 일정한 진자처럼 보이지 않게 두 주기를 섞는다.
	const float Elapsed = static_cast<float>(GetWorld()->GetTimeSeconds() - HeadScanStart);
	const float Wave = 0.75f * FMath::Sin(Elapsed * 0.9f) + 0.25f * FMath::Sin(Elapsed * 2.3f + 1.0f);
	Enemy->SetInvestigationScan(HeadScanDirection * HeadScanAmplitude * Wave, true);
}

FAIRequestID APDRangedEnemyController::MoveToPoint(const FVector& Goal, const float AcceptanceRadius, const EPDRangedMovePace Pace)
{
	if (APDRangedEnemy* Enemy = GetEnemy()) Enemy->SetMovePace(Pace);
	FAIMoveRequest Request(Goal);
	Request.SetAcceptanceRadius(FMath::Max(10.0f, AcceptanceRadius));
	Request.SetUsePathfinding(true);
	Request.SetAllowPartialPath(false);
	Request.SetCanStrafe(true);
	Request.SetReachTestIncludesAgentRadius(false);
	FNavPathSharedPtr Path;
	const FPathFollowingRequestResult Result = MoveTo(Request, &Path);
	if (Result.Code == EPathFollowingRequestResult::RequestSuccessful)
	{
		// 다른 원거리 적이 자리를 고를 때 피하도록 가는 곳을 남긴다.
		MoveGoal = Goal;
		MoveGoalId = Result.MoveId;
		return Result.MoveId;
	}
	// 이미 도착해 있으면 성공이지만 진행 중인 이동은 없다(IsMoveActive가 거짓).
	if (Result.Code == EPathFollowingRequestResult::AlreadyAtGoal) return FAIRequestID::AnyRequest;
	return FAIRequestID::InvalidRequest;
}

bool APDRangedEnemyController::GetActiveMoveGoal(FVector& OutGoal) const
{
	if (!IsMoveActive(MoveGoalId)) return false;
	OutGoal = MoveGoal;
	return true;
}

bool APDRangedEnemyController::IsMoveActive(const FAIRequestID RequestID) const
{
	const UPathFollowingComponent* PathFollowing = GetPathFollowingComponent();
	return RequestID.IsValid() && PathFollowing && PathFollowing->GetStatus() != EPathFollowingStatus::Idle
		&& PathFollowing->GetCurrentRequestId() == RequestID;
}

// ---------------------------------------------------------------------------
// 조준

void APDRangedEnemyController::SetShotAim(const FVector& Point, const FRotator& Offset)
{
	bShotAimActive = true;
	ShotAimPoint = Point;
	ShotAimOffset = Offset;
}

void APDRangedEnemyController::ClearShotAim()
{
	bShotAimActive = false;
	ShotAimOffset = FRotator::ZeroRotator;
}

void APDRangedEnemyController::GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	Super::GetPlayerViewPoint(OutLocation, OutRotation);
	if (!bShotAimActive) return;
	// 사격 능력이 정한 조준점에 지금 흔들림을 더한다. 지각(눈 시점)은 바꾸지 않는다.
	OutRotation = (ShotAimPoint - OutLocation).Rotation() + ShotAimOffset;
}

FVector APDRangedEnemyController::GetFocalPointOnActor(const AActor* Actor) const
{
	if (Actor && Actor == CurrentTarget)
		return PDAIAim::GetPoint(*Actor, Situation.Threat.Get() == Actor ? Situation.FireLineBone : NAME_None);
	return Super::GetFocalPointOnActor(Actor);
}

// ---------------------------------------------------------------------------
// 디버그

FString APDRangedEnemyController::GetDebugSummary() const
{
	const UPDAIUtilityOption* Active = Brain->GetActiveOption();
	FString Threat = TEXT("no threat");
	if (Situation.bHasThreat)
	{
		const TCHAR* State = Situation.bThreatSpotted ? TEXT("spotted")
			: (Situation.ThreatState == EPDAIThreatState::Suspected ? TEXT("suspected") : TEXT("unseen"));
		Threat = FString::Printf(TEXT("%s aw %.2f conf %.2f err %.0f"), State, Situation.ThreatAwareness,
			Situation.ThreatConfidence, Situation.ThreatError);
	}
	const TCHAR* Cover = Situation.bInCover ? (Situation.bCoverNeedsCrouch ? TEXT(" | low cover") : TEXT(" | cover")) : TEXT("");
	const FString Side = Situation.bHasSideShooter
		? FString::Printf(TEXT(" | side %.0fm %.1fs ago"), Situation.SideShooterDistance / 100.0f, Situation.SinceSideShooterAttacked) : FString();
	return FString::Printf(TEXT("%s %s\n%s\nalert %.2f | %s%s%s"),
		Active ? *Active->GetDebugLabel() : TEXT("-"), Active ? *Active->GetDebugDetail() : TEXT(""),
		*Brain->DescribeScores(), Situation.AlertLevel, *Threat, Cover, *Side);
}

void APDRangedEnemyController::DrawDebug() const
{
	const APDRangedEnemy* Enemy = GetEnemy();
	UWorld* World = GetWorld();
	if (!Enemy || !World) return;
	const FVector Head = Enemy->GetActorLocation() + FVector(0.0f, 0.0f, 120.0f);
	const UPDAIUtilityOption* Active = Brain->GetActiveOption();
	FString Text = FString::Printf(TEXT("%s %s\n%s\nalert %.2f"),
		Active ? *Active->GetDebugLabel() : TEXT("-"), Active ? *Active->GetDebugDetail() : TEXT(""),
		*Brain->DescribeScores(), Situation.AlertLevel);
	DrawDebugString(World, Head, Text, nullptr, FColor::White, 0.0f, true, 1.0f);
	for (const FPDAIThreatRecord& Record : ThreatMemory->GetRecords())
	{
		if (Record.InfoTime < 0.0 && !Record.IsSpotted()) continue;
		const FVector Location = ThreatMemory->GetEstimatedLocation(Record);
		const FColor Color = Record.IsSpotted() ? FColor::Red : (Record.State == EPDAIThreatState::Suspected ? FColor::Yellow : FColor::Orange);
		const float Error = FMath::Max(30.0f, ThreatMemory->GetLocationError(Record));
		DrawDebugCircle(World, Location + FVector(0, 0, 5), Error, 32, Color, false, 0.0f, 0, 3.0f, FVector(1, 0, 0), FVector(0, 1, 0), false);
		DrawDebugLine(World, Head, Location, Color, false, 0.0f, 0, 1.0f);
		DrawDebugString(World, Location + FVector(0, 0, 40), FString::Printf(TEXT("aw %.2f conf %.2f"),
			Record.Awareness, ThreatMemory->GetConfidence(Record)), nullptr, Color, 0.0f, true, 0.9f);
	}
	if (FireOrder.Mode == EPDRangedFireMode::Ambush || FireOrder.Mode == EPDRangedFireMode::Suppress)
	{
		DrawDebugSphere(World, FireOrder.AimPoint, 20.0f, 8, FColor::Cyan, false, 0.0f);
	}
}
