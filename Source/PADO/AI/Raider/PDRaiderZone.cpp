#include "PDRaiderZone.h"

#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/Noise/PDNoiseMessage.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/AI/Zombie/Hearing/PDZombieHearingSubsystem.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Core/PDViewPoint.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PDRaiderFlameAbility.h"
#include "PDRaiderStatsComponent.h"
#include "PDRaiderStatsData.h"
#include "PDRaiderTerritoryController.h"
#include "AIController.h"
#include "Components/MeshComponent.h"
#include "Components/SphereComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDRaider, Log, All);

namespace PDRaiderZoneRules
{
	/** 피해를 준 쪽(컨트롤러·폰·투사체)을 폰으로 바꾼다. */
	APawn* ResolveAttacker(AActor* DamageSource)
	{
		if (const AController* Controller = Cast<AController>(DamageSource)) return Controller->GetPawn();
		if (APawn* Pawn = Cast<APawn>(DamageSource)) return Pawn;
		return DamageSource ? DamageSource->GetInstigator() : nullptr;
	}
}

APDRaiderZone::APDRaiderZone()
{
	PrimaryActorTick.bCanEverTick = false;
	Area = CreateDefaultSubobject<USphereComponent>(TEXT("Area"));
	SetRootComponent(Area);
	WarningArea = CreateDefaultSubobject<USphereComponent>(TEXT("WarningArea"));
	WarningArea->SetupAttachment(Area);
	// 범위 표시용이다. 충돌·내비에 영향을 주지 않고 게임 화면에 보이지 않는다.
	for (USphereComponent* Sphere : {Area.Get(), WarningArea.Get()})
	{
		Sphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Sphere->SetGenerateOverlapEvents(false);
		Sphere->SetCanEverAffectNavigation(false);
		Sphere->SetHiddenInGame(true);
	}
	Area->ShapeColor = FColor(255, 110, 0);
	WarningArea->ShapeColor = FColor(255, 220, 0);
	Area->InitSphereRadius(ZoneRadius);
	WarningArea->InitSphereRadius(ZoneRadius + WarningBand);
}

void APDRaiderZone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Area->SetSphereRadius(ZoneRadius);
	WarningArea->SetSphereRadius(ZoneRadius + WarningBand);
}

void APDRaiderZone::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority()) return;
	RegisterRaidersInZone();
	if (UGameplayMessageSubsystem::HasInstance(this))
	{
		GunfireListener = UGameplayMessageSubsystem::Get(this).RegisterListener(
			TAG_PD_Message_AI_Noise, this, &ThisClass::HandleGunfire);
	}
	GetWorldTimerManager().SetTimer(RefreshTimer, this, &ThisClass::Refresh, RefreshInterval, true);
}

void APDRaiderZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(RefreshTimer);
	if (GunfireListener.IsValid()) GunfireListener.Unregister();
	for (const FRaiderEntry& Entry : Raiders)
	{
		if (APDRangedEnemy* Raider = Entry.Raider.Get()) Raider->OnEnemyDamaged.RemoveDynamic(this, &ThisClass::HandleRaiderDamaged);
	}
	Raiders.Reset();
	Engaged.Reset();
	Super::EndPlay(EndPlayReason);
}

bool APDRaiderZone::IsHostileForRaider(AController* Controller, AActor* Candidate)
{
	if (const APDRaiderTerritoryController* Raider = Cast<APDRaiderTerritoryController>(Controller))
	{
		return Raider->IsHostile_Implementation(Candidate);
	}
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	if (!CandidatePawn || !CandidatePawn->IsPlayerControlled()) return false;
	APDRaiderZone* Zone = Controller ? FindZoneForPawn(Controller->GetPawn()) : nullptr;
	// 기존 컨트롤러는 경고대·교전 유지 거리 규칙을 쓴다.
	return !Zone || Zone->CheckHostile(*Candidate);
}

