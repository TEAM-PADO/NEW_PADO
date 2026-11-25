#include "PDRaiderFlameAbility.h"

#include "AI/Navigation/NavigationTypes.h"
#include "AbilitySystemGlobals.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "PDRaiderStatsComponent.h"
#include "PDRaiderTerritoryController.h"
#include "PDRaiderZone.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Net/UnrealNetwork.h"
#include "Particles/ParticleSystemComponent.h"
#include "Sound/SoundBase.h"

namespace
{
	const FName MuzzleTag(TEXT("RaiderFlameMuzzle"));
	constexpr float UpdateInterval = 0.1f;

	const FPDRaiderFlameStats& GetFlameStats(const AActor* Boss)
	{
		const UPDRaiderBossStatsData* Stats = Cast<UPDRaiderBossStatsData>(UPDRaiderStatsComponent::FindStats(Boss));
		static const FPDRaiderFlameStats Defaults;
		return Stats ? Stats->Flame : Defaults;
	}

	double GetServerTime(const UWorld& World)
	{
		const AGameStateBase* GameState = World.GetGameState();
		return GameState ? GameState->GetServerWorldTimeSeconds() : World.GetTimeSeconds();
	}

	/** Time since a replicated server time. 0 while the game state (and so the server clock) has not arrived yet on a
	 *  client that just joined, instead of comparing against its own unrelated clock. */
	double GetElapsedSince(const UWorld& World, const double ServerTime)
	{
		if (!World.GetGameState()) return 0.0;
		return FMath::Max(0.0, GetServerTime(World) - ServerTime);
	}

	bool IsFlameVictim(const APawn* Target)
	{
		const APDCharacterBase* Character = Cast<APDCharacterBase>(Target);
		// Players and zombies caught in the flame burn (a bystander next to the shooter too); raiders and the downed do not.
		return Target && (Target->IsPlayerControlled() || Target->IsA<APDZombie>()) && (!Character || Character->IsAlive())
			&& !APDRaiderTerritoryController::IsRaiderPawn(Target);
	}
}

UPDRaiderFlameState::UPDRaiderFlameState()
{
	SetIsReplicatedByDefault(true);
}

void UPDRaiderFlameState::BeginPlay()
{
	Super::BeginPlay();
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	if (UPDHealthComponent* Health = Raider ? Raider->GetHealthComponent() : nullptr)
	{
		Health->OnLifeStateChanged.AddUniqueDynamic(this, &ThisClass::HandleLifeStateChanged);
	}
}

void UPDRaiderFlameState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	if (UPDHealthComponent* Health = Raider ? Raider->GetHealthComponent() : nullptr)
	{
		Health->OnLifeStateChanged.RemoveDynamic(this, &ThisClass::HandleLifeStateChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void UPDRaiderFlameState::HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState)
{
	if (NewState == EPDLifeState::Alive) return;
	for (UAudioComponent* Audio : {BackupCallAudio.Get(), TauntAudio.Get(), AttackLaughAudio.Get()})
	{
		if (Audio) Audio->Stop();
	}
}

UParticleSystemComponent* UPDRaiderFlameState::GetMuzzle() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->FindComponentByTag<UParticleSystemComponent>(MuzzleTag) : nullptr;
}

void UPDRaiderFlameState::SetFlameActive(bool bActive)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bActive == (FlameStartTime >= 0.0)) return;
	FlameStartTime = bActive ? GetServerTime(*GetWorld()) : -1.0;
	OnRep_FlameStartTime();
	GetOwner()->ForceNetUpdate();
}

