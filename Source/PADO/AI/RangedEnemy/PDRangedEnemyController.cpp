#include "PDRangedEnemyController.h"
#include "PDRangedEnemy.h"
#include "PDAICoverPoint.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"

namespace
{
	const UPDAimLineTraceTargeting* GetHeldShotTargeting(const APDRangedEnemy& Enemy)
	{
		const UPDHeldItemComponent* HeldItems = Enemy.GetHeldItemComponent();
		const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
		const UPDItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
		const UPDFireActionDefinition* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
		return Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	}

	ECollisionChannel GetHeldShotChannel(const APDRangedEnemy& Enemy)
	{
		const UPDAimLineTraceTargeting* Targeting = GetHeldShotTargeting(Enemy);
		return Targeting ? UEngineTypes::ConvertToCollisionChannel(Targeting->ShotTraceChannel.GetValue())
			: PDCollisionChannel::Weapon;
	}
}

APDRangedEnemyController::APDRangedEnemyController()
{
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &APDRangedEnemyController::OnTargetPerceptionUpdated);
}

void APDRangedEnemyController::SetShotSpread(const float HalfAngleDegrees)
{
	WarningShotTarget.Reset();
	ShotSpreadHalfAngle = FMath::Clamp(HalfAngleDegrees, 0.0f, 45.0f);
}

void APDRangedEnemyController::SetWarningShotAim(AActor* Target, const float MissAngleDegrees, const float ClearanceCm)
{
	ShotSpreadHalfAngle = 0.0f;
	WarningShotTarget = Target;
	WarningShotMissAngle = FMath::Clamp(MissAngleDegrees, 0.0f, 89.0f);
	WarningShotClearance = FMath::Max(0.0f, ClearanceCm);
}

void APDRangedEnemyController::ClearShotAim()
{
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
	if (ShotSpreadHalfAngle > 0.0f)
	{
		// 판정마다 새로 뽑는다. 무기 자체의 퍼짐은 이 방향 위에 한 번 더 적용된다.
		OutRotation = FMath::VRandCone(OutRotation.Vector(), FMath::DegreesToRadians(ShotSpreadHalfAngle)).Rotation();
	}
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
	CoverQueryID = INDEX_NONE;
	CoverQueryTarget.Reset();
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	EndInvestigationScan();
	EndCombatFocus();
	Super::EndPlay(EndPlayReason);
}

bool APDRangedEnemyController::HasSelectedCover() const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	return Enemy && !Enemy->IsCoverFallbackActive() && CoverSearchStatus == EPDAICoverSearchStatus::Ready
		&& IsValid(CurrentTarget);
}

bool APDRangedEnemyController::IsReachable(const FVector& From, const FVector& To) const
{
	const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), From, To, GetPawn());
	return IsValid(Path) && Path->IsValid() && !Path->IsPartial();
}

bool APDRangedEnemyController::IsHiddenFromTarget(const FVector& Hide, AActor* Target) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy || !IsValid(Target)) return false;
	float Radius, HalfHeight;
	Enemy->GetSimpleCollisionCylinder(Radius, HalfHeight);
	FVector ThreatEye;
	FRotator ThreatRotation;
	Target->GetActorEyesViewPoint(ThreatEye, ThreatRotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAICoverHide), false);
	Params.AddIgnoredActor(Enemy);
	Params.AddIgnoredActor(Target);
	if (const UPDHeldItemComponent* HeldItems = Enemy->GetHeldItemComponent())
	{
		if (const APDWorldItemActor* Item = HeldItems->GetHeldItem()) Params.AddIgnoredActor(Item);
	}
	// NavMesh 위치는 발밑이다. 캡슐 중심을 기준으로 몸통과 머리 높이를 만든다.
	const FVector Body = Hide + FVector(0, 0, HalfHeight);
	const FVector Head = Hide + FVector(0, 0, HalfHeight * 1.8f);
	const ECollisionChannel ShotChannel = GetHeldShotChannel(*Enemy);
	return GetWorld()->LineTraceTestByChannel(ThreatEye, Body, ShotChannel, Params)
		&& GetWorld()->LineTraceTestByChannel(ThreatEye, Head, ShotChannel, Params);
}