APDRaiderZone* APDRaiderZone::FindZoneForPawn(const APawn* Pawn)
{
	if (!Pawn || !Pawn->GetWorld()) return nullptr;
	if (const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(Pawn))
	{
		if (APDRaiderZone* Assigned = Raider->GetAssignedRaiderZone()) return Assigned;
	}
	for (TActorIterator<APDRaiderZone> It(Pawn->GetWorld()); It; ++It)
	{
		if (It->HasRaider(Pawn)) return *It;
	}
	return nullptr;
}

bool APDRaiderZone::ShouldEngageAt(const float Distance, const float InZoneRadius, const float InWarningBand)
{
	return Distance <= InZoneRadius + InWarningBand;
}

bool APDRaiderZone::ShouldKeepAt(const float Distance, const float InZoneRadius, const float InKeepDistance)
{
	return Distance <= InZoneRadius + InKeepDistance;
}

bool APDRaiderZone::CheckHostile(const AActor& Candidate)
{
	return CheckHostileAt(Candidate, GetWorld()->GetTimeSeconds());
}

bool APDRaiderZone::CheckHostileAt(const AActor& Candidate, const double Now)
{
	const float Distance = FVector::Dist2D(GetActorLocation(), Candidate.GetActorLocation());
	if (ShouldEngageAt(Distance, ZoneRadius, WarningBand))
	{
		if (!Engaged.Contains(&Candidate)) UE_LOG(LogPDRaider, Verbose, TEXT("%s engages %s (entered, %.0f cm)"), *GetName(), *Candidate.GetName(), Distance);
		Engaged.Add(&Candidate, Now);
		return true;
	}
	double* LastInRange = Engaged.Find(&Candidate);
	if (!LastInRange || !ShouldKeepAt(Distance, ZoneRadius, EngageKeepDistance)) return false;
	*LastInRange = Now;
	return true;
}

void APDRaiderZone::Engage(const AActor& Candidate)
{
	EngageAt(Candidate, GetWorld()->GetTimeSeconds());
}

void APDRaiderZone::EngageAt(const AActor& Candidate, const double Now)
{
	if (!Engaged.Contains(&Candidate)) UE_LOG(LogPDRaider, Verbose, TEXT("%s engages %s (attacked)"), *GetName(), *Candidate.GetName());
	Engaged.Add(&Candidate, Now);
}

bool APDRaiderZone::IsEngaged(const AActor& Candidate) const
{
	return Engaged.Contains(&Candidate);
}

bool APDRaiderZone::IsEngagedWithinKeepDistance(const AActor& Candidate) const
{
	return Engaged.Contains(&Candidate) &&
		ShouldKeepAt(FVector::Dist2D(GetActorLocation(), Candidate.GetActorLocation()), ZoneRadius, EngageKeepDistance);
}

int32 APDRaiderZone::GetBoundarySlot(const APawn& Raider, const APawn& Attacker, int32& OutCount) const
{
	// 사수 방향을 기준으로 지금 서 있는 각도 순서대로 자리를 준다(경로가 서로 엇갈리지 않게).
	const FVector Center = GetActorLocation();
	const FVector Forward = (Attacker.GetActorLocation() - Center).GetSafeNormal2D();
	TArray<TPair<float, const APawn*>> Guards;
	for (const FRaiderEntry& Entry : Raiders)
	{
		const APDRangedEnemy* Other = Entry.Raider.Get();
		const APDRaiderTerritoryController* AI = Other ? Cast<APDRaiderTerritoryController>(Other->GetController()) : nullptr;
		if (!AI || !Other->IsAlive() || (Other != &Raider && AI->GetBoundaryAttacker() != &Attacker)) continue;
		const FVector Offset = (Other->GetActorLocation() - Center).GetSafeNormal2D();
		Guards.Emplace(FMath::Atan2(FVector::CrossProduct(Forward, Offset).Z, FVector::DotProduct(Forward, Offset)), Other);
	}
	Guards.Sort([](const TPair<float, const APawn*>& A, const TPair<float, const APawn*>& B) { return A.Key < B.Key; });
	OutCount = FMath::Max(1, Guards.Num());
	return FMath::Max(0, Guards.IndexOfByPredicate([&Raider](const TPair<float, const APawn*>& Guard) { return Guard.Value == &Raider; }));
}