void UPDRaiderFlameState::OnRep_FlameStartTime()
{
	UParticleSystemComponent* Muzzle = GetMuzzle();
	if (FlameStartTime < 0.0)
	{
		if (Muzzle) Muzzle->Deactivate();
		if (FlameAudio) FlameAudio->Stop();
		if (AttackLaughAudio) AttackLaughAudio->Stop();
		return;
	}
	if (!Muzzle) return;
	Muzzle->Activate(true);
	if (GetNetMode() == NM_DedicatedServer) return;

	const float Elapsed = GetElapsedSince(*GetWorld(), FlameStartTime);
	UpdateAttackLaugh(Elapsed);
	if (!FlameSound) return;
	const FPDRaiderFlameStats& Stats = GetFlameStats(GetOwner());
	const float SoundDuration = FlameSound->GetDuration();
	const float Pitch = SoundDuration / Stats.BurstDuration;
	const float Offset = Elapsed * Pitch;
	if (Pitch <= 0.0f || Offset >= SoundDuration) return;
	if (!FlameAudio)
	{
		FlameAudio = NewObject<UAudioComponent>(GetOwner(), TEXT("RaiderFlameAudio"));
		FlameAudio->bAutoActivate = false;
		FlameAudio->bOverrideAttenuation = true;
		FlameAudio->SetupAttachment(Muzzle);
		FlameAudio->SetSound(FlameSound);
		FlameAudio->RegisterComponent();
	}
	SetVoiceAttenuation(*FlameAudio, Stats.FlameSoundFullVolumeRadius, Stats.FlameSoundFalloffDistance);
	FlameAudio->SetPitchMultiplier(Pitch);
	FlameAudio->Play(Offset);
}

void UPDRaiderFlameState::SetTauntDuration(float Duration)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (Duration <= 0.0f && TauntStartAndDuration.Y <= 0.0) return;
	TauntStartAndDuration = Duration > 0.0f
		? FVector2D(GetServerTime(*GetWorld()), Duration) : FVector2D::ZeroVector;
	OnRep_Taunt();
	GetOwner()->ForceNetUpdate();
}

bool UPDRaiderFlameState::IsCommittedAttack() const
{
	return FlameStartTime >= 0.0 || TauntStartAndDuration.Y > 0.0;
}

float UPDRaiderFlameState::GetAttackStartRange() const
{
	return GetFlameStats(GetOwner()).GetAttackStartRange();
}

void UPDRaiderFlameState::OnRep_Taunt()
{
	if (TauntAudio) TauntAudio->Stop();
	if (!TauntSound || TauntStartAndDuration.Y <= 0.0 || GetNetMode() == NM_DedicatedServer) return;
	const float Duration = TauntSound->GetDuration();
	const float Pitch = Duration / TauntStartAndDuration.Y;
	const float Offset = GetElapsedSince(*GetWorld(), TauntStartAndDuration.X) * Pitch;
	if (Pitch <= 0.0f || Offset >= Duration) return;
	if (!TauntAudio) TauntAudio = CreateVoiceAudio(TEXT("RaiderTauntAudio"), TauntSound);
	const FPDRaiderFlameStats& Stats = GetFlameStats(GetOwner());
	AttachVoiceToHead(*TauntAudio);
	SetVoiceAttenuation(*TauntAudio, Stats.VoiceFullVolumeRadius, Stats.VoiceFalloffDistance);
	TauntAudio->SetSound(TauntSound);
	TauntAudio->SetPitchMultiplier(Pitch);
	TauntAudio->Play(Offset);
}

void UPDRaiderFlameState::UpdateAttackLaugh(float Elapsed)
{
	if (AttackLaughAudio) AttackLaughAudio->Stop();
	const FPDRaiderFlameStats& Stats = GetFlameStats(GetOwner());
	if (!AttackLaughSound || Elapsed >= FMath::Min(AttackLaughSound->GetDuration(), Stats.BurstDuration)) return;
	if (!AttackLaughAudio) AttackLaughAudio = CreateVoiceAudio(TEXT("RaiderAttackLaughAudio"), AttackLaughSound);
	AttachVoiceToHead(*AttackLaughAudio);
	SetVoiceAttenuation(*AttackLaughAudio, Stats.VoiceFullVolumeRadius, Stats.VoiceFalloffDistance);
	AttackLaughAudio->Play(Elapsed);
}