bool APDRangedEnemyController::HasFireLine(const FVector& Fire, AActor* Target) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy || !IsValid(Target)) return false;
	FVector Eye;
	FRotator Rotation;
	Enemy->GetActorEyesViewPoint(Eye, Rotation);
	float Radius, HalfHeight;
	Enemy->GetSimpleCollisionCylinder(Radius, HalfHeight);
	const FVector ExpectedActorLocation = Fire + FVector(0, 0, HalfHeight);
	FVector TargetEye;
	Target->GetActorEyesViewPoint(TargetEye, Rotation);
	const FRotator ExpectedAim = (TargetEye - ExpectedActorLocation).Rotation();
	FVector Origin = Fire + FVector(0, 0, HalfHeight + Eye.Z - Enemy->GetActorLocation().Z);
	const UPDAimLineTraceTargeting* Targeting = GetHeldShotTargeting(*Enemy);
	if (Targeting)
	{
		const EPDAimTraceOrigin* Override = Targeting->OriginByAimState.Find(EPDAimState::Shouldered);
		const EPDAimTraceOrigin TraceOrigin = Override ? *Override : Targeting->TraceOrigin;
		if (TraceOrigin == EPDAimTraceOrigin::SourceActor)
		{
			Origin = ExpectedActorLocation;
		}
		else if (TraceOrigin == EPDAimTraceOrigin::ItemSocket)
		{
			const UPDHeldItemComponent* HeldItems = Enemy->GetHeldItemComponent();
			const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
			const UMeshComponent* Mesh = IsValid(Item) ? Item->GetItemMesh() : nullptr;
			if (Mesh && Mesh->DoesSocketExist(Targeting->ItemSocketName))
			{
				const FVector LocalMuzzle = Enemy->GetActorTransform().InverseTransformPosition(
					Mesh->GetSocketLocation(Targeting->ItemSocketName));
				const FTransform ExpectedTransform(FRotator(0, ExpectedAim.Yaw, 0),
					ExpectedActorLocation, Enemy->GetActorScale3D());
				Origin = ExpectedTransform.TransformPosition(LocalMuzzle);
			}
		}
		Origin += ExpectedAim.RotateVector(Targeting->OriginOffset);
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAICoverFire), false);
	Params.AddIgnoredActor(Enemy);
	Params.AddIgnoredActor(Target);
	if (const UPDHeldItemComponent* HeldItems = Enemy->GetHeldItemComponent())
	{
		if (const APDWorldItemActor* Item = HeldItems->GetHeldItem()) Params.AddIgnoredActor(Item);
	}
	return !GetWorld()->LineTraceTestByChannel(Origin, TargetEye, GetHeldShotChannel(*Enemy), Params);
}

bool APDRangedEnemyController::TrySelectCoverPair(const FVector& HideCandidate, AActor* Target,
	FVector& OutHide, FVector& OutFire) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || !IsValid(Target) ||
		FVector::DistSquared2D(Enemy->GetActorLocation(), HideCandidate) > FMath::Square(MaxCoverDistanceCm)) return false;
	FNavLocation HideNav;
	if (!Nav->ProjectPointToNavigation(HideCandidate, HideNav, FVector(60, 60, 100)) ||
		FVector::DistSquared2D(HideCandidate, HideNav.Location) > FMath::Square(80.0f) ||
		!IsHiddenFromTarget(HideNav.Location, Target) || !IsReachable(Enemy->GetActorLocation(), HideNav.Location)) return false;
	const FVector TowardTarget = (Target->GetActorLocation() - HideNav.Location).GetSafeNormal2D();
	if (TowardTarget.IsNearlyZero()) return false;
	const FVector Side(-TowardTarget.Y, TowardTarget.X, 0);
	for (const float Sign : {1.0f, -1.0f})
	{
		for (const float Scale : {1.0f, 1.5f})
		{
			FNavLocation FireNav;
			const FVector Trial = HideNav.Location + Side * Sign * FireSideStepCm * Scale;
			if (!Nav->ProjectPointToNavigation(Trial, FireNav, FVector(60, 60, 100)) ||
				FVector::DistSquared2D(Trial, FireNav.Location) > FMath::Square(80.0f) ||
				!HasFireLine(FireNav.Location, Target) || !IsReachable(HideNav.Location, FireNav.Location)) continue;
			OutHide = HideNav.Location;
			OutFire = FireNav.Location;
			return true;
		}
	}
	return false;
}