bool APDRaiderZone::HasActiveEngagement() const
{
	for (const TPair<TWeakObjectPtr<const AActor>, double>& Pair : Engaged)
	{
		const AActor* Target = Pair.Key.Get();
		if (Target && ShouldKeepAt(FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()), ZoneRadius, EngageKeepDistance)) return true;
	}
	return false;
}

bool APDRaiderZone::HasRaider(const APawn* Pawn) const
{
	return Pawn && Raiders.ContainsByPredicate([Pawn](const FRaiderEntry& Entry) { return Entry.Raider.Get() == Pawn; });
}

bool APDRaiderZone::GetHomeForPawn(const APawn* Pawn, FVector& OutHome) const
{
	if (!Pawn) return false;
	const FRaiderEntry* Entry = Raiders.FindByPredicate([Pawn](const FRaiderEntry& Raider) { return Raider.Raider.Get() == Pawn; });
	if (!Entry) return false;
	OutHome = Entry->Home;
	return true;
}

bool APDRaiderZone::ContainsLocation(const FVector& Location, const float Margin) const
{
	return FVector::Dist2D(GetActorLocation(), Location) <= ZoneRadius + Margin;
}

void APDRaiderZone::ExpireEngagements(const double Now)
{
	for (auto It = Engaged.CreateIterator(); It; ++It)
	{
		const AActor* Target = It.Key().Get();
		if (!Target)
		{
			It.RemoveCurrent();
			continue;
		}
		// 유지 거리 안이면 보이지 않아도 교전을 이어 간다. 밖에서 해제 시간이 지나면 푼다.
		if (ShouldKeepAt(FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()), ZoneRadius, EngageKeepDistance))
		{
			It.Value() = Now;
		}
		else if (Now - It.Value() > DisengageSeconds)
		{
			UE_LOG(LogPDRaider, Verbose, TEXT("%s disengages %s"), *GetName(), *Target->GetName());
			It.RemoveCurrent();
		}
	}
}

void APDRaiderZone::RegisterRaidersInZone()
{
	Raiders.RemoveAll([](const FRaiderEntry& Entry) { return !Entry.Raider.IsValid(); });
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Raider = *It;
		const APDRaiderZone* Assigned = Raider->GetAssignedRaiderZone();
		if (Assigned ? Assigned != this : !bRegisterRaidersByLocation) continue;
		if (HasRaider(Raider) || !ContainsLocation(Raider->GetActorLocation())) continue;
		// 약탈자만 등록한다. 지나가던 바스타티야 원거리 적(다른 담당의 적)은 이 구역의 규칙을 따르지 않는다.
		if (!Raider->FindComponentByClass<UPDRaiderStatsComponent>() &&
			!Cast<APDRaiderTerritoryController>(Raider->GetController())) continue;
		// 구역이 겹치면 한 구역에만 속한다: 이미 다른 구역에 있거나, 중심이 더 가까운 다른 구역이 받는다.
		bool bBelongsElsewhere = false;
		const float MyDistance = FVector::DistSquared2D(GetActorLocation(), Raider->GetActorLocation());
		for (TActorIterator<APDRaiderZone> ZoneIt(GetWorld()); ZoneIt; ++ZoneIt)
		{
			const APDRaiderZone* Other = *ZoneIt;
			if (Other == this) continue;
			if (Other->HasRaider(Raider) || (Other->ContainsLocation(Raider->GetActorLocation()) &&
				FVector::DistSquared2D(Other->GetActorLocation(), Raider->GetActorLocation()) < MyDistance))
			{
				bBelongsElsewhere = true;
				break;
			}
		}
		if (bBelongsElsewhere) continue;
		FRaiderEntry& Entry = Raiders.AddDefaulted_GetRef();
		Entry.Raider = Raider;
		Entry.Home = Raider->GetActorLocation();
		Raider->OnEnemyDamaged.AddUniqueDynamic(this, &ThisClass::HandleRaiderDamaged);
		UE_LOG(LogPDRaider, Verbose, TEXT("%s registered raider %s"), *GetName(), *Raider->GetName());
	}
}