UAudioComponent* UPDRaiderFlameState::CreateVoiceAudio(FName Name, USoundBase* Sound) const
{
	AActor* Owner = GetOwner();
	UAudioComponent* Audio = NewObject<UAudioComponent>(Owner, Name);
	Audio->bAutoActivate = false;
	Audio->bIsUISound = false;
	Audio->bAllowSpatialization = true;
	Audio->bOverrideAttenuation = true;
	Audio->AttenuationOverrides.bAttenuate = true;
	Audio->AttenuationOverrides.bSpatialize = true;
	Audio->AttenuationOverrides.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
	Audio->SetupAttachment(Owner->GetRootComponent());
	Audio->SetRelativeLocation(FVector(0.0, 0.0, 65.0));
	Audio->SetSound(Sound);
	Audio->RegisterComponent();
	AttachVoiceToHead(*Audio);
	return Audio;
}

void UPDRaiderFlameState::AttachVoiceToHead(UAudioComponent& Audio) const
{
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	const UPDHealthComponent* Health = Raider ? Raider->GetHealthComponent() : nullptr;
	USkeletalMeshComponent* Body = Health ? Health->GetRagdollMesh() : nullptr;
	static const FName HeadBone(TEXT("head"));
	if (!Body || !Body->DoesSocketExist(HeadBone) || (Audio.GetAttachParent() == Body && Audio.GetAttachSocketName() == HeadBone)) return;
	Audio.AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, HeadBone);
}

void UPDRaiderFlameState::SetVoiceAttenuation(UAudioComponent& Audio, const float FullVolumeRadius, const float FalloffDistance) const
{
	Audio.AttenuationOverrides.AttenuationShapeExtents = FVector(FullVolumeRadius, 0.0, 0.0);
	Audio.AttenuationOverrides.FalloffDistance = FalloffDistance;
}

bool UPDRaiderFlameState::TryCallBackup(const float Cooldown)
{
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	if (!GetOwner() || !GetOwner()->HasAuthority() || (Raider && !Raider->IsAlive())) return false;
	const double Now = GetServerTime(*GetWorld());
	if (BackupCallTime >= 0.0 && Now - BackupCallTime < Cooldown) return false;
	BackupCallTime = Now;
	OnRep_BackupCall();
	GetOwner()->ForceNetUpdate();
	return true;
}

void UPDRaiderFlameState::OnRep_BackupCall()
{
	USoundBase* Sound = BackupCallSound ? BackupCallSound.Get() : TauntSound.Get();
	if (!Sound || BackupCallTime < 0.0 || GetNetMode() == NM_DedicatedServer) return;
	// A late joiner starts mid-shout, or not at all once it is over.
	const float Offset = GetElapsedSince(*GetWorld(), BackupCallTime);
	if (Offset >= Sound->GetDuration()) return;
	if (!BackupCallAudio) BackupCallAudio = CreateVoiceAudio(TEXT("RaiderBackupCallAudio"), Sound);
	// The backup call carries farther than the taunt, with distance falloff from the boss.
	const UPDRaiderBossStatsData* Boss = Cast<UPDRaiderBossStatsData>(UPDRaiderStatsComponent::FindStats(GetOwner()));
	const UPDRaiderBossStatsData& Stats = Boss ? *Boss : *GetDefault<UPDRaiderBossStatsData>();
	AttachVoiceToHead(*BackupCallAudio);
	SetVoiceAttenuation(*BackupCallAudio, Stats.BackupCallFullVolumeRadius, Stats.BackupCallFalloffDistance);
	BackupCallAudio->SetVolumeMultiplier(Stats.BackupCallVolume);
	BackupCallAudio->SetSound(Sound);
	BackupCallAudio->Play(Offset);
}

