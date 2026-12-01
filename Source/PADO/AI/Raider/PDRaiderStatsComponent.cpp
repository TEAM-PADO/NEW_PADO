#include "PDRaiderStatsComponent.h"

#include "PDRaiderStatsData.h"
#include "AbilitySystemComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "EngineUtils.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Sight.h"
#include "TimerManager.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDExecCalc_Damage.h"
#include "GameplayEffect.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDRaiderStats, Log, All);

UPDRaiderStatsComponent::UPDRaiderStatsComponent()
{
	SetIsReplicatedByDefault(true);
}

const UPDRaiderStatsData* UPDRaiderStatsComponent::FindStats(const AActor* Raider)
{
	const UPDRaiderStatsComponent* Component = Raider ? Raider->FindComponentByClass<UPDRaiderStatsComponent>() : nullptr;
	return Component ? Component->Stats.Get() : nullptr;
}

int32 UPDRaiderStatsComponent::PickFaceTattoo(const int32 TattooCount, const float NoTattooChance, const FRandomStream& Random)
{
	if (TattooCount <= 0 || Random.FRand() < FMath::Clamp(NoTattooChance, 0.0f, 1.0f)) return INDEX_NONE;
	return Random.RandRange(0, TattooCount - 1);
}

int32 UPDRaiderStatsComponent::ApplyFaceTattoo(USkeletalMeshComponent& Face, const FPDRaiderFaceTattoo& Tattoo)
{
	int32 Changed = 0;
	for (const TPair<FName, TObjectPtr<UMaterialInterface>>& Slot : Tattoo.SlotMaterials)
	{
		if (!Slot.Value || Face.GetMaterialIndex(Slot.Key) == INDEX_NONE)
		{
			UE_LOG(LogPDRaiderStats, Warning, TEXT("%s: face tattoo slot '%s' is missing or has no material"),
				*GetNameSafe(Face.GetOwner()), *Slot.Key.ToString());
			continue;
		}
		// The face's wrinkle curves later turn this material into their own dynamic instance, so the tattoo stays.
		Face.SetMaterialByName(Slot.Key, Slot.Value);
		++Changed;
	}
	return Changed;
}

void UPDRaiderStatsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ThisClass, FaceTattoo, COND_InitialOnly);
}

void UPDRaiderStatsComponent::OnRep_FaceTattoo()
{
	ShowFaceTattoo();
}

void UPDRaiderStatsComponent::ShowFaceTattoo() const
{
	if (!Stats || !Stats->FaceTattoos.IsValidIndex(FaceTattoo) || GetNetMode() == NM_DedicatedServer) return;
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(GetOwner());
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (Mesh->GetFName() == Stats->FaceComponentName)
		{
			ApplyFaceTattoo(*Mesh, Stats->FaceTattoos[FaceTattoo]);
			return;
		}
	}
	UE_LOG(LogPDRaiderStats, Warning, TEXT("%s: no face component named '%s'"), *GetNameSafe(GetOwner()),
		*Stats->FaceComponentName.ToString());
}

void UPDRaiderStatsComponent::BeginPlay()
{
	Super::BeginPlay();
	APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	if (!Raider || !Stats) return;
	if (!Raider->HasAuthority())
	{
		// The replicated tattoo can arrive before BeginPlay; showing it twice is harmless.
		ShowFaceTattoo();
		return;
	}

	FaceTattoo = PickFaceTattoo(Stats->FaceTattoos.Num(), Stats->NoTattooChance, FRandomStream(FMath::Rand()));
	ShowFaceTattoo();

	UAbilitySystemComponent* ASC = Raider->GetAbilitySystemComponent();
	if (!ASC) return;

	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), Stats->MaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), Stats->MaxHealth);
	ApplyCombatStats(*ASC);
	if (Stats->bIgnoreRaiderDamage)
	{
		FGameplayEffectApplicationQuery Query = FGameplayEffectApplicationQuery::CreateLambda(
			[](const FActiveGameplayEffectsContainer&, const FGameplayEffectSpec& Spec) { return !IsDamageFromRaider(Spec); });
		AllyDamageQueryHandle = Query.GetHandle();
		ASC->GameplayEffectApplicationQueries.Add(MoveTemp(Query));
	}
	if (const UPDRaiderBossStatsData* Boss = Cast<UPDRaiderBossStatsData>(Stats))
	{
		PartyHealth.Bind(*Raider, Boss->PartyHealthMultipliers);
	}
	Raider->OnEnemyDamaged.AddUniqueDynamic(this, &ThisClass::HandleDamaged);
	GetWorld()->GetTimerManager().SetTimer(AwarenessTimer, this, &ThisClass::TickAwareness, 0.25f, true);