void APDRangedEnemyController::StartCoverSearch(AActor* Target)
{
	CoverQueryID = INDEX_NONE;
	CoverQueryTarget = Target;
	CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	CoverHideLocation = CoverFireLocation = FVector::ZeroVector;
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !Enemy || !Enemy->IsAlive() || !IsValid(Target)) return;
	if (const APDAICoverPoint* Manual = Enemy->GetCoverPoint())
	{
		FNavLocation Hide, Fire;
		UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
		if (Nav && Nav->ProjectPointToNavigation(Manual->GetHideLocation(), Hide, FVector(60, 60, 100)) &&
			Nav->ProjectPointToNavigation(Manual->GetFireLocation(), Fire, FVector(60, 60, 100)) &&
			FVector::DistSquared2D(Hide.Location, Manual->GetHideLocation()) <= FMath::Square(80.0f) &&
			FVector::DistSquared2D(Fire.Location, Manual->GetFireLocation()) <= FMath::Square(80.0f) &&
			IsHiddenFromTarget(Hide.Location, Target) && HasFireLine(Fire.Location, Target) &&
			IsReachable(Enemy->GetActorLocation(), Hide.Location) && IsReachable(Hide.Location, Fire.Location))
		{
			CoverHideLocation = Hide.Location;
			CoverFireLocation = Fire.Location;
			CoverSearchStatus = EPDAICoverSearchStatus::Ready;
			return;
		}
	}
	if (!CoverQuery) return;
	CoverSearchStatus = EPDAICoverSearchStatus::Searching;
	FEnvQueryRequest Request(CoverQuery, this);
	CoverQueryID = Request.Execute(EEnvQueryRunMode::AllMatching, this, &APDRangedEnemyController::OnCoverQueryFinished);
	if (CoverQueryID == INDEX_NONE) CoverSearchStatus = EPDAICoverSearchStatus::Failed;
}

void APDRangedEnemyController::OnCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result)
{
	if (!Result.IsValid() || Result->QueryID != CoverQueryID || CoverSearchStatus != EPDAICoverSearchStatus::Searching ||
		!IsValid(CurrentTarget) || CurrentTarget.Get() != CoverQueryTarget.Get()) return;
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy || !Enemy->IsAlive()) return;
	CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	if (Result->IsSuccessful())
	{
		TArray<FVector> Candidates;
		Result->GetAllAsLocations(Candidates);
		const int32 Count = FMath::Min(Candidates.Num(), MaxCoverCandidates);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (TrySelectCoverPair(Candidates[Index], CurrentTarget, CoverHideLocation, CoverFireLocation))
			{
				CoverSearchStatus = EPDAICoverSearchStatus::Ready;
				break;
			}
		}
	}
	OnDecisionChanged.Broadcast();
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
	ACharacter* EnemyCharacter = Cast<ACharacter>(GetPawn());
	UCharacterMovementComponent* Movement = EnemyCharacter ? EnemyCharacter->GetCharacterMovement() : nullptr;
	if (!Movement) return;

	bPreviousOrientRotationToMovement = Movement->bOrientRotationToMovement;
	bPreviousUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
	bCombatFocusActive = true;
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(EnemyCharacter))
	{
		Enemy->SetCombatAiming(true);
	}
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = true;
	SetFocus(CurrentTarget.Get());
}

void APDRangedEnemyController::BeginInvestigationScan()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || bCombatFocusActive) return;
	InvestigationScanStartTime = GetWorld()->GetTimeSeconds();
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
	Enemy->SetInvestigationScan(45.0f * FMath::Sin(ElapsedSeconds), true);
}