void APDRaiderZone::Refresh()
{
	RegisterRaidersInZone();
	const double Now = GetWorld()->GetTimeSeconds();
	ExpireEngagements(Now);
	const bool bLegacyEngagement = HasActiveEngagement();
	for (FRaiderEntry& Entry : Raiders)
	{
		const APDRangedEnemy* Raider = Entry.Raider.Get();
		if (!Raider || !Raider->IsAlive()) continue;
		if (bLegacyEngagement && !Cast<APDRaiderTerritoryController>(Raider->GetController())) continue;
		TrimInvestigation(*Raider);
		ReturnIfOutside(Entry, Now);
	}
}

void APDRaiderZone::ReturnIfOutside(FRaiderEntry& Entry, const double Now)
{
	APDRangedEnemy* Raider = Entry.Raider.Get();
	if (!Raider || ContainsLocation(Raider->GetActorLocation(), ReturnMargin) || Now < Entry.NextReturnTime) return;
	AAIController* Controller = Cast<AAIController>(Raider->GetController());
	if (!Controller) return;
	Entry.NextReturnTime = Now + ReturnRetrySeconds;
	const EPathFollowingRequestResult::Type Result = Controller->MoveToLocation(Entry.Home, ReturnAcceptanceRadius);
	UE_LOG(LogPDRaider, Verbose, TEXT("%s returns %s home (%.0f cm out, result %d)"), *GetName(), *Raider->GetName(),
		FVector::Dist2D(GetActorLocation(), Raider->GetActorLocation()) - ZoneRadius, static_cast<int32>(Result));
}

void APDRaiderZone::TrimInvestigation(const APDRangedEnemy& Raider) const
{
	const AController* Controller = Raider.GetController();
	UPDAITargetSensingComponent* Sensing = Controller ? Controller->FindComponentByClass<UPDAITargetSensingComponent>() : nullptr;
	if (!Sensing) return;
	if (Sensing->HasLastSeenLocation() && !ContainsLocation(Sensing->GetLastSeenLocation())) Sensing->ClearLastSeen();
	if (Sensing->HasNoise() && !ContainsLocation(Sensing->GetNoiseLocation())) Sensing->ClearNoise();
}

void APDRaiderZone::HandleRaiderDamaged(AActor* DamageSource, float AppliedDamage)
{
	// 약탈자를 공격한 플레이어·좀비는 구역 밖에 있어도 교전 대상으로 기록한다(유지 거리 안에서는 계속 공격).
	APawn* Attacker = PDRaiderZoneRules::ResolveAttacker(DamageSource);
	if (Attacker && (Attacker->IsPlayerControlled() || Attacker->IsA<APDZombie>())) Engage(*Attacker);
	// 구역 안에서 약탈자를 공격한 플레이어는 구역의 모든 약탈자가 상대한다(밖에서의 공격은 근처 인원만 경계 방어).
	if (Attacker && Attacker->IsPlayerControlled() && ContainsLocation(Attacker->GetActorLocation())) AlertAllRaiders(*Attacker);
}

void APDRaiderZone::GatherNearbySupport(const APDRangedEnemy& ThreatenedRaider,
	TSet<APDRaiderTerritoryController*>& OutControllers) const
{
	if (NearbySupportRadius <= 0.0f) return;
	const FVector Origin = ThreatenedRaider.GetActorLocation();
	const float RadiusSquared = FMath::Square(NearbySupportRadius);
	for (const FRaiderEntry& Entry : Raiders)
	{
		APDRangedEnemy* Raider = Entry.Raider.Get();
		if (!Raider || Raider == &ThreatenedRaider || !Raider->IsAlive() ||
			FVector::DistSquared(Raider->GetActorLocation(), Origin) > RadiusSquared) continue;
		if (APDRaiderTerritoryController* Controller = Cast<APDRaiderTerritoryController>(Raider->GetController()))
		{
			OutControllers.Add(Controller);
		}
	}
}