float UPDRaiderFlameState::GetTauntPlaybackPosition(const AActor* Raider)
{
	const UPDRaiderFlameState* State = Raider ? Raider->FindComponentByClass<UPDRaiderFlameState>() : nullptr;
	if (!State || State->TauntStartAndDuration.Y <= 0.0) return 0.0f;
	const double Elapsed = GetElapsedSince(*Raider->GetWorld(), State->TauntStartAndDuration.X);
	return FMath::Clamp(Elapsed / State->TauntStartAndDuration.Y, 0.0, 1.0) * State->TauntAnimationLength;
}

void UPDRaiderFlameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UPDRaiderFlameState, FlameStartTime);
	DOREPLIFETIME(UPDRaiderFlameState, TauntStartAndDuration);
	DOREPLIFETIME(UPDRaiderFlameState, BackupCallTime);
}

UPDRaiderFlameAbility::UPDRaiderFlameAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
}

void UPDRaiderFlameAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	APDRangedEnemy* Enemy = ActorInfo ? Cast<APDRangedEnemy>(ActorInfo->AvatarActor.Get()) : nullptr;
	UPDRaiderFlameState* State = Enemy ? Enemy->FindComponentByClass<UPDRaiderFlameState>() : nullptr;
	if (!Enemy || !ActorInfo->IsNetAuthority() || !State || !State->GetMuzzle()
		|| !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	OwnerEnemy = Enemy;
	FlameState = State;
	Tuning = GetFlameStats(Enemy);
	CoverHoldHandle = Enemy->OnCoverHoldChanged.AddUObject(this, &ThisClass::HandleCoverHold);
	SetPhase(EPhase::Waiting);
	NextApproach = 0.0;
	StrafeSide = 1.0f;
	Enemy->GetWorldTimerManager().SetTimer(UpdateTimer, this, &ThisClass::UpdateAttack, UpdateInterval, true);
}

void UPDRaiderFlameAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (APDRangedEnemy* Enemy = OwnerEnemy.Get())
	{
		Enemy->GetWorldTimerManager().ClearTimer(UpdateTimer);
		Enemy->OnCoverHoldChanged.Remove(CoverHoldHandle);
	}
	SetPhase(EPhase::Waiting);
	StopApproach();
	CoverHoldHandle.Reset();
	FlameState.Reset();
	OwnerEnemy.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UPDRaiderFlameAbility::SetPhase(EPhase NextPhase, double Until)
{
	if (Phase == NextPhase) return;
	const bool bWasTaunting = Phase == EPhase::Recovery;
	Phase = NextPhase;
	PhaseEnd = Until;
	NextApproach = 0.0;
	const bool bTaunting = Phase == EPhase::Recovery;
	const bool bFiring = Phase == EPhase::Firing;
	// Once committed, target changes and StateTree exits cannot restart the burst or its audio.
	SetCanBeCanceled(!bFiring && !bTaunting);
	if (UPDRaiderFlameState* State = FlameState.Get())
	{
		State->SetFlameActive(bFiring);
		if (bTaunting || bWasTaunting) State->SetTauntDuration(bTaunting ? Tuning.TauntDuration : 0.0f);
		if (bFiring && State->GetOwner())
		{
			AActor* Boss = State->GetOwner();
			if (Tuning.NoiseRadius > 0.0f)
			{
				UAISense_Hearing::ReportNoiseEvent(Boss, Boss->GetActorLocation(), 1.0f, Boss, Tuning.NoiseRadius, TEXT("RaiderFlame"));
			}
		}
	}
	if (APDRangedEnemy* Enemy = OwnerEnemy.Get())
	{
		if (bFiring || bTaunting || Phase == EPhase::Reposition)
		{
			SetAttackMoveSpeed(bTaunting ? 0.0f : Tuning.FireMoveSpeed);
			if (bTaunting)
			{
				StopApproach();
				if (AController* Controller = Enemy->GetController()) Controller->StopMovement();
				Enemy->GetCharacterMovement()->StopMovementImmediately();
			}
		}
		else
		{
			RestoreMoveSpeed();
		}
	}
}