#if WITH_EDITOR
	StatsEditedHandle = UPDRaiderStatsData::OnEdited.AddUObject(this, &ThisClass::HandleStatsEdited);
#endif
}

void UPDRaiderStatsComponent::ApplyCombatStats(UAbilitySystemComponent& ASC) const
{
	ASC.SetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute(),
		UPDMovementAttributeSet::DefaultMoveSpeed * Stats->MoveSpeedMultiplier);
	ASC.SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), Stats->HeadArmorGrade);
	ASC.SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), Stats->BodyArmorGrade);
	if (const UPDRaiderRifleStatsData* Rifle = Cast<UPDRaiderRifleStatsData>(Stats))
	{
		ASC.SetNumericAttributeBase(UPDCombatAttributeSet::GetGunDamageBonusAttribute(),
			Rifle->RifleDamageBonusPercent / 100.0f);
	}
}

#if WITH_EDITOR
void UPDRaiderStatsComponent::HandleStatsEdited(const UPDRaiderStatsData& Edited)
{
	// Like the zombie stats: editing the data asset during play re-applies health (keeping the current ratio),
	// movement, and armor. Weapon values are read when used, so they apply on their own.
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	UAbilitySystemComponent* ASC = Raider ? Raider->GetAbilitySystemComponent() : nullptr;
	if (&Edited != Stats || !ASC || !Raider->HasAuthority() || !Raider->IsAlive()) return;
	const float OldMax = ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute());
	const float Ratio = OldMax > 0.0f ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) / OldMax : 1.0f;
	const float MaxHealth = Stats->MaxHealth * PartyHealth.GetMultiplier();
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), FMath::Max(1.0f, MaxHealth * Ratio));
	ApplyCombatStats(*ASC);
}
#endif

void UPDRaiderStatsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if WITH_EDITOR
	UPDRaiderStatsData::OnEdited.Remove(StatsEditedHandle);