void APDRangedEnemyController::EndCombatFocus()
{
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
	if (!GetPawn()) return;
	TArray<AActor*> SeenActors;
	Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), SeenActors);

	AActor* BestActive = nullptr;
	AActor* BestDowned = nullptr;
	float ActiveDistance = TNumericLimits<float>::Max();
	float DownedDistance = TNumericLimits<float>::Max();
	for (AActor* Candidate : SeenActors)
	{
		const APDCharacterBase* CandidateCharacter = Cast<APDCharacterBase>(Candidate);
		const UPDHealthComponent* CandidateHealth = CandidateCharacter ? CandidateCharacter->GetHealthComponent() : nullptr;
		if (!IsHostile(Candidate) || (CandidateHealth && CandidateHealth->IsDead())) continue;
		const float Distance = FVector::DistSquared(GetPawn()->GetActorLocation(), Candidate->GetActorLocation());
		if (CandidateHealth && !CandidateHealth->IsAlive())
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
	const bool bLostSightOfTarget = IsValid(CurrentTarget) && !SeenActors.Contains(CurrentTarget.Get());
	if (NewTarget)
	{
		// 시야 안에서 선택한 표적의 위치만 기록한다. 시야 상실 후 위치는 갱신하지 않는다.
		LastSeenLocation = NewTarget->GetActorLocation();
		bHasLastSeenLocationToInvestigate = false;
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
		if (Enemy && Enemy->IsCoverHoldActive() && !(TargetHealth && TargetHealth->IsDead()))
		{
			NewTarget = CurrentTarget;
		}
	}
	if (CurrentTarget != NewTarget)
	{
		if (bLostSightOfTarget && !NewTarget)
		{
			bHasLastSeenLocationToInvestigate = true;
			NoiseRevisionAtSightLoss = NoiseRevision;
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
}

void APDRangedEnemyController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!HasAuthority() || !GetPawn()) return;
	if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>() && Stimulus.WasSuccessfullySensed() && IsHostile(Actor))
	{
		InvestigateLocation = Stimulus.StimulusLocation;
		bHasNoiseToInvestigate = true;
		++NoiseRevision;
		OnDecisionChanged.Broadcast();
	}
	SelectVisibleTarget();
}

void APDRangedEnemyController::ClearInvestigateNoise()
{
	EndInvestigationScan();
	bHasNoiseToInvestigate = false;
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::ClearLastSeenInvestigation()
{
	EndInvestigationScan();
	if (!bHasLastSeenLocationToInvestigate) return;
	bHasLastSeenLocationToInvestigate = false;
	// 교전 이전에 남은 소리 조사만 버려 이전 목적지로 되돌아가지 않는다.
	if (NoiseRevision == NoiseRevisionAtSightLoss)
	{
		bHasNoiseToInvestigate = false;
	}
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::RecordHitDirection(AActor* Attacker)
{
	if (!HasAuthority() || !IsValid(GetPawn()) || !IsValid(Attacker) ||
		!IsHostile(Attacker) || HasVisibleTarget()) return;
	HitDirectionLocation = Attacker->GetActorLocation();
	if (FVector::DistSquared2D(GetPawn()->GetActorLocation(), HitDirectionLocation) < 1.0f) return;
	bHasHitDirectionToInvestigate = true;
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::ClearHitDirectionInvestigation()
{
	if (!HasAuthority()) return;
	EndInvestigationScan();
	bHasHitDirectionToInvestigate = false;
	HitDirectionLocation = FVector::ZeroVector;
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::OnControlledEnemyDied(AActor* Killer)
{
	CoverQueryID = INDEX_NONE;
	CoverSearchStatus = EPDAICoverSearchStatus::Idle;
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	EndInvestigationScan();
	EndCombatFocus();
	CurrentTarget = nullptr;
	bHasLastSeenLocationToInvestigate = false;
	bHasHitDirectionToInvestigate = false;
	bHasNoiseToInvestigate = false;
	StopMovement();
	StateTreeAI->StopLogic(TEXT("Enemy died"));
}