void UPDRaiderFlameAbility::SetAttackMoveSpeed(const float Speed)
{
	APDRangedEnemy* Enemy = OwnerEnemy.Get();
	UAbilitySystemComponent* ASC = Enemy ? Enemy->GetAbilitySystemComponent() : nullptr;
	const UCharacterMovementComponent* Movement = Enemy ? Enemy->GetCharacterMovement() : nullptr;
	if (!ASC || !Movement) return;
	const FGameplayAttribute MoveSpeed = UPDMovementAttributeSet::GetMoveSpeedAttribute();
	if (!SavedMoveSpeedBase.IsSet())
	{
		// The raiders' reaction run also uses this attribute: end it first so the two never restore over each other.
		if (APDRaiderTerritoryController* Territory = Cast<APDRaiderTerritoryController>(Enemy->GetController()))
		{
			Territory->StopReactionRun();
		}
		SavedMoveSpeedBase = ASC->GetNumericAttributeBase(MoveSpeed);
		SavedWalkSpeed = FMath::Max(Movement->MaxWalkSpeed, 1.0f);
		SavedSpeedScale = Enemy->GetMoveSpeedScale();
		if (UPDRaiderFlameState* State = FlameState.Get()) State->SetMoveSpeedOverridden(true);
	}
	// The attack speed keeps the boss's own speed scale (stats). Standing still = 1 % of the speed (a zero attribute
	// would break the other speed code that divides by the scale); the move is also stopped.
	const float Target = Speed > 0.0f ? Speed * SavedSpeedScale : SavedWalkSpeed * 0.01f;
	ASC->SetNumericAttributeBase(MoveSpeed, SavedMoveSpeedBase.GetValue() * Target / SavedWalkSpeed);
}

void UPDRaiderFlameAbility::HandleCoverHold(bool bHold)
{
	if (bHold && Phase != EPhase::Firing && Phase != EPhase::Recovery)
	{
		SetPhase(EPhase::Waiting);
		StopApproach();
	}
}

void UPDRaiderFlameAbility::UpdateAttack()
{
	APDRangedEnemy* Enemy = OwnerEnemy.Get();
	APDRangedEnemyController* Controller = Enemy ? Cast<APDRangedEnemyController>(Enemy->GetController()) : nullptr;
	AActor* Target = Enemy ? Enemy->GetAttackTarget() : nullptr;
	const UPDRaiderFlameState* State = FlameState.Get();
	const UParticleSystemComponent* Muzzle = State ? State->GetMuzzle() : nullptr;
	if (!Enemy || !Enemy->IsAlive() || !Controller || !Muzzle)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	// Read the stats every update, so edits to the data asset during play apply right away.
	Tuning = GetFlameStats(Enemy);
	const double Now = Enemy->GetWorld()->GetTimeSeconds();
	const bool bHasTarget = IsValid(Target) && Controller->GetCurrentTarget() == Target;
	if (bHasTarget) LastAimLocation = Target->GetActorLocation();
	if (Phase == EPhase::Firing)
	{
		if (Now >= PhaseEnd)
		{
			SetPhase(EPhase::Recovery, Now + Tuning.TauntDuration);
		}
		else
		{
			Advance(*Enemy, *Controller, Now);
			// Half an update of slack: the update timer runs a little late, which must not push pulses to the next update.
			if (Now + UpdateInterval * 0.5 >= NextPulse)
			{
				NextPulse = GetNextPulseTime(NextPulse, Now, Tuning.PulseInterval, UpdateInterval);
				ApplyPulse(*Enemy, *Controller, *Muzzle);
			}
		}
		return;
	}
	if (Phase == EPhase::Recovery && Now < PhaseEnd) return;
	if (!bHasTarget)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}
	if (Enemy->IsCoverHoldActive() || Controller->IsMovingToFirePosition())
	{
		SetPhase(EPhase::Waiting);
		StopApproach();
		return;
	}
	if (Phase == EPhase::Recovery) SetPhase(EPhase::Reposition, Now + Tuning.RepositionTime);
	if (Phase == EPhase::Reposition && Now < PhaseEnd)
	{
		Advance(*Enemy, *Controller, Now);
		return;
	}

	if (FVector::DistSquared(Enemy->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(Tuning.GetAttackStartRange()))
	{
		SetPhase(EPhase::Waiting);
		Approach(*Enemy, *Controller, *Target, Now);
		return;
	}

	if (!CanReach(*Enemy, *Target, *Muzzle))
	{
		// In range but no flame line (target pressed against the boss, low cover between): move for one.
		SetPhase(EPhase::Waiting);
		SeekFlameLine(*Enemy, *Controller, *Target, Now);
		return;
	}
	StopApproach();
	if (Phase != EPhase::Windup)
	{
		SetPhase(EPhase::Windup, Now + Tuning.Windup);
		return;
	}
	if (Now >= PhaseEnd)
	{
		SetPhase(EPhase::Firing, Now + Tuning.BurstDuration);
		Advance(*Enemy, *Controller, Now);
		NextPulse = Now + Tuning.PulseInterval;
		ApplyPulse(*Enemy, *Controller, *Muzzle);
	}
}