#endif
	PartyHealth.Unbind();
	if (APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner())) Raider->OnEnemyDamaged.RemoveDynamic(this, &ThisClass::HandleDamaged);
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(AwarenessTimer);
	SetAwareSight(false);
	SetAllAroundSight(false);
	if (AllyDamageQueryHandle.IsValid())
	{
		const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
		if (UAbilitySystemComponent* ASC = Raider ? Raider->GetAbilitySystemComponent() : nullptr)
		{
			ASC->GameplayEffectApplicationQueries.RemoveAll([this](const FGameplayEffectApplicationQuery& Query)
			{
				return Query.GetHandle() == AllyDamageQueryHandle;
			});
		}
		AllyDamageQueryHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

bool UPDRaiderStatsComponent::IsRaider(const AActor* Actor)
{
	return Actor && Actor->FindComponentByClass<UPDRaiderStatsComponent>();
}

bool UPDRaiderStatsComponent::IsLiveZombie(const AActor* Candidate)
{
	const APDZombie* Zombie = Cast<APDZombie>(Candidate);
	return Zombie && Zombie->IsAlive();
}

void UPDRaiderStatsComponent::RecordDamage(AActor* Source, const float Amount, const double Now)
{
	if (Amount <= 0.0f) return;
	DamageLog.RemoveAll([Now](const FDamageRecord& Record) { return Now - Record.Time > DamageLogSeconds; });
	DamageLog.Add({Source, Amount, Now});
}

float UPDRaiderStatsComponent::GetRecentDamage(const double Now, const float Window, const AActor* Source) const
{
	float Total = 0.0f;
	for (const FDamageRecord& Record : DamageLog)
	{
		if (Now - Record.Time <= Window && (!Source || Record.Source.Get() == Source)) Total += Record.Amount;
	}
	return Total;
}

APawn* UPDRaiderStatsComponent::GetTopAttacker(const double Now, const float Window, float& OutDamage) const
{
	TMap<APawn*, float> ByPlayer;
	for (const FDamageRecord& Record : DamageLog)
	{
		APawn* Pawn = Cast<APawn>(Record.Source.Get());
		if (Pawn && Pawn->IsPlayerControlled() && Now - Record.Time <= Window) ByPlayer.FindOrAdd(Pawn) += Record.Amount;
	}
	APawn* Top = nullptr;
	OutDamage = 0.0f;
	for (const TPair<APawn*, float>& Pair : ByPlayer)
	{
		if (Pair.Value > OutDamage) { Top = Pair.Key; OutDamage = Pair.Value; }
	}
	return Top;
}

void UPDRaiderStatsComponent::HandleDamaged(AActor* DamageSource, float AppliedDamage)
{
	if (GetWorld()) RecordDamage(DamageSource, AppliedDamage, GetWorld()->GetTimeSeconds());
	if (APawn* Shooter = Cast<APawn>(DamageSource); Shooter && Shooter->IsPlayerControlled()) Notice(*Shooter, true, false);   // the ranged enemy already runs its hit response
}

void UPDRaiderStatsComponent::NotifyShooter(APawn* Shooter, const bool bTellAllies)
{
	if (IsValid(Shooter)) Notice(*Shooter, bTellAllies, bTellAllies);
}

void UPDRaiderStatsComponent::Notice(APawn& Shooter, const bool bTellAllies, const bool bTreatAsHit)
{
	APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	APDRangedEnemyController* Controller = Raider ? Cast<APDRangedEnemyController>(Raider->GetController()) : nullptr;
	if (!Stats || !Raider || !Raider->HasAuthority() || !Raider->IsAlive() || !Controller) return;
	UE_LOG(LogPDRaiderStats, Verbose, TEXT("%s noticed %s (direct %d, as hit %d)"), *GetNameSafe(Raider), *GetNameSafe(&Shooter), bTellAllies, bTreatAsHit);
	const double Now = GetWorld()->GetTimeSeconds();
	LastAwareTime = Now;
	SetAwareSight(true);
	// Shot from an unseen side: look all around for a moment (a shooter in view is found at once, a hidden one is searched for).
	if (bTellAllies && Stats->AwarenessAllAroundSeconds > 0.0f)
	{
		AllAroundUntil = Now + Stats->AwarenessAllAroundSeconds;
		SetAllAroundSight(true);
	}
	// A near miss gets the same response as a hit: take cover and watch the shooter's side, where the wider sight finds them.
	if (bTreatAsHit) Controller->RecordHitDirection(&Shooter);
	if (!bTellAllies || Stats->AwarenessAllyRadius <= 0.0f) return;
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Ally = *It;
		if (Ally == Raider || !Ally->IsAlive() ||
			FVector::DistSquared(Ally->GetActorLocation(), Raider->GetActorLocation()) > FMath::Square(Stats->AwarenessAllyRadius)) continue;
		UPDRaiderStatsComponent* AllyStats = Ally->FindComponentByClass<UPDRaiderStatsComponent>();
		if (!AllyStats) continue;
		AllyStats->Notice(Shooter, false, false);
		if (APDRangedEnemyController* AllyController = Cast<APDRangedEnemyController>(Ally->GetController()))
		{
			AllyController->ReceiveAllyAlert(*Raider, Shooter, Shooter.GetActorLocation());
		}
	}
}

void UPDRaiderStatsComponent::UpdateAwareness(const double Now)
{
	const APawn* Raider = Cast<APawn>(GetOwner());
	const APDRangedEnemyController* Controller = Raider ? Cast<APDRangedEnemyController>(Raider->GetController()) : nullptr;
	const bool bHasTarget = Controller && IsValid(Controller->GetCurrentTarget());
	if (bAllAround && (bHasTarget || !Controller || Now >= AllAroundUntil)) SetAllAroundSight(false);
	if (!bAwareSight) return;
	if (bHasTarget) LastAwareTime = Now;   // keep seeing far while fighting the shooter
	else if (!Stats || Now - LastAwareTime >= Stats->AwarenessSeconds || !Controller) SetAwareSight(false);
}