void APDRaiderZone::AlertNearbyRaiders(APawn& Shooter, const APDRangedEnemy& ThreatenedRaider) const
{
	if (!HasAuthority() || !Shooter.IsPlayerControlled() || !HasRaider(&ThreatenedRaider) ||
		ContainsLocation(Shooter.GetActorLocation())) return;
	if (TryCallBossBackup(ThreatenedRaider, Shooter)) return;
	TSet<APDRaiderTerritoryController*> Support;
	GatherNearbySupport(ThreatenedRaider, Support);
	for (APDRaiderTerritoryController* Controller : Support)
	{
		Controller->PursueUnderFire(Shooter);
	}
}

void APDRaiderZone::HandleGunfire(FGameplayTag Channel, const FPDNoiseMessage& Message)
{
	static const FName GunshotTag(TEXT("Gunshot"));
	APawn* Shooter = Cast<APawn>(Message.Instigator);
	if (Message.NoiseTag != GunshotTag || !Shooter || !Shooter->IsPlayerControlled()) return;

	// As with zombie near misses, rebuild the shot on the server from the shooter's view, following the real
	// gun rules (UPDAimLineTraceTargeting): aim point from the view, then the shot from the muzzle when the gun
	// fires from its muzzle socket, so a wall right in front of the muzzle stops it. A gunshot into open air
	// that passes no raider remains an investigation cue only.
	FVector Origin;
	FRotator Direction;
	PDViewPoint::GetActorViewPoint(*Shooter, Origin, Direction);
	const UPDHeldItemComponent* HeldItems = Shooter->FindComponentByClass<UPDHeldItemComponent>();
	const APDWorldItemActor* Weapon = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDAbilitySourceComponent* WeaponSource = Weapon ? Weapon->GetAbilitySourceComponent() : nullptr;
	const UPDFireActionDefinition* Fire = WeaponSource ? Cast<UPDFireActionDefinition>(WeaponSource->GetActionDefinition()) : nullptr;
	const UPDAimLineTraceTargeting* Trace = Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	const float ShotDistance = Trace ? Trace->TraceDistance : PDZombieHearingRules::ShotTraceDistance;
	const ECollisionChannel ChannelToTrace = Trace ? UEngineTypes::ConvertToCollisionChannel(Trace->ShotTraceChannel.GetValue()) :
		PDCollisionChannel::Weapon;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PDRaiderNearImpact), true);
	PDTargetingCollision::AddIgnoredSourceActors(Query, *Shooter, WeaponSource);
	FHitResult Hit;
	const FVector ViewEnd = Origin + Direction.Vector() * ShotDistance;
	FVector Impact = GetWorld()->LineTraceSingleByChannel(Hit, Origin, ViewEnd, ChannelToTrace, Query) ? Hit.ImpactPoint : ViewEnd;
	FVector ShotStart = Origin;
	if (Trace && Weapon)
	{
		EPDAimTraceOrigin OriginMode = Trace->TraceOrigin;
		if (const IPDAimStateProvider* Aim = Cast<IPDAimStateProvider>(Shooter))
		{
			if (const EPDAimTraceOrigin* Override = Trace->OriginByAimState.Find(Aim->GetAimState())) OriginMode = *Override;
		}
		const UMeshComponent* ItemMesh = Weapon->GetItemMesh();
		if (OriginMode == EPDAimTraceOrigin::ItemSocket && ItemMesh && ItemMesh->DoesSocketExist(Trace->ItemSocketName))
		{
			const FVector Muzzle = ItemMesh->GetSocketLocation(Trace->ItemSocketName);
			// Pressed against the target the muzzle is past the aim point; the gun then fires from the view too.
			if (FVector::DotProduct(Impact - Muzzle, Direction.Vector()) > 0.0f)
			{
				ShotStart = Muzzle;
				FHitResult MuzzleHit;
				if (GetWorld()->LineTraceSingleByChannel(MuzzleHit, Muzzle, Impact + (Impact - Muzzle).GetSafeNormal() * 10.0f,
					ChannelToTrace, Query)) Impact = MuzzleHit.ImpactPoint;
			}
		}
	}
	// Spread (shotgun pellets, hip fire, moving) lands shots off the center line: widen the near range with distance.
	const float SpreadTan = Trace ? FMath::Tan(FMath::DegreesToRadians(Trace->GetSpreadHalfAngleDegrees(Shooter))) : 0.0f;
	const float ShotLength = FVector::Dist(ShotStart, Impact);
	if (FMath::PointDistToSegment(GetActorLocation(), ShotStart, Impact) > ZoneRadius + NearImpactRange + ShotLength * SpreadTan) return;
	const auto IsNearShot = [&](const FVector& Location)
	{
		// Near the impact point, or near the path the shot flew along (a shot whizzing past also counts).
		const FVector Closest = FMath::ClosestPointOnSegment(Location, ShotStart, Impact);
		const float Along = FVector::Dist(ShotStart, Closest);
		return FVector::Dist(Location, Closest) <= NearImpactRange + Along * SpreadTan ||
			FVector::Dist(Location, Impact) <= NearImpactRange + ShotLength * SpreadTan;
	};

	const bool bExternalShot = !ContainsLocation(Shooter->GetActorLocation());
	TSet<APDRaiderTerritoryController*> Responders;
	for (const FRaiderEntry& Entry : Raiders)
	{
		APDRangedEnemy* Raider = Entry.Raider.Get();
		if (!Raider || !Raider->IsAlive() || !IsNearShot(Raider->GetActorLocation())) continue;
		// 구역 밖에서 보스 바로 옆을 쏘면 보스가 구역 전원을 부른다.
		if (bExternalShot && TryCallBossBackup(*Raider, *Shooter)) return;
		if (APDRaiderTerritoryController* Controller = Cast<APDRaiderTerritoryController>(Raider->GetController()))
		{
			Responders.Add(Controller);
			if (bExternalShot) GatherNearbySupport(*Raider, Responders);
		}
	}
	// 구역 안의 사수가 약탈자 바로 옆을 쏘면 공격으로 보고 구역 전체가 상대한다.
	if (!bExternalShot && Responders.Num() > 0)
	{
		AlertAllRaiders(*Shooter);
		return;
	}
	for (APDRaiderTerritoryController* Controller : Responders)
	{
		Controller->PursueUnderFire(*Shooter);
	}
}