double UPDRaiderFlameAbility::GetNextPulseTime(const double Scheduled, const double Now, const float Interval, const float UpdateStep)
{
	const double Next = Scheduled + Interval;
	// After a long hitch, start a fresh schedule instead of firing the missed pulses all at once.
	return Next < Now - UpdateStep ? Now + Interval : Next;
}

bool UPDRaiderFlameAbility::CanReach(const APDRangedEnemy& Enemy, const AActor& Target,
	const UParticleSystemComponent& Muzzle) const
{
	const UWorld* World = Enemy.GetWorld();
	const FVector Origin = Muzzle.GetComponentLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderFlameLine), true, &Enemy);
	const auto ClearLine = [&](const FVector& From, const FVector& To)
	{
		FHitResult Hit;
		return !World->LineTraceSingleByChannel(Hit, From, To, PDCollisionChannel::Weapon, Params) || Hit.GetActor() == &Target;
	};
	// The flame comes out of the boss: with the barrel poking through a thin wall, the far side is not reached.
	const UPDRaiderStatsData* Stats = UPDRaiderStatsComponent::FindStats(&Enemy);
	const float BodyProbe = (Stats ? Stats : GetDefault<UPDRaiderStatsData>())->Territory.FlameBodyProbeHeight;
	const FVector Body = Enemy.GetActorLocation() + FVector(0.0, 0.0, BodyProbe);
	if (!ClearLine(Body, Origin)) return false;

	const FVector Center = Target.GetActorLocation();
	// Point blank: a target pressed against the boss in front burns even behind the muzzle tip.
	const FVector Flat = Center - Enemy.GetActorLocation();
	if (Flat.SizeSquared2D() <= FMath::Square(Tuning.CloseRangeReach) &&
		FVector::DotProduct(Enemy.GetActorForwardVector().GetSafeNormal2D(), Flat.GetSafeNormal2D()) >=
			FMath::Cos(FMath::DegreesToRadians(Tuning.CloseRangeHalfAngle)) &&
		ClearLine(Body, Center)) return true;

	// The existing Cascade emitter is authored along its local Z. Check the center and higher up (over low cover).
	const float ConeCos = FMath::Cos(FMath::DegreesToRadians(Tuning.ConeHalfAngle));
	for (const FVector& Point : {Center, Center + FVector(0.0, 0.0, Tuning.UpperAimHeight)})
	{
		const FVector ToPoint = Point - Origin;
		if (ToPoint.IsNearlyZero() || ToPoint.SizeSquared() > FMath::Square(Tuning.Range) ||
			FVector::DotProduct(Muzzle.GetUpVector(), ToPoint.GetSafeNormal()) < ConeCos) continue;
		if (ClearLine(Origin, Point)) return true;
	}
	return false;
}