void UPDRaiderStatsComponent::SetAwareSight(const bool bOn)
{
	const APawn* Raider = Cast<APawn>(GetOwner());
	AAIController* Controller = Raider ? Cast<AAIController>(Raider->GetController()) : nullptr;
	UAIPerceptionComponent* Perception = Controller ? Controller->GetPerceptionComponent() : nullptr;
	UAISenseConfig_Sight* Sight = Perception
		? Cast<UAISenseConfig_Sight>(Perception->GetSenseConfig(UAISense::GetSenseID<UAISense_Sight>())) : nullptr;
	if (bOn == bAwareSight || !Sight || !Stats)
	{
		if (!bOn) bAwareSight = false;
		return;
	}
	if (bOn)
	{
		if (Stats->AwarenessSightRadius <= Sight->SightRadius) return;
		SavedSightRadius = Sight->SightRadius;
		SavedLoseSightRadius = Sight->LoseSightRadius;
		Sight->SightRadius = Stats->AwarenessSightRadius;
		Sight->LoseSightRadius = Stats->AwarenessSightRadius + FMath::Max(0.0f, SavedLoseSightRadius - SavedSightRadius);
	}
	else
	{
		Sight->SightRadius = SavedSightRadius;
		Sight->LoseSightRadius = SavedLoseSightRadius;
	}
	// The base target refresh keeps only targets inside this sight, so a far shooter needs it widened.
	Perception->ConfigureSense(*Sight);
	bAwareSight = bOn;
}

void UPDRaiderStatsComponent::KeepAllAroundSight(const double Until)
{
	AllAroundUntil = FMath::Max(AllAroundUntil, Until);
	SetAllAroundSight(true);   // re-applies the sight config only when it was off
}

void UPDRaiderStatsComponent::SetAllAroundSight(const bool bOn)
{
	const APawn* Raider = Cast<APawn>(GetOwner());
	AAIController* Controller = Raider ? Cast<AAIController>(Raider->GetController()) : nullptr;
	UAIPerceptionComponent* Perception = Controller ? Controller->GetPerceptionComponent() : nullptr;
	UAISenseConfig_Sight* Sight = Perception
		? Cast<UAISenseConfig_Sight>(Perception->GetSenseConfig(UAISense::GetSenseID<UAISense_Sight>())) : nullptr;
	if (bOn == bAllAround || !Sight)
	{
		if (!bOn) bAllAround = false;
		return;
	}
	if (bOn) SavedPeripheralAngle = Sight->PeripheralVisionAngleDegrees;
	Sight->PeripheralVisionAngleDegrees = bOn ? 180.0f : SavedPeripheralAngle;
	UE_LOG(LogPDRaiderStats, Verbose, TEXT("%s all-around sight %s"), *GetNameSafe(GetOwner()), bOn ? TEXT("on") : TEXT("off"));
	Perception->ConfigureSense(*Sight);
	bAllAround = bOn;
}

bool UPDRaiderStatsComponent::IsNearShot(const FVector& Location, const FVector& ShotStart, const FVector& Impact,
	const float Range, const float SpreadTan)
{
	const FVector Closest = FMath::ClosestPointOnSegment(Location, ShotStart, Impact);
	const float Along = FVector::Dist(ShotStart, Closest);
	const float ShotLength = FVector::Dist(ShotStart, Impact);
	return FVector::Dist(Location, Closest) <= Range + Along * SpreadTan || FVector::Dist(Location, Impact) <= Range + ShotLength * SpreadTan;
}

bool UPDRaiderStatsComponent::IsHostileForRaider(const APDRangedEnemyController* Controller, AActor* Candidate)
{
	return (Controller && Controller->APDRangedEnemyController::IsHostile_Implementation(Candidate)) || IsLiveZombie(Candidate);
}

bool UPDRaiderStatsComponent::IsDamageFromRaider(const FGameplayEffectSpec& Spec)
{
	const UGameplayEffect* Def = Spec.Def.Get();
	if (!Def) return false;
	bool bDamage = Def->Modifiers.ContainsByPredicate([](const FGameplayModifierInfo& Modifier)
	{
		return Modifier.Attribute == UPDHealthAttributeSet::GetDamageAttribute();
	});
	bDamage = bDamage || Def->Executions.ContainsByPredicate([](const FGameplayEffectExecutionDefinition& Execution)
	{
		return Execution.CalculationClass && Execution.CalculationClass->IsChildOf(UPDExecCalc_Damage::StaticClass());
	});
	if (!bDamage) return false;

	const FGameplayEffectContextHandle& Context = Spec.GetEffectContext();
	const AActor* Causer = Context.GetEffectCauser();
	return IsRaider(Context.GetInstigator()) || IsRaider(Context.GetOriginalInstigator()) || (Causer && IsRaider(Causer->GetOwner()));
}