bool APDRaiderZone::TryCallBossBackup(const APDRangedEnemy& ThreatenedRaider, APawn& Shooter) const
{
	const UPDRaiderBossStatsData* Boss = Cast<UPDRaiderBossStatsData>(UPDRaiderStatsComponent::FindStats(&ThreatenedRaider));
	// The killing shot also reports damage: a dead boss does not shout (its raiders still respond to the shooter).
	if (!HasAuthority() || !Boss || !Boss->bCallBackupWhenShotFromOutside || !HasRaider(&ThreatenedRaider) ||
		!ThreatenedRaider.IsAlive() || !Shooter.IsPlayerControlled() || ContainsLocation(Shooter.GetActorLocation())) return false;
	AlertAllRaiders(Shooter);
	// 외침은 경계를 시작할 때(엄폐로 가기 전) 한 번만. 숨은 뒤 같은 사수가 다시 쏴도 외치지 않는다.
	APDRaiderTerritoryController* BossAI = Cast<APDRaiderTerritoryController>(ThreatenedRaider.GetController());
	if (BossAI && !BossAI->ClaimBackupShout(Shooter)) return true;
	if (UPDRaiderFlameState* Voice = ThreatenedRaider.FindComponentByClass<UPDRaiderFlameState>())
	{
		Voice->TryCallBackup(Boss->BackupCallCooldown);
	}
	return true;
}

void APDRaiderZone::AlertAllRaiders(APawn& Shooter) const
{
	if (!HasAuthority()) return;
	for (const FRaiderEntry& Entry : Raiders)
	{
		APDRangedEnemy* Raider = Entry.Raider.Get();
		if (!Raider || !Raider->IsAlive()) continue;
		if (APDRaiderTerritoryController* Controller = Cast<APDRaiderTerritoryController>(Raider->GetController()))
		{
			Controller->PursueUnderFire(Shooter);
		}
	}
}