void UPDRaiderFlameAbility::ApplyPulse(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller,
	const UParticleSystemComponent& Muzzle) const
{
	UAbilitySystemComponent* Source = Enemy.GetAbilitySystemComponent();
	if (!Source || Tuning.DamagePerPulse <= 0.0f) return;
	TSet<APawn*> Targets;
	for (FConstPlayerControllerIterator It = Enemy.GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Player = It->Get();
		if (APawn* Body = Player ? Player->GetPawn() : nullptr) Targets.Add(Body);
	}
	TArray<FOverlapResult> Overlaps;
	Enemy.GetWorld()->OverlapMultiByObjectType(Overlaps, Muzzle.GetComponentLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Tuning.Range));
	for (const FOverlapResult& Overlap : Overlaps)
	{
		if (APDZombie* Zombie = Cast<APDZombie>(Overlap.GetActor())) Targets.Add(Zombie);
	}
	for (APawn* Target : Targets)
	{
		if (!IsValid(Target) || !IsFlameVictim(Target) || !CanReach(Enemy, *Target, Muzzle)) continue;
		if (UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target))
		{
			UPDGE_Damage::ApplyDamage(*Source, *TargetASC, Tuning.DamagePerPulse, &Enemy, Tuning.ArmorPenetration);
		}
	}
}

void UPDRaiderFlameAbility::SeekFlameLine(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller,
	const AActor& Target, double Now)
{
	const UPathFollowingComponent* Path = Controller.GetPathFollowingComponent();
	if (Now < NextApproach || (ApproachRequest.IsValid() && Path && Path->GetCurrentRequestId() == ApproachRequest &&
		Path->GetStatus() == EPathFollowingStatus::Moving)) return;
	NextApproach = Now + Tuning.ApproachRetrySeconds;

	const FVector Origin = Enemy.GetActorLocation();
	const FVector ToTarget = Target.GetActorLocation() - Origin;
	const FVector Forward = ToTarget.GetSafeNormal2D(UE_SMALL_NUMBER, Enemy.GetActorForwardVector());
	const float Distance = ToTarget.Size2D();
	// Too close (behind the muzzle tip): back off to the stand-off distance.
	if (Distance < Tuning.FireStandOffDistance && RequestMove(Enemy, Controller,
		Origin - Forward * (Tuning.FireStandOffDistance - Distance + Tuning.StepAcceptanceRadius), Tuning.StepAcceptanceRadius, false)) return;
	// Something low or a corner in the way: step aside (the other side if that one is blocked), else close in.
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward) * Tuning.StrafeDistance;
	if (RequestMove(Enemy, Controller, Origin + Side * StrafeSide, Tuning.StepAcceptanceRadius, false)) return;
	StrafeSide = -StrafeSide;
	if (RequestMove(Enemy, Controller, Origin + Side * StrafeSide, Tuning.StepAcceptanceRadius, false)) return;
	RequestMove(Enemy, Controller, Target.GetActorLocation(), Tuning.FireStandOffDistance, true);
}

void UPDRaiderFlameAbility::Approach(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller,
	const AActor& Target, double Now)
{
	if (Now < NextApproach) return;
	NextApproach = Now + Tuning.ApproachRetrySeconds;

	FVector Goal = Target.GetActorLocation();
	RequestMove(Enemy, Controller, Goal, Tuning.Range * Tuning.ApproachStopRatio, true);
}

