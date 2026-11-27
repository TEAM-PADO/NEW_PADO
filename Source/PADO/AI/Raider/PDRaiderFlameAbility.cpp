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

DEFINE_LOG_CATEGORY_STATIC(LogPDRaiderFlame, Log, All);

namespace
{
	const FName MuzzleTag(TEXT("RaiderFlameMuzzle"));
	constexpr float UpdateInterval = 0.1f;
	constexpr EAIFocusPriority::Type FlameFocusPriority = EAIFocusPriority::LastFocusPriority + 1;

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
			&& !UPDRaiderStatsComponent::IsRaider(Target);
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
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		GetWorld()->GetTimerManager().SetTimer(EngagementTimer, this, &ThisClass::UpdateEngagement, 0.25f, true);
	}
}

void UPDRaiderFlameState::UpdateEngagement()
{
	const APawn* Boss = Cast<APawn>(GetOwner());
	const APDRangedEnemyController* Controller = Boss ? Cast<APDRangedEnemyController>(Boss->GetController()) : nullptr;
	// Only players count: a zombie wandering by must not use up the shout before the players arrive.
	const APawn* Target = Controller ? Cast<APawn>(Controller->GetCurrentTarget()) : nullptr;
	const bool bPlayerTarget = IsValid(Target) && Target->IsPlayerControlled();
	const double Now = GetWorld()->GetTimeSeconds();
	const UPDRaiderBossStatsData* Stats = Cast<UPDRaiderBossStatsData>(UPDRaiderStatsComponent::FindStats(Boss));
	if (ShouldShoutForBackup(bPlayerTarget, bEngaged, Now, LastEngagedTime, Stats ? Stats->BackupCallResetSeconds : 0.0f))
	{
		TryCallBackup(0.0f);
	}
	bEngaged = bPlayerTarget;
	if (bPlayerTarget) LastEngagedTime = Now;
}

bool UPDRaiderFlameState::ShouldShoutForBackup(const bool bPlayerTarget, const bool bWasEngaged, const double Now,
	const double LastEngagedTime, const float ResetSeconds)
{
	return bPlayerTarget && !bWasEngaged && (LastEngagedTime < 0.0 || Now - LastEngagedTime >= ResetSeconds);
}

void UPDRaiderFlameState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	if (UPDHealthComponent* Health = Raider ? Raider->GetHealthComponent() : nullptr)
	{
		Health->OnLifeStateChanged.RemoveDynamic(this, &ThisClass::HandleLifeStateChanged);
	}
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(EngagementTimer);
	Super::EndPlay(EndPlayReason);
}

void UPDRaiderFlameState::HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState)
{
	if (NewState == EPDLifeState::Alive) return;
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(EngagementTimer);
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
		// The laugh is a voice, not the flame: an early stop (target lost around a corner) does not cut it off.
		const float FadeOut = GetFlameStats(GetOwner()).AttackLaughFadeOutSeconds;
		if (AttackLaughAudio && AttackLaughAudio->IsPlaying() && FadeOut > 0.0f)
		{
			AttackLaughAudio->FadeOut(FadeOut, 0.0f);
			bAttackLaughFadingOut = true;
		}
		return;
	}
	// Visual only: a dedicated server has no one to show the flame to (the damage uses the muzzle's position, not its effect).
	if (!Muzzle || GetNetMode() == NM_DedicatedServer) return;
	Muzzle->Activate(true);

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

void UPDRaiderFlameState::SetClosingRunActive(bool bActive)
{
	if (!GetOwner()->HasAuthority() || bClosingRun == bActive) return;
	bClosingRun = bActive;
	GetOwner()->ForceNetUpdate();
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
	// Still laughing from the last burst (fired again right after losing the target): keep it going, no restart.
	if (AttackLaughAudio && AttackLaughAudio->IsPlaying() && !bAttackLaughFadingOut) return;
	bAttackLaughFadingOut = false;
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
	DOREPLIFETIME(UPDRaiderFlameState, bClosingRun);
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
	PursuitTarget.Reset();
	LastSeenTime = -1.0;
	PursuitFrom = -1.0;
	bRushToLastSeen = false;
	SetPhase(EPhase::Waiting);
	NextApproach = 0.0;
	StrafeSide = 1.0f;
	Enemy->GetWorldTimerManager().SetTimer(UpdateTimer, this, &ThisClass::UpdateAttack, UpdateInterval, true);
}

void UPDRaiderFlameAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s flame ability ended (cancelled %d)"), *GetNameSafe(OwnerEnemy.Get()), bWasCancelled);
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
	UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s phase %d -> %d"), *GetNameSafe(OwnerEnemy.Get()), static_cast<int32>(Phase), static_cast<int32>(NextPhase));
	const bool bWasTaunting = Phase == EPhase::Recovery;
	Phase = NextPhase;
	PhaseEnd = Until;
	NextApproach = 0.0;
	const bool bTaunting = Phase == EPhase::Recovery;
	const bool bFiring = Phase == EPhase::Firing;
	if (!bFiring && FlameFocusController.IsValid())
	{
		FlameFocusController->ClearFocus(FlameFocusPriority);
		FlameFocusController.Reset();
	}
	// Once committed, target changes and StateTree exits cannot restart the burst or its audio.
	// With the corner chase on, the ability also ends itself once the target has been seen (see UpdateAttack).
	SetCanBeCanceled(!bFiring && !bTaunting && Phase != EPhase::Pursuit && !(Tuning.PursuitSeconds > 0.0f && LastSeenTime >= 0.0));
	if (UPDRaiderFlameState* State = FlameState.Get())
	{
		// The windup keeps the closing-run speed too, so it keeps the running grip and shoulder.
		State->SetClosingRunActive(Phase == EPhase::ClosingRun || (Phase == EPhase::Windup && Tuning.ClosingRunSpeed > 0.0f)
			|| (Phase == EPhase::Pursuit && bRushToLastSeen && Tuning.ClosingRunSpeed > 0.0f));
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
		if (Phase == EPhase::Pursuit)
		{
			if (Enemy->bIsCrouched) Enemy->UnCrouch();
			// Running to the last-seen spot after a burst uses the closing-run speed; the corner chase after it, Pursuit Speed.
			SetAttackMoveSpeed(bRushToLastSeen && Tuning.ClosingRunSpeed > 0.0f ? Tuning.ClosingRunSpeed : Tuning.PursuitSpeed);
		}
		else if (Phase == EPhase::ClosingRun || (Phase == EPhase::Windup && Tuning.ClosingRunSpeed > 0.0f))
		{
			// A crouched boss would run at the crouch speed with the crouched grip: stand up first.
			if (Enemy->bIsCrouched) Enemy->UnCrouch();
			SetAttackMoveSpeed(Tuning.ClosingRunSpeed);
		}
		else if (bFiring || bTaunting || Phase == EPhase::Reposition)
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
	const bool bHasTarget = IsValid(Target) && Controller->GetCurrentTarget() == Target && IsFlameVictim(Cast<APawn>(Target));
	if (bHasTarget)
	{
		LastAimLocation = Target->GetActorLocation();
		PursuitTarget = Target;
		LastSeenLocation = LastAimLocation;
		LastSeenVelocity = Target->GetVelocity() * FVector(1.0, 1.0, 0.0);
		LastSeenTime = Now;
		bRushToLastSeen = false;
		// The base controller drops a target the moment a wall hides it and cancels the attack; the boss decides itself
		// when to give up (after the corner chase), so the StateTree cannot cut the attack short meanwhile.
		if (Tuning.PursuitSeconds > 0.0f) SetCanBeCanceled(false);
	}
	const bool bPursuing = !bHasTarget && HasPursuitWindow(Now);
	// Lost from sight: aim and move toward where the target is predicted to be.
	const bool bLostTarget = !bHasTarget && LastSeenTime >= 0.0;
	FVector Predicted = FVector::ZeroVector;
	if (bLostTarget)
	{
		Predicted = GetPredictedTargetLocation(Now);
		LastAimLocation = Predicted;
	}
	if (Phase == EPhase::Firing)
	{
		// A burst always plays to its end, even when the target slips out of range or out of sight meanwhile.
		if (Now >= PhaseEnd)
		{
			if (bLostTarget && Tuning.bSkipTauntWhenTargetLost) StartRush(Now);
			else
			{
				// Taunt in place to the end; a lost target is then chased from its last-seen spot.
				StartTaunt(Now);
				if (bLostTarget) bRushToLastSeen = true;
			}
		}
		else
		{
			UpdateFlameFocus(*Enemy, *Controller, bHasTarget ? Target : nullptr, bLostTarget ? &Predicted : nullptr);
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
	if (Phase == EPhase::Recovery && Now < PhaseEnd)
	{
		// The taunt always plays to its end, even when the target is out of range or out of sight by now.
		return;
	}
	if (Phase == EPhase::Recovery && bLostTarget && !bRushToLastSeen)
	{
		// Lost during the taunt: run to the last-seen spot right after it.
		bRushToLastSeen = true;
		RushStartTime = -1.0;
		PursuitFrom = Now;
	}
	if (!bHasTarget)
	{
		if (bPursuing)
		{
			// Run to the predicted position around the corner; seeing the target again resumes the attack below.
			SetPhase(EPhase::Pursuit);
			if (Now >= NextApproach)
			{
				NextApproach = Now + UpdateInterval;
				if (bRushToLastSeen)
				{
					// First run to the last-seen spot; the chase window stays open until the boss gets there.
					if (RushStartTime < 0.0) RushStartTime = Now;
					const bool bArrived = FVector::DistSquared2D(Enemy->GetActorLocation(), LastSeenLocation)
						<= FMath::Square(Tuning.RushArrivalRadius);
					UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s rush to last seen: %.0f cm left, speed %.0f, %.1f s"), *GetNameSafe(Enemy),
						FVector::Dist2D(Enemy->GetActorLocation(), LastSeenLocation), Enemy->GetVelocity().Size2D(), Now - RushStartTime);
					if (!bArrived && Now - RushStartTime < Tuning.RushToLastSeenMaxSeconds
						&& RequestMove(*Enemy, *Controller, LastSeenLocation, Tuning.StepAcceptanceRadius, true))
					{
						PursuitFrom = Now;
						return;
					}
					bRushToLastSeen = false;
					PursuitFrom = Now;
					SetAttackMoveSpeed(Tuning.PursuitSpeed);
					if (UPDRaiderFlameState* RunState = FlameState.Get()) RunState->SetClosingRunActive(false);
				}
				// The predicted spot can be off the navmesh (open ground, edges): then head for where the target was last seen.
				const bool bAtPredicted = FVector::DistSquared2D(Enemy->GetActorLocation(), Predicted) <= FMath::Square(Tuning.StepAcceptanceRadius);
				if (!RequestMove(*Enemy, *Controller, Predicted, Tuning.StepAcceptanceRadius, true) && !bAtPredicted)
				{
					RequestMove(*Enemy, *Controller, LastSeenLocation, Tuning.StepAcceptanceRadius, true);
				}
			}
			return;
		}
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}
	if (Enemy->IsCoverHoldActive() || Controller->IsMovingToFirePosition())
	{
		SetPhase(EPhase::Waiting);
		StopApproach();
		return;
	}
	const double Distance = FVector::Dist(Enemy->GetActorLocation(), Target->GetActorLocation());
	const float StartRange = Tuning.GetAttackStartRange();
	if (Phase == EPhase::Recovery) SetPhase(EPhase::Reposition, Now + Tuning.RepositionTime);
	if (Phase == EPhase::Reposition && Now < PhaseEnd && Distance <= StartRange)
	{
		Advance(*Enemy, *Controller, Now);
		return;
	}

	// A runner crossing the start threshold during the windup can still be reached by the visible flame.
	if (Distance > (Phase == EPhase::Windup ? Tuning.Range : StartRange))
	{
		if (Phase == EPhase::ClosingRun && Now >= PhaseEnd) SetPhase(EPhase::Waiting);
		if (Phase != EPhase::ClosingRun)
		{
			// Start within one short run of firing range. Missing a run leaves a real break,
			// even if the StateTree cancels and reactivates this instanced ability.
			const float BaseScale = SavedMoveSpeedBase.IsSet() ? SavedSpeedScale : Enemy->GetMoveSpeedScale();
			if (Now >= NextClosingRun && Tuning.ClosingRunDuration > 0.0f && Tuning.ClosingRunSpeed > 0.0f &&
				Distance <= StartRange + Tuning.ClosingRunSpeed * BaseScale * Tuning.ClosingRunDuration)
			{
				SetPhase(EPhase::ClosingRun, Now + Tuning.ClosingRunDuration);
				NextClosingRun = PhaseEnd + Tuning.ClosingRunCooldown;
			}
			else SetPhase(EPhase::Waiting);
		}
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
	if (Phase != EPhase::Windup)
	{
		SetPhase(EPhase::Windup, Now + Tuning.Windup);
	}
	// Keep closing while raising the weapon. Stopping for the entire windup lets a runner
	// leave the cone before the first pulse even after a successful closing run.
	if (Distance > Tuning.FireStandOffDistance) Approach(*Enemy, *Controller, *Target, Now);
	else StopApproach();
	if (Now >= PhaseEnd)
	{
		StopApproach();
		SetPhase(EPhase::Firing, Now + Tuning.BurstDuration);
		SweepYaw = Enemy->GetActorRotation().Yaw;
		UpdateFlameFocus(*Enemy, *Controller, Target);
		Advance(*Enemy, *Controller, Now);
		NextPulse = Now + Tuning.PulseInterval;
		ApplyPulse(*Enemy, *Controller, *Muzzle);
	}
}

void UPDRaiderFlameAbility::StartTaunt(const double Now)
{
	SetPhase(EPhase::Recovery, Now + Tuning.TauntDuration);
	StopApproach();
	PursuitFrom = PhaseEnd;
	RushStartTime = -1.0;
}

void UPDRaiderFlameAbility::StartRush(const double Now)
{
	bRushToLastSeen = true;
	SetPhase(EPhase::Pursuit);
	StopApproach();
	RushStartTime = -1.0;
	PursuitFrom = Now;
}

bool UPDRaiderFlameAbility::HasPursuitWindow(const double Now) const
{
	const APawn* Target = Cast<APawn>(PursuitTarget.Get());
	return Tuning.PursuitSeconds > 0.0f && LastSeenTime >= 0.0 && Now - FMath::Max(LastSeenTime, PursuitFrom) <= Tuning.PursuitSeconds
		&& IsValid(Target) && IsFlameVictim(Target);
}

FVector UPDRaiderFlameAbility::GetPredictedTargetLocation(const double Now) const
{
	const float Ahead = FMath::Clamp(static_cast<float>(Now - LastSeenTime) + Tuning.PursuitLeadSeconds, 0.0f,
		Tuning.PursuitSeconds + Tuning.PursuitLeadSeconds);
	return LastSeenLocation + LastSeenVelocity * Ahead;
}

void UPDRaiderFlameAbility::UpdateFlameFocus(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor* Target,
	const FVector* AimPoint)
{
	const FVector Origin = Enemy.GetActorLocation();
	if (!Target && AimPoint)
	{
		// Out of sight: swing the flame toward where the target is predicted to come out.
		SweepYaw = FMath::FixedTurn(SweepYaw, (*AimPoint - Origin).Rotation().Yaw, Tuning.FlameSweepDegreesPerSecond * UpdateInterval);
	}
	else if (Target)
	{
		const FVector ToTarget = Target->GetActorLocation() - Origin;
		const FVector Forward = ToTarget.GetSafeNormal2D();
		const FVector Velocity = Target->GetVelocity() * FVector(1.0, 1.0, 0.0);
		const FVector Lateral = Velocity - Forward * FVector::DotProduct(Velocity, Forward);
		const FVector Lead = (Lateral * Tuning.FlameLeadTime).GetClampedToMaxSize(ToTarget.Size2D() * 0.5);
		SweepYaw = FMath::FixedTurn(SweepYaw, (ToTarget + Lead).Rotation().Yaw, Tuning.FlameSweepDegreesPerSecond * UpdateInterval);
	}
	// Turn the actual boss, so the existing replicated body and attached emitter show the
	// direction used by CanReach. Keep ordinary combat focus intact beneath this slot.
	Controller.SetFocalPoint(Origin + FRotator(0.0, SweepYaw, 0.0).Vector() * Tuning.Range, FlameFocusPriority);
	FlameFocusController = &Controller;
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
	const FVector Body = Enemy.GetActorLocation() + FVector(0.0, 0.0, GetFlameStats(&Enemy).BodyProbeHeight);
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
	const bool bFast = Phase == EPhase::ClosingRun || Phase == EPhase::Windup;
	NextApproach = Now + (bFast ? UpdateInterval : Tuning.ApproachRetrySeconds);
	float StopDistance = bFast ? Tuning.FireStandOffDistance : Tuning.Range * Tuning.ApproachStopRatio;
	if (bFast)
	{
		// At closing-run speed the boss slides on after the move ends: stop early by the braking distance (v^2 / 2a).
		const UCharacterMovementComponent* Movement = Enemy.GetCharacterMovement();
		const float Braking = Movement ? FMath::Max(Movement->GetMaxBrakingDeceleration(), 1.0f) : 2048.0f;
		StopDistance += Enemy.GetVelocity().SizeSquared2D() / (2.0f * Braking);
	}
	RequestMove(Enemy, Controller, Target.GetActorLocation(), FMath::Min(StopDistance, Tuning.GetAttackStartRange() * 0.9f), true);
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
	if (FVector::DistSquared2D(Enemy.GetActorLocation(), Goal) <= FMath::Square(AcceptanceRadius)) return false;

	FAIMoveRequest Request(Goal);
	Request.SetAcceptanceRadius(AcceptanceRadius);
	Request.SetReachTestIncludesAgentRadius(false);
	Request.SetAllowPartialPath(bAllowPartialPath);
	Request.SetProjectGoalLocation(true);
	Request.SetCanStrafe(true);
	const FPathFollowingRequestResult Result = Controller.MoveTo(Request);
	if (Result.Code != EPathFollowingRequestResult::RequestSuccessful)
	{
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s move request failed (%d)"), *GetNameSafe(&Enemy), static_cast<int32>(Result.Code));
		return false;
	}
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