void UPDRaiderFlameAbility::Advance(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, double Now)
{
	if (Now < NextApproach) return;
	NextApproach = Now + Tuning.AdvanceRetrySeconds;

	const FVector Origin = Enemy.GetActorLocation();
	const FVector ToTarget = LastAimLocation - Origin;
	const FVector Forward = ToTarget.GetSafeNormal2D(UE_SMALL_NUMBER, Enemy.GetActorForwardVector());
	const float AdvanceDistance = ToTarget.Size2D() - Tuning.FireStandOffDistance;
	if (AdvanceDistance > Tuning.MinAdvanceDistance && RequestMove(Enemy, Controller,
		Origin + Forward * FMath::Min(AdvanceDistance, Tuning.MaxAdvanceStep), Tuning.StepAcceptanceRadius, false)) return;

	const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward) * Tuning.StrafeDistance;
	if (!RequestMove(Enemy, Controller, Origin + Side * StrafeSide, Tuning.StepAcceptanceRadius, false))
	{
		StrafeSide = -StrafeSide;
		RequestMove(Enemy, Controller, Origin + Side * StrafeSide, Tuning.StepAcceptanceRadius, false);
	}
}

bool UPDRaiderFlameAbility::RequestMove(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller,
	FVector Goal, float AcceptanceRadius, bool bAllowPartialPath)
{
	if (const APDRaiderZone* Zone = APDRaiderZone::FindZoneForPawn(&Enemy))
	{
		const FVector FromCenter = Goal - Zone->GetActorLocation();
		const float Limit = FMath::Max(0.0f, Zone->GetZoneRadius() - Tuning.ZoneEdgeInset);
		if (FromCenter.SizeSquared2D() > FMath::Square(Limit))
		{
			const FVector Edge = Zone->GetActorLocation() + FromCenter.GetSafeNormal2D() * Limit;
			Goal.X = Edge.X;
			Goal.Y = Edge.Y;
			AcceptanceRadius = FMath::Min(AcceptanceRadius, Tuning.ZoneEdgeAcceptance);
		}
	}
	if (FVector::DistSquared2D(Enemy.GetActorLocation(), Goal) <= FMath::Square(AcceptanceRadius)) return false;

	FAIMoveRequest Request(Goal);
	Request.SetAcceptanceRadius(AcceptanceRadius);
	Request.SetReachTestIncludesAgentRadius(false);
	Request.SetAllowPartialPath(bAllowPartialPath);
	Request.SetProjectGoalLocation(true);
	Request.SetCanStrafe(true);
	const FPathFollowingRequestResult Result = Controller.MoveTo(Request);
	if (Result.Code != EPathFollowingRequestResult::RequestSuccessful) return false;
	ApproachRequest = Result.MoveId;
	MovingController = &Controller;
	return true;
}

void UPDRaiderFlameAbility::RestoreMoveSpeed()
{
	if (!SavedMoveSpeedBase.IsSet()) return;
	APDRangedEnemy* Enemy = OwnerEnemy.Get();
	if (UAbilitySystemComponent* ASC = Enemy ? Enemy->GetAbilitySystemComponent() : nullptr)
	{
		// Back to the saved attribute: whatever walking speed the StateTree set in the meantime is scaled back with it.
		ASC->SetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute(), SavedMoveSpeedBase.GetValue());
	}
	SavedMoveSpeedBase.Reset();
	if (UPDRaiderFlameState* State = FlameState.Get()) State->SetMoveSpeedOverridden(false);
}

void UPDRaiderFlameAbility::StopApproach()
{
	if (APDRangedEnemyController* Controller = MovingController.Get())
	{
		const UPathFollowingComponent* Path = Controller->GetPathFollowingComponent();
		if (ApproachRequest.IsValid() && Path && Path->GetCurrentRequestId() == ApproachRequest) Controller->StopMovement();
	}
	MovingController.Reset();
	ApproachRequest = FAIRequestID::InvalidRequest;
}
