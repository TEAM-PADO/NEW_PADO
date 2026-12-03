#include "PDRaiderFlameAbility.h"

#include "AI/Navigation/NavigationTypes.h"
#include "AbilitySystemGlobals.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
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
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "TPSCharacterBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDRaiderFlame, Log, All);

static TAutoConsoleVariable<int32> CVarRaiderBossDebug(TEXT("PD.Raider.BossDebug"), 0,
	TEXT("1 = show the raider boss's phase, tactic and scores above its head (server, development builds)."));

namespace
{
	const FName MuzzleTag(TEXT("RaiderFlameMuzzle"));
	constexpr float UpdateInterval = 0.1f;
	constexpr EAIFocusPriority::Type FlameFocusPriority = EAIFocusPriority::LastFocusPriority + 1;

	// §57: the ranged base dropped its cover posture helpers in the AI rework. Same rules as the old
	// APDRangedEnemy::GetCoverHalfHeight / CanOccupyCoverPosture (git 97c714ee), kept here for the boss's own cover.
	float GetBossHalfHeight(const APDRangedEnemy& Enemy, const bool bCrouch)
	{
		const UCapsuleComponent* Capsule = Enemy.GetCapsuleComponent();
		const UCapsuleComponent* Defaults = Enemy.GetClass()->GetDefaultObject<APDRangedEnemy>()->GetCapsuleComponent();
		const float Height = bCrouch ? Enemy.GetCharacterMovement()->GetCrouchedHalfHeight() : Defaults->GetUnscaledCapsuleHalfHeight();
		return FMath::Max(Capsule->GetUnscaledCapsuleRadius(), Height) * Capsule->GetShapeScale();
	}

	bool CanBossOccupy(const APDRangedEnemy& Enemy, const FVector& FloorLocation, const bool bCrouch)
	{
		const UCapsuleComponent* Capsule = Enemy.GetCapsuleComponent();
		const float HalfHeight = GetBossHalfHeight(Enemy, bCrouch);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDRaiderBossCoverPosture), false, &Enemy);
		TArray<AActor*> Attached;
		Enemy.GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
		// Small inset avoids treating floor contact as penetration.
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(
			FMath::Max(1.0f, Capsule->GetScaledCapsuleRadius() - 1.0f), FMath::Max(1.0f, HalfHeight - 1.0f));
		return !Enemy.GetWorld()->OverlapBlockingTestByChannel(FloorLocation + FVector(0, 0, HalfHeight),
			FQuat::Identity, Capsule->GetCollisionObjectType(), Shape, Params,
			FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()));
	}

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

	/** True when something solid (not a pawn) blocks the line from Viewer's eyes to Point: a spot Viewer cannot shoot. */
	bool IsHiddenFrom(const UWorld& World, const AActor& Viewer, const FVector& Point, const AActor* AlsoIgnore)
	{
		FVector Eye;
		FRotator EyeRotation;
		Viewer.GetActorEyesViewPoint(Eye, EyeRotation);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderBossCover), false, &Viewer);
		if (AlsoIgnore) Params.AddIgnoredActor(AlsoIgnore);
		FHitResult Hit;
		return World.LineTraceSingleByChannel(Hit, Eye, Point, PDCollisionChannel::Weapon, Params) && !Cast<APawn>(Hit.GetActor());
	}

	/** §51: a body of BodyHeight standing on Floor is hidden at the waist and at HideRatio of its height. */
	bool IsBodyHiddenFrom(const UWorld& World, const AActor& Viewer, const FVector& Floor, const float BodyHeight,
		const float HideRatio, const AActor* AlsoIgnore)
	{
		return IsHiddenFrom(World, Viewer, Floor + FVector(0.0, 0.0, BodyHeight * 0.4f), AlsoIgnore)
			&& IsHiddenFrom(World, Viewer, Floor + FVector(0.0, 0.0, BodyHeight * HideRatio), AlsoIgnore);
	}

	/** §51: a full (not partial) path from the boss to Spot, no longer than the straight distance times MaxRatio. */
	bool HasWalkablePath(UWorld& World, const APDRangedEnemy& Enemy, const FVector& Spot, const float MaxRatio)
	{
		const FVector From = Enemy.GetNavAgentLocation();
		const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(&World, From, Spot,
			const_cast<APDRangedEnemy*>(&Enemy));
		if (!Path || !Path->IsValid() || Path->IsPartial()) return false;
		return Path->GetPathLength() <= FVector::Dist(From, Spot) * MaxRatio + 100.0f;
	}

	const TCHAR* PhaseName(const int32 Phase)
	{
		static const TCHAR* Names[] = {TEXT("Wait"), TEXT("ClosingRun"), TEXT("Windup"), TEXT("Firing"), TEXT("Taunt"), TEXT("Reposition"), TEXT("Pursuit")};
		return Phase >= 0 && Phase < UE_ARRAY_COUNT(Names) ? Names[Phase] : TEXT("?");
	}

	const TCHAR* TacticName(const EPDRaiderBossTactic Tactic)
	{
		switch (Tactic)
		{
		case EPDRaiderBossTactic::Flank: return TEXT("Flank");
		case EPDRaiderBossTactic::Cover: return TEXT("Cover");
		case EPDRaiderBossTactic::Opening: return TEXT("Opening");
		case EPDRaiderBossTactic::Ambush: return TEXT("Ambush");
		case EPDRaiderBossTactic::Cutoff: return TEXT("Cutoff");
		default: return TEXT("Direct");
		}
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
	for (UAudioComponent* Audio : {BackupCallAudio.Get(), TauntAudio.Get(), AttackLaughAudio.Get(), BarkAudio.Get()})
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

bool UPDRaiderFlameState::TryBark(const EPDRaiderBossBark Bark, const float Cooldown, const float Gap)
{
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetOwner());
	if (!Raider || !Raider->HasAuthority() || !Raider->IsAlive()) return false;
	const double Now = GetServerTime(*GetWorld());
	const double* Last = LastBarkTimes.Find(Bark);
	if ((Last && Now - *Last < Cooldown) || (LastAnyBarkTime >= 0.0 && Now - LastAnyBarkTime < Gap)) return false;
	// Other voices (taunt, backup shout) keep the floor: the bark waits for the next chance.
	if (TauntStartAndDuration.Y > 0.0 && GetElapsedSince(*GetWorld(), TauntStartAndDuration.X) < TauntStartAndDuration.Y) return false;
	LastBarkTimes.Add(Bark, Now);
	LastAnyBarkTime = Now;
	BarkTypeAndTime = FVector2D(static_cast<double>(Bark), Now);
	UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s bark %s"), *GetNameSafe(Raider), *UEnum::GetValueAsString(Bark));
	OnRep_Bark();
	GetOwner()->ForceNetUpdate();
	return true;
}

void UPDRaiderFlameState::OnRep_Bark()
{
	if (BarkTypeAndTime.Y < 0.0 || GetNetMode() == NM_DedicatedServer) return;
	const TObjectPtr<USoundBase>* Found = BarkSounds.Find(static_cast<EPDRaiderBossBark>(FMath::RoundToInt(BarkTypeAndTime.X)));
	USoundBase* Sound = Found ? Found->Get() : nullptr;
	if (!Sound) return;
	// A late joiner starts mid-bark, or not at all once it is over; a shout or taunt already playing is not talked over.
	const float Offset = GetElapsedSince(*GetWorld(), BarkTypeAndTime.Y);
	if (Offset >= Sound->GetDuration()) return;
	for (const UAudioComponent* Voice : {BackupCallAudio.Get(), TauntAudio.Get()})
	{
		if (Voice && Voice->IsPlaying()) return;
	}
	if (!BarkAudio) BarkAudio = CreateVoiceAudio(TEXT("RaiderBarkAudio"), Sound);
	const FPDRaiderFlameStats& Stats = GetFlameStats(GetOwner());
	AttachVoiceToHead(*BarkAudio);
	SetVoiceAttenuation(*BarkAudio, Stats.VoiceFullVolumeRadius, Stats.VoiceFalloffDistance);
	BarkAudio->SetSound(Sound);
	BarkAudio->Play(Offset);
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
	DOREPLIFETIME(UPDRaiderFlameState, BarkTypeAndTime);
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
	PursuitTarget.Reset();
	CommittedTarget.Reset();
	bHoldingTargetFocus = false;
	LastSeenTime = -1.0;
	ChaseTime = -1.0;
	PursuitFrom = -1.0;
	bRushToLastSeen = false;
	SetPhase(EPhase::Waiting);
	NextApproach = 0.0;
	StrafeSide = 1.0f;
	Tactic = EPDRaiderBossTactic::Direct;
	NextDecision = 0.0;
	CoverWaitUntil = -1.0;
	CoverStreak = 0;
	bCoverCrouch = false;
	bCrouchedForCover = false;
	bTacticCoverHold = false;
	TauntStartedAt = -1.0;
	PeekStage = EPeekStage::None;
	PeekTimes.Reset();
	PeekTarget.Reset();
	CircleStage = ECircleStage::None;
	LostSightings.Reset();
	bPrevHadTarget = false;
	VisibleSince = -1.0;
	Enemy->GetWorldTimerManager().SetTimer(UpdateTimer, this, &ThisClass::UpdateAttack, UpdateInterval, true);
}

void UPDRaiderFlameAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s flame ability ended (cancelled %d)"), *GetNameSafe(OwnerEnemy.Get()), bWasCancelled);
	if (APDRangedEnemy* Enemy = OwnerEnemy.Get())
	{
		Enemy->GetWorldTimerManager().ClearTimer(UpdateTimer);
	}
	SetPhase(EPhase::Waiting);
	StopApproach();
	StandFromTacticCover();
	FlameState.Reset();
	OwnerEnemy.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UPDRaiderFlameAbility::SetPhase(EPhase NextPhase, double Until)
{
	if (Phase == NextPhase) return;
	UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s phase %d -> %d"), *GetNameSafe(OwnerEnemy.Get()), static_cast<int32>(Phase), static_cast<int32>(NextPhase));
	const bool bWasTaunting = Phase == EPhase::Recovery;
	// Any phase but waiting (closing run, windup, burst, taunt, pursuit) is done standing (§51).
	if (NextPhase != EPhase::Waiting) StandFromTacticCover();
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
	// Once committed, target changes and the AI brain leaving combat cannot restart the burst or its audio.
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

void UPDRaiderFlameAbility::StandFromTacticCover()
{
	APDRangedEnemy* Enemy = OwnerEnemy.Get();
	bTacticCoverHold = false;
	if (!bCrouchedForCover) return;
	bCrouchedForCover = false;
	if (Enemy) Enemy->SetCrouchStance(false);
}

bool UPDRaiderFlameAbility::HasPeekPattern(TArray<double>& InPeekTimes, const double Now, const float Window, const int32 Count)
{
	InPeekTimes.RemoveAll([Now, Window](const double Time) { return Now - Time > Window; });
	return Count > 0 && InPeekTimes.Num() >= Count;
}

void UPDRaiderFlameAbility::TrackPeeks(const bool bHasTarget, const double Now)
{
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	if (PeekTarget.Get() != PursuitTarget.Get())
	{
		// Another target: its history is not this one's.
		PeekTimes.Reset();
		LostSightings.Reset();
		PeekTarget = PursuitTarget;
	}
	if (!bHasTarget && bPrevHadTarget && LastSeenTime >= 0.0)
	{
		// §55: where the target slipped out of sight. Places with no wall in between are one place (the newer one is kept).
		const APDRangedEnemy* Owner = OwnerEnemy.Get();
		bool bSamePlace = false;
		if (Owner && LostSightings.Num() > 0)
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderBossCircle), false, Owner);
			if (const AActor* Lost = PursuitTarget.Get()) Params.AddIgnoredActor(Lost);
			FHitResult Hit;
			const FVector Lift(0.0, 0.0, 100.0);
			bSamePlace = !Owner->GetWorld()->LineTraceSingleByChannel(Hit, LostSightings.Last().Location + Lift, LastSeenLocation + Lift,
				PDCollisionChannel::Weapon, Params) || Cast<APawn>(Hit.GetActor()) != nullptr;
		}
		if (bSamePlace) LostSightings.Last() = {Now, LastSeenLocation, LastSeenVelocity};
		else LostSightings.Add({Now, LastSeenLocation, LastSeenVelocity});
	}
	if (bHasTarget && !bPrevHadTarget)
	{
		VisibleSince = Now;
		if (PeekStage != EPeekStage::None) EndPeekCounter(false);   // it came out: the usual attack takes over (history kept)
		if (CircleStage != ECircleStage::None) EndCircleCounter(false);
	}
	else if (!bHasTarget && bPrevHadTarget && VisibleSince >= 0.0)
	{
		const double Exposure = Now - VisibleSince;
		const float Damage = GetRecentDamage(Now, static_cast<float>(Exposure) + 0.3f);
		const APDRangedEnemy* Enemy = OwnerEnemy.Get();
		const float Distance = Enemy ? static_cast<float>(FVector::Dist2D(Enemy->GetActorLocation(), LastSeenLocation)) : 0.0f;
		if (T.bPeekCounter && Exposure <= T.PeekMaxExposure && Damage >= T.PeekMinDamage && Distance >= T.PeekMinDistance)
		{
			PeekTimes.Add(Now);
			UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s peek %d (seen %.1f s, hit %.1f)"), *GetNameSafe(OwnerEnemy.Get()), PeekTimes.Num(), Exposure, Damage);
		}
		VisibleSince = -1.0;
	}
	bPrevHadTarget = bHasTarget;
}

void UPDRaiderFlameAbility::EndPeekCounter(const bool bClearHistory)
{
	if (PeekStage != EPeekStage::None)
	{
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s peek counter ends (%s)"), *GetNameSafe(OwnerEnemy.Get()), bClearHistory ? TEXT("done") : TEXT("target seen"));
	}
	PeekStage = EPeekStage::None;
	if (bClearHistory) PeekTimes.Reset();
	if (Tactic == EPDRaiderBossTactic::Ambush || Tactic == EPDRaiderBossTactic::Flank) Tactic = EPDRaiderBossTactic::Direct;
	NextDecision = 0.0;
	if (FlameFocusController.IsValid() && Phase != EPhase::Firing)
	{
		FlameFocusController->ClearFocus(FlameFocusPriority);
		FlameFocusController.Reset();
	}
}

bool UPDRaiderFlameAbility::FindAmbushSpot(const APDRangedEnemy& Enemy, const AActor& Target, FVector& OutSpot) const
{
	UWorld* World = Enemy.GetWorld();
	const UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Nav) return false;
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	const FVector Corner = LastSeenLocation;
	const FVector Boss = Enemy.GetActorLocation();
	const float Reach = Tuning.Range * T.AmbushRangeFraction;
	const float StandHeight = GetBossHalfHeight(Enemy, false) * 2.0f;
	TArray<TPair<float, FVector>, TInlineAllocator<24>> Candidates;
	for (const float Ring : {Tuning.Range * 0.35f, Tuning.Range * 0.6f})
	{
		for (int32 Step = 0; Step < 12; ++Step)
		{
			FNavLocation Projected;
			const FVector Candidate = Corner + FVector(1.0, 0.0, 0.0).RotateAngleAxis(Step * 30.0f, FVector::UpVector) * Ring;
			if (!Nav->ProjectPointToNavigation(Candidate, Projected, FVector(100.0, 100.0, 250.0))) continue;
			const FVector Spot = Projected.Location;
			if (FVector::Dist2D(Spot, Corner) > Reach) continue;
			// Out of the peeking target's sight, so it cannot just shoot the boss from cover again.
			if (!IsBodyHiddenFrom(*World, Target, Spot, StandHeight, T.CoverHideHeightRatio, &Enemy)) continue;
			Candidates.Emplace(FVector::Dist2D(Spot, Boss), Spot);
		}
	}
	Candidates.Sort([](const TPair<float, FVector>& A, const TPair<float, FVector>& B) { return A.Key < B.Key; });
	for (int32 Index = 0; Index < FMath::Min(Candidates.Num(), T.CoverMaxPathChecks); ++Index)
	{
		if (HasWalkablePath(*World, Enemy, Candidates[Index].Value, T.CoverPathMaxRatio))
		{
			OutSpot = Candidates[Index].Value;
			return true;
		}
	}
	return false;
}

bool UPDRaiderFlameAbility::UpdatePeekCounter(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Hidden, const double Now)
{
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	UPDRaiderFlameState* State = FlameState.Get();
	const float Arrive = FMath::Max(Tuning.StepAcceptanceRadius * 3.0f, 60.0f);
	auto StartFlank = [&]() -> bool
	{
		FVector Spot;
		if (!FindFlankSpot(Enemy, Hidden, Spot))
		{
			EndPeekCounter(true);
			return false;
		}
		PeekStage = EPeekStage::Flank;
		PeekStageEnd = Now + T.PeekFlankSeconds;
		Tactic = EPDRaiderBossTactic::Flank;
		TacticGoal = Spot;
		NextApproach = 0.0;
		if (FlameFocusController.IsValid()) { FlameFocusController->ClearFocus(FlameFocusPriority); FlameFocusController.Reset(); }
		if (State) State->TryBark(EPDRaiderBossBark::Flank, T.BarkCooldown, T.BarkGap);
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s peek counter: flank to %s"), *GetNameSafe(&Enemy), *Spot.ToCompactString());
		return true;
	};

	if (PeekStage == EPeekStage::None)
	{
		StandFromTacticCover();
		FVector Spot;
		if (FindAmbushSpot(Enemy, Hidden, Spot))
		{
			PeekStage = EPeekStage::ToAmbush;
			PeekStageEnd = Now + T.AmbushMaxTravelSeconds;
			Tactic = EPDRaiderBossTactic::Ambush;
			TacticGoal = Spot;
			NextApproach = 0.0;
			if (State) State->TryBark(EPDRaiderBossBark::Ambush, T.BarkCooldown, T.BarkGap);
			UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s peek counter: ambush at %s (corner %s)"), *GetNameSafe(&Enemy), *Spot.ToCompactString(),
				*LastSeenLocation.ToCompactString());
		}
		else if (!StartFlank())
		{
			return false;
		}
	}

	const bool bAtGoal = FVector::DistSquared2D(Enemy.GetActorLocation(), TacticGoal) <= FMath::Square(Arrive);
	if (PeekStage == EPeekStage::ToAmbush && bAtGoal)
	{
		PeekStage = EPeekStage::Ambush;
		PeekStageEnd = Now + T.AmbushHoldSeconds;
		StopApproach();
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s peek counter: waiting at the corner"), *GetNameSafe(&Enemy));
	}
	else if (PeekStage != EPeekStage::Ambush && Now >= PeekStageEnd)
	{
		// Could not reach the ambush spot in time, or the flank leg is over.
		if (PeekStage == EPeekStage::ToAmbush) { if (!StartFlank()) return false; }
		else { EndPeekCounter(true); return false; }
	}
	if (PeekStage == EPeekStage::Ambush && Now >= PeekStageEnd)
	{
		if (!StartFlank()) return false;
	}
	if (PeekStage == EPeekStage::Flank && FVector::DistSquared2D(Enemy.GetActorLocation(), TacticGoal) <= FMath::Square(Arrive))
	{
		EndPeekCounter(true);
		return false;
	}

	SetPhase(EPhase::Waiting);
	SetAttackMoveSpeed(T.TacticMoveSpeed);
	if (PeekStage == EPeekStage::Ambush)
	{
		// Watch the corner: the attack starts the moment the target shows again (the usual in-range flow).
		Controller.SetFocalPoint(LastSeenLocation + FVector(0.0, 0.0, 60.0), FlameFocusPriority);
		FlameFocusController = &Controller;
	}
	else if (Now >= NextApproach)
	{
		NextApproach = Now + 0.5;
		if (!RequestMove(Enemy, Controller, TacticGoal, Arrive * 0.5f, false))
		{
			if (PeekStage == EPeekStage::ToAmbush) { if (!StartFlank()) return false; }
			else { EndPeekCounter(true); return false; }
		}
	}
#if ENABLE_DRAW_DEBUG
	if (CVarRaiderBossDebug.GetValueOnGameThread() > 0)
	{
		// Orange = ambush spot, blue = flank spot.
		const FColor Color = PeekStage == EPeekStage::Flank ? FColor(60, 140, 255) : FColor(255, 150, 40);
		DrawDebugSphere(Enemy.GetWorld(), TacticGoal + FVector(0.0, 0.0, 20.0), 40.0f, 12, Color, false, UpdateInterval * 1.5f, 0, 3.0f);
		DrawDebugLine(Enemy.GetWorld(), Enemy.GetActorLocation(), TacticGoal + FVector(0.0, 0.0, 20.0), Color, false, UpdateInterval * 1.5f, 0, 2.0f);
	}
#endif
	return true;
}

bool UPDRaiderFlameAbility::DetectCircling(const TArray<FVector>& Points, const TArray<FVector>& Velocities, const int32 MinCount,
	const float MinSweepDegrees, FVector& OutCenter, float& OutRadius, int32& OutDirection)
{
	if (Points.Num() < FMath::Max(MinCount, 3) || Velocities.Num() != Points.Num()) return false;
	FVector Center = FVector::ZeroVector;
	for (const FVector& Point : Points) Center += Point;
	Center /= Points.Num();
	float Radius = 0.0f;
	for (const FVector& Point : Points) Radius += static_cast<float>(FVector::Dist2D(Point, Center));
	Radius /= Points.Num();
	if (Radius < 100.0f) return false;
	// Going round a building turns the target's heading at every corner (round the end of a thin wall: a U-turn). A heading
	// is the target's velocity when it slipped away (or, standing still, the way from the place before). The way round
	// (§56) is the side the heading passes the middle on, which must stay the same: going back and forth flips it.
	TArray<float, TInlineAllocator<16>> Headings;
	int32 Sign = 0;
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		FVector Way = Velocities[Index] * FVector(1.0, 1.0, 0.0);
		if (Way.SizeSquared() < FMath::Square(100.0f) && Index > 0) Way = (Points[Index] - Points[Index - 1]) * FVector(1.0, 1.0, 0.0);
		if (Way.SizeSquared() < 1.0) continue;
		const FVector Out = (Points[Index] - Center) * FVector(1.0, 1.0, 0.0);
		const double Side = Out.X * Way.Y - Out.Y * Way.X;
		if (FMath::Abs(Side) > Out.Size() * Way.Size() * 0.2)   // clearly passing the middle on one side
		{
			const int32 SideSign = Side > 0.0 ? 1 : -1;
			if (Sign != 0 && SideSign != Sign) return false;
			Sign = SideSign;
		}
		Headings.Add(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)));
	}
	if (Sign == 0) return false;
	float Sweep = 0.0f;
	for (int32 Index = 1; Index < Headings.Num(); ++Index)
	{
		const float Step = FMath::Abs(FMath::FindDeltaAngleDegrees(Headings[Index - 1], Headings[Index]));
		if (Step >= 5.0f) Sweep += Step;
	}
	if (Sweep < MinSweepDegrees) return false;
	OutCenter = Center;
	OutRadius = Radius;
	OutDirection = Sign;
	return true;
}

bool UPDRaiderFlameAbility::FindCutoffSpot(const APDRangedEnemy& Enemy, FVector& OutSpot) const
{
	UWorld* World = Enemy.GetWorld();
	const UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Nav) return false;
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	const FVector From = Enemy.GetNavAgentLocation();
	const float MaxLength = FMath::Max(T.TacticMoveSpeed, Tuning.PursuitSpeed) * T.CutoffMaxTravelSeconds;
	const float LastYaw = FMath::RadiansToDegrees(FMath::Atan2(LastSeenLocation.Y - CircleCenter.Y, LastSeenLocation.X - CircleCenter.X));
	for (float Lead = T.CutoffLeadDegrees; Lead <= T.CutoffLeadDegrees + 120.0f; Lead += 40.0f)
	{
		const float Yaw = FMath::DegreesToRadians(LastYaw + CircleDirection * Lead);
		for (const float Scale : {1.0f, 1.25f, 0.8f})
		{
			FNavLocation Projected;
			const FVector Candidate(CircleCenter.X + FMath::Cos(Yaw) * CircleRadius * Scale, CircleCenter.Y + FMath::Sin(Yaw) * CircleRadius * Scale,
				LastSeenLocation.Z);
			if (!Nav->ProjectPointToNavigation(Candidate, Projected, FVector(150.0, 150.0, 300.0))) continue;
			const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, From, Projected.Location,
				const_cast<APDRangedEnemy*>(&Enemy));
			if (!Path || !Path->IsValid() || Path->IsPartial() || Path->GetPathLength() > MaxLength) continue;
			// The way there must not follow the target's trail past where it was last seen (that is just the chase again).
			bool bFollowsTrail = false;
			for (int32 Index = 1; Index < Path->PathPoints.Num() && !bFollowsTrail; ++Index)
			{
				const FVector A = Path->PathPoints[Index - 1];
				const FVector B = Path->PathPoints[Index];
				if (FVector::Dist2D(B, From) < 300.0f) continue;   // the boss may already stand near that spot
				bFollowsTrail = FMath::PointDistToSegment(LastSeenLocation * FVector(1, 1, 0), A * FVector(1, 1, 0), B * FVector(1, 1, 0)) < 200.0f;
			}
			if (bFollowsTrail) break;   // a larger lead swings the meeting point further round
			OutSpot = Projected.Location;
			return true;
		}
	}
	return false;
}

bool UPDRaiderFlameAbility::FindCornerHoldSpot(const APDRangedEnemy& Enemy, FVector& OutSpot) const
{
	UWorld* World = Enemy.GetWorld();
	const UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Nav) return false;
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	TArray<FVector, TInlineAllocator<16>> Ring;
	for (int32 Step = 0; Step < 16; ++Step)
	{
		FNavLocation Projected;
		const float Yaw = FMath::DegreesToRadians(Step * 22.5f);
		const FVector Candidate(CircleCenter.X + FMath::Cos(Yaw) * CircleRadius * 1.1f, CircleCenter.Y + FMath::Sin(Yaw) * CircleRadius * 1.1f,
			LastSeenLocation.Z);
		if (Nav->ProjectPointToNavigation(Candidate, Projected, FVector(150.0, 150.0, 300.0))) Ring.Add(Projected.Location);
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderBossCorner), false, &Enemy);
	if (const AActor* Lost = PursuitTarget.Get()) Params.AddIgnoredActor(Lost);
	const FVector Eye(0.0, 0.0, 150.0);
	TArray<TPair<int32, FVector>, TInlineAllocator<16>> Scored;
	for (const FVector& Spot : Ring)
	{
		int32 Seen = 0;
		for (const FVector& Other : Ring)
		{
			FHitResult Hit;
			if (&Other != &Spot && !World->LineTraceSingleByChannel(Hit, Spot + Eye, Other + Eye, PDCollisionChannel::Weapon, Params)) ++Seen;
		}
		Scored.Emplace(Seen, Spot);
	}
	const FVector Boss = Enemy.GetActorLocation();
	Scored.Sort([&Boss](const TPair<int32, FVector>& A, const TPair<int32, FVector>& B)
	{
		return A.Key != B.Key ? A.Key > B.Key : FVector::DistSquared2D(A.Value, Boss) < FVector::DistSquared2D(B.Value, Boss);
	});
	const float MaxLength = FMath::Max(T.TacticMoveSpeed, Tuning.PursuitSpeed) * T.CutoffMaxTravelSeconds;
	for (int32 Index = 0; Index < FMath::Min(Scored.Num(), T.CoverMaxPathChecks); ++Index)
	{
		const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, Enemy.GetNavAgentLocation(),
			Scored[Index].Value, const_cast<APDRangedEnemy*>(&Enemy));
		if (Path && Path->IsValid() && !Path->IsPartial() && Path->GetPathLength() <= MaxLength)
		{
			OutSpot = Scored[Index].Value;
			return true;
		}
	}
	return false;
}

void UPDRaiderFlameAbility::EndCircleCounter(const bool bClearHistory)
{
	if (CircleStage != ECircleStage::None)
	{
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s circle counter ends (%s)"), *GetNameSafe(OwnerEnemy.Get()), bClearHistory ? TEXT("done") : TEXT("target seen"));
	}
	CircleStage = ECircleStage::None;
	if (bClearHistory) LostSightings.Reset();
	if (Tactic == EPDRaiderBossTactic::Cutoff) Tactic = EPDRaiderBossTactic::Direct;
	NextDecision = 0.0;
	if (FlameFocusController.IsValid() && Phase != EPhase::Firing)
	{
		FlameFocusController->ClearFocus(FlameFocusPriority);
		FlameFocusController.Reset();
	}
}

bool UPDRaiderFlameAbility::UpdateCircleCounter(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const double Now)
{
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	const float Arrive = FMath::Max(Tuning.StepAcceptanceRadius * 3.0f, 60.0f);
	auto SetWatch = [this](const FVector& From)
	{
		// The target comes round from behind its own direction of travel.
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(From.Y - CircleCenter.Y, From.X - CircleCenter.X)) - CircleDirection * 70.0f;
		CircleWatchPoint = FVector(CircleCenter.X + FMath::Cos(FMath::DegreesToRadians(Yaw)) * CircleRadius,
			CircleCenter.Y + FMath::Sin(FMath::DegreesToRadians(Yaw)) * CircleRadius, From.Z + 60.0);
	};
	auto StartHold = [&]() -> bool
	{
		FVector Spot;
		if (!FindCornerHoldSpot(Enemy, Spot))
		{
			EndCircleCounter(true);
			return false;
		}
		CircleStage = ECircleStage::ToHold;
		CircleStageEnd = Now + T.CutoffMaxTravelSeconds;
		Tactic = EPDRaiderBossTactic::Cutoff;
		TacticGoal = Spot;
		NextApproach = 0.0;
		SetWatch(Spot);
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s circle counter: corner hold at %s"), *GetNameSafe(&Enemy), *Spot.ToCompactString());
		return true;
	};

	if (CircleStage == ECircleStage::None)
	{
		StandFromTacticCover();
		if (PeekStage != EPeekStage::None) EndPeekCounter(false);
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s circle detected (%d places, radius %.0f, dir %d, middle %s)"), *GetNameSafe(&Enemy),
			LostSightings.Num(), CircleRadius, CircleDirection, *CircleCenter.ToCompactString());
		FVector Spot;
		if (FindCutoffSpot(Enemy, Spot))
		{
			CircleStage = ECircleStage::Cutoff;
			CircleStageEnd = Now + T.CutoffMaxTravelSeconds;
			Tactic = EPDRaiderBossTactic::Cutoff;
			TacticGoal = Spot;
			NextApproach = 0.0;
			if (UPDRaiderFlameState* State = FlameState.Get()) State->TryBark(EPDRaiderBossBark::Flank, T.BarkCooldown, T.BarkGap);
			UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s circle counter: cutoff at %s"), *GetNameSafe(&Enemy), *Spot.ToCompactString());
		}
		else if (!StartHold()) return false;
	}

	const bool bAtGoal = FVector::DistSquared2D(Enemy.GetActorLocation(), TacticGoal) <= FMath::Square(Arrive);
	if (CircleStage == ECircleStage::Cutoff && (bAtGoal || Now >= CircleStageEnd))
	{
		if (!StartHold()) return false;
	}
	if (CircleStage == ECircleStage::ToHold)
	{
		if (FVector::DistSquared2D(Enemy.GetActorLocation(), TacticGoal) <= FMath::Square(Arrive))
		{
			CircleStage = ECircleStage::Hold;
			CircleStageEnd = Now + T.CornerHoldSeconds;
			StopApproach();
			UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s circle counter: holding the corner"), *GetNameSafe(&Enemy));
		}
		else if (Now >= CircleStageEnd)
		{
			EndCircleCounter(true);
			return false;
		}
	}
	if (CircleStage == ECircleStage::Hold && Now >= CircleStageEnd)
	{
		EndCircleCounter(true);
		return false;
	}

	SetPhase(EPhase::Waiting);
	SetAttackMoveSpeed(FMath::Max(T.TacticMoveSpeed, Tuning.PursuitSpeed));
	if (CircleStage == ECircleStage::Hold)
	{
		Controller.SetFocalPoint(CircleWatchPoint, FlameFocusPriority);
		FlameFocusController = &Controller;
	}
	else if (Now >= NextApproach)
	{
		NextApproach = Now + 0.5;
		if (!RequestMove(Enemy, Controller, TacticGoal, Arrive * 0.5f, false))
		{
			if (CircleStage == ECircleStage::Cutoff) { if (!StartHold()) return false; }
			else { EndCircleCounter(true); return false; }
		}
	}
#if ENABLE_DRAW_DEBUG
	if (CVarRaiderBossDebug.GetValueOnGameThread() > 0)
	{
		// Purple = cutoff / corner-hold spot, with the middle of the circled building.
		const FColor Color(170, 60, 255);
		DrawDebugSphere(Enemy.GetWorld(), TacticGoal + FVector(0.0, 0.0, 20.0), 40.0f, 12, Color, false, UpdateInterval * 1.5f, 0, 3.0f);
		DrawDebugLine(Enemy.GetWorld(), Enemy.GetActorLocation(), TacticGoal + FVector(0.0, 0.0, 20.0), Color, false, UpdateInterval * 1.5f, 0, 2.0f);
		DrawDebugCircle(Enemy.GetWorld(), CircleCenter + FVector(0.0, 0.0, 30.0), CircleRadius, 32, Color, false, UpdateInterval * 1.5f, 0, 2.0f,
			FVector(1, 0, 0), FVector(0, 1, 0), false);
	}
#endif
	return true;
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
	ShowDebug(*Enemy, FString::Printf(TEXT("%s | %s | %s | hit %.0f"), PhaseName(static_cast<int32>(Phase)), TacticName(Tactic), *LastScores,
		GetRecentDamage(Now, Tuning.Tactics.HitReactWindow)));
	bool bHasTarget = IsValid(Target) && Controller->GetCurrentTarget() == Target && IsFlameVictim(Cast<APawn>(Target));
	// Hiding in its own cover (§51) the boss keeps its target. The old ranged base held the controller's target while the boss
	// held cover; the new controller only keeps a target it currently sees (§57).
	if (!bHasTarget && bTacticCoverHold)
	{
		if (AActor* Held = PursuitTarget.Get(); IsValid(Held) && IsFlameVictim(Cast<APawn>(Held)))
		{
			Target = Held;
			bHasTarget = true;
		}
	}
	// The shared target choice takes whoever is nearest every refresh, so two players at nearly the same distance flip it back
	// and forth. Stay on the one being attacked while it is in view and not clearly farther.
	AActor* Committed = CommittedTarget.Get();
	if (bHasTarget && Committed && Committed != Target && Tuning.TargetSwitchMargin > 0.0f && IsFlameVictim(Cast<APawn>(Committed))
		&& FVector::Dist(Enemy->GetActorLocation(), Committed->GetActorLocation())
			<= FVector::Dist(Enemy->GetActorLocation(), Target->GetActorLocation()) + Tuning.TargetSwitchMargin
		&& CanSee(*Enemy, *Committed))
	{
		Target = Committed;
		// The controller already turned its focus to the other player: hold the boss's gaze (the burst aims on its own).
		if (Phase != EPhase::Firing)
		{
			Controller->SetFocus(Committed, FlameFocusPriority);
			FlameFocusController = Controller;
		}
		bHoldingTargetFocus = true;
	}
	else if (bHoldingTargetFocus)
	{
		bHoldingTargetFocus = false;
		if (Phase != EPhase::Firing && FlameFocusController.IsValid())
		{
			FlameFocusController->ClearFocus(FlameFocusPriority);
			FlameFocusController.Reset();
		}
	}
	// §50: turn on the player who hurt the boss clearly more than the current target (not mid-burst or mid-taunt).
	if (bHasTarget && Tuning.Tactics.bEnabled && Phase != EPhase::Firing && Phase != EPhase::Recovery)
	{
		if (AActor* Threat = PickThreatTarget(*Enemy, Target, Now))
		{
			if (Threat != CommittedTarget.Get())
			{
				UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s turns on %s (most damage)"), *GetNameSafe(Enemy), *GetNameSafe(Threat));
				if (UPDRaiderFlameState* BarkState = FlameState.Get())
				{
					BarkState->TryBark(EPDRaiderBossBark::SwitchTarget, Tuning.Tactics.BarkCooldown, Tuning.Tactics.BarkGap);
				}
			}
			Target = Threat;
			CommittedTarget = Threat;
			Controller->SetFocus(Threat, FlameFocusPriority);
			FlameFocusController = Controller;
			bHoldingTargetFocus = true;
		}
	}
	if (bHasTarget && Target != Committed && !bHoldingTargetFocus)
	{
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s attacks %s"), *GetNameSafe(Enemy), *GetNameSafe(Target));
		CommittedTarget = Target;
	}
	if (bHasTarget)
	{
		LastAimLocation = Target->GetActorLocation();
		PursuitTarget = Target;
		LastSeenLocation = LastAimLocation;
		LastSeenVelocity = Target->GetVelocity() * FVector(1.0, 1.0, 0.0);
		LastSeenTime = Now;
		ChaseLocation = LastSeenLocation;
		ChaseVelocity = LastSeenVelocity;
		ChaseTime = Now;
		bRushToLastSeen = false;
		// The base controller drops a target the moment a wall hides it and cancels the attack; the boss decides itself
		// when to give up (after the corner chase), so the AI brain cannot cut the attack short meanwhile.
		if (Tuning.PursuitSeconds > 0.0f) SetCanBeCanceled(false);
	}
	TrackPeeks(bHasTarget, Now);
	const bool bPursuing = !bHasTarget && HasPursuitWindow(Now);
	// Lost from sight: aim and move toward where the target is predicted to be.
	const bool bLostTarget = !bHasTarget && LastSeenTime >= 0.0;
	if (bLostTarget)
	{
		const APawn* Lost = Cast<APawn>(PursuitTarget.Get());
		// §56: just round the corner the boss still knows where the target went (a short grace, not wall hacks).
		if (Now - LastSeenTime <= Tuning.PursuitTrueTrackSeconds && IsValid(Lost) && IsFlameVictim(Lost))
		{
			ChaseLocation = Lost->GetActorLocation();
			ChaseVelocity = Lost->GetVelocity() * FVector(1.0, 1.0, 0.0);
			ChaseTime = Now;
		}
		// §56: while chasing, see all around, so a target coming out beside or behind the boss is found at once.
		if (Tuning.bAllAroundSightWhilePursuing && (bPursuing || bRushToLastSeen))
		{
			if (UPDRaiderStatsComponent* Stats = Enemy->FindComponentByClass<UPDRaiderStatsComponent>()) Stats->KeepAllAroundSight(Now + 0.5);
		}
	}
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
			else if (!bLostTarget && Tuning.Tactics.bEnabled
				&& GetRecentDamage(Now, Tuning.Tactics.HitReactWindow) >= Tuning.Tactics.HitReactDamage)
			{
				// §50: under fire there is no standing taunt; move on and pick a tactic right away.
				UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s skips the taunt (under fire)"), *GetNameSafe(Enemy));
				SetPhase(EPhase::Reposition, Now + Tuning.RepositionTime);
				NextDecision = 0.0;
			}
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
	if (Phase == EPhase::Recovery && Now < PhaseEnd && Tuning.Tactics.bEnabled && Tuning.Tactics.bInterruptTauntOnHeavyHit
		&& TauntStartedAt >= 0.0 && GetRecentDamage(Now, static_cast<float>(Now - TauntStartedAt) + 0.01f) >= Tuning.Tactics.TauntInterruptDamage)
	{
		// §50: shot hard while taunting: stop showing off and move.
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s cuts the taunt (heavy hit)"), *GetNameSafe(Enemy));
		SetPhase(EPhase::Reposition, Now + Tuning.RepositionTime);
		PursuitFrom = Now;
		NextDecision = 0.0;
	}
	if (Phase == EPhase::Recovery && Now < PhaseEnd)
	{
		// The taunt plays to its end (unless cut by a heavy hit above), even when the target is out of range or out of sight.
		return;
	}
	if (Phase == EPhase::Recovery && bLostTarget && !bRushToLastSeen)
	{
		// Lost during the taunt: run to the last-seen spot right after it.
		if (UPDRaiderFlameState* BarkState = FlameState.Get())
		{
			BarkState->TryBark(EPDRaiderBossBark::LostTarget, Tuning.Tactics.BarkCooldown, Tuning.Tactics.BarkGap);
		}
		bRushToLastSeen = true;
		RushStartTime = -1.0;
		PursuitFrom = Now;
	}
	// §55: the target keeps circling one building: meet it from the other side, or hold a corner, instead of following.
	if (!bHasTarget && Tuning.Tactics.bEnabled && Tuning.Tactics.bCircleCounter)
	{
		const AActor* Hidden = PursuitTarget.Get();
		bool bCircling = CircleStage != ECircleStage::None;
		if (!bCircling && IsValid(Hidden) && IsFlameVictim(Cast<const APawn>(Hidden)))
		{
			const float Window = Tuning.Tactics.CircleWindow;
			LostSightings.RemoveAll([Now, Window](const FLostSighting& Sighting) { return Now - Sighting.Time > Window; });
			TArray<FVector> Points, Velocities;
			for (const FLostSighting& Sighting : LostSightings) { Points.Add(Sighting.Location); Velocities.Add(Sighting.Velocity); }
			bCircling = DetectCircling(Points, Velocities, Tuning.Tactics.CircleMinSightings, Tuning.Tactics.CircleMinSweepDegrees,
				CircleCenter, CircleRadius, CircleDirection);
		}
		if (bCircling && IsValid(Hidden) && UpdateCircleCounter(*Enemy, *Controller, Now))
		{
			PursuitFrom = Now;
			return;
		}
	}
	// §54: the target keeps popping out of a corner for a quick shot and ducking back: wait at the corner, then flank it.
	if (!bHasTarget && Tuning.Tactics.bEnabled && Tuning.Tactics.bPeekCounter)
	{
		AActor* Hidden = PursuitTarget.Get();
		if (IsValid(Hidden) && IsFlameVictim(Cast<APawn>(Hidden))
			&& (PeekStage != EPeekStage::None || HasPeekPattern(PeekTimes, Now, Tuning.Tactics.PeekWindow, Tuning.Tactics.PeekCount))
			&& UpdatePeekCounter(*Enemy, *Controller, *Hidden, Now))
		{
			PursuitFrom = Now;
			return;
		}
	}
	// §51: hiding behind cover cuts the line of sight on purpose: finish the cover leg instead of chasing. When it ends the
	// tactic choice runs again; still out of sight then, the corner chase below takes over (its window counts from here).
	if (!bHasTarget && Tactic == EPDRaiderBossTactic::Cover && Tuning.Tactics.bEnabled)
	{
		AActor* Hidden = PursuitTarget.Get();
		if (IsValid(Hidden) && IsFlameVictim(Cast<APawn>(Hidden))
			&& UpdateTactic(*Enemy, *Controller, *Hidden, Now, static_cast<float>(FVector::Dist(Enemy->GetActorLocation(), Hidden->GetActorLocation()))))
		{
			PursuitFrom = Now;
			return;
		}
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
					// First run to the last-seen spot (§56: kept on the real position for a moment); the window stays open until there.
					if (RushStartTime < 0.0)
					{
						RushStartTime = Now;
						SetAttackMoveSpeed(Tuning.PursuitSpeed);   // §56: a run, not the slow walk left over from the burst
					}
					const bool bArrived = FVector::DistSquared2D(Enemy->GetActorLocation(), ChaseLocation)
						<= FMath::Square(Tuning.RushArrivalRadius);
					UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s rush to last seen: %.0f cm left, speed %.0f, %.1f s"), *GetNameSafe(Enemy),
						FVector::Dist2D(Enemy->GetActorLocation(), ChaseLocation), Enemy->GetVelocity().Size2D(), Now - RushStartTime);
					if (!bArrived && Now - RushStartTime < Tuning.RushToLastSeenMaxSeconds
						&& RequestMove(*Enemy, *Controller, ChaseLocation, Tuning.StepAcceptanceRadius, true))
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
					RequestMove(*Enemy, *Controller, ChaseLocation, Tuning.StepAcceptanceRadius, true);
				}
			}
			return;
		}
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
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
		// §50: out of range, choose how to close in (flank, cover, an opening run, or straight as before).
		if (Tuning.Tactics.bEnabled && Phase != EPhase::ClosingRun && Phase != EPhase::Windup
			&& UpdateTactic(*Enemy, *Controller, *Target, Now, static_cast<float>(Distance))) return;
		if (Phase == EPhase::ClosingRun && Now >= PhaseEnd) SetPhase(EPhase::Waiting);
		if (Phase != EPhase::ClosingRun)
		{
			// Start within one short run of firing range. Missing a run leaves a real break,
			// even if the AI brain cancels and reactivates this instanced ability.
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
	TauntStartedAt = Now;
}

void UPDRaiderFlameAbility::StartRush(const double Now)
{
	if (UPDRaiderFlameState* State = FlameState.Get())
	{
		State->TryBark(EPDRaiderBossBark::LostTarget, Tuning.Tactics.BarkCooldown, Tuning.Tactics.BarkGap);
	}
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
	const float Ahead = FMath::Clamp(static_cast<float>(Now - ChaseTime) + Tuning.PursuitLeadSeconds, 0.0f,
		Tuning.PursuitSeconds + Tuning.PursuitLeadSeconds);
	return ChaseLocation + ChaseVelocity * Ahead;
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

EPDRaiderBossTactic UPDRaiderFlameAbility::ChooseTactic(const FPDRaiderBossTacticInput& In, const FPDRaiderBossTactics& T,
	const EPDRaiderBossTactic Current, FString* OutScores)
{
	constexpr float Unavailable = -1000.0f;
	const bool bUnderFire = In.RecentDamage >= T.HitReactDamage;
	float Scores[4];
	Scores[static_cast<int32>(EPDRaiderBossTactic::Direct)] = T.DirectBase
		- (In.bTargetAimingAtBoss ? T.DirectAimedPenalty : 0.0f) - (bUnderFire ? T.DirectUnderFirePenalty : 0.0f);
	Scores[static_cast<int32>(EPDRaiderBossTactic::Flank)] = In.bFlankSpot
		? T.FlankBase + (In.bTargetAimingAtBoss ? T.FlankAimedBonus : 0.0f) + (bUnderFire ? T.FlankUnderFireBonus : 0.0f) : Unavailable;
	Scores[static_cast<int32>(EPDRaiderBossTactic::Cover)] = In.bCoverSpot && In.CoverStreak < T.MaxCoverStreak
		? T.CoverBase + (bUnderFire ? T.CoverUnderFireBonus : 0.0f) + T.CoverLowHealthBonus * (1.0f - FMath::Clamp(In.HealthRatio, 0.0f, 1.0f))
		: Unavailable;
	// An opening: the target is reloading or looking elsewhere, and one closing run reaches it.
	Scores[static_cast<int32>(EPDRaiderBossTactic::Opening)] = In.bOpeningReady && (In.bTargetReloading || !In.bTargetAimingAtBoss)
		? T.DirectBase + T.OpeningBonus : Unavailable;
	if (static_cast<int32>(Current) < 4) Scores[static_cast<int32>(Current)] += T.KeepCurrentBonus;   // Ambush (§54) is not scored

	int32 Best = 0;
	for (int32 Index = 1; Index < 4; ++Index)
	{
		if (Scores[Index] > Scores[Best]) Best = Index;
	}
	if (OutScores)
	{
		*OutScores = FString::Printf(TEXT("D %.1f F %.1f C %.1f O %.1f"), Scores[0], FMath::Max(Scores[1], -9.9f),
			FMath::Max(Scores[2], -9.9f), FMath::Max(Scores[3], -9.9f));
	}
	return static_cast<EPDRaiderBossTactic>(Best);
}

bool UPDRaiderFlameAbility::IsAimingAt(const AActor& Viewer, const FVector& Point, const float HalfAngle)
{
	const APawn* Pawn = Cast<APawn>(&Viewer);
	// The controller's rotation is the real aim (the server has it for remote players too); this character's base aim
	// rotation follows the body, not the camera.
	const AController* AimController = Pawn ? Pawn->GetController() : nullptr;
	const FRotator Aim = AimController ? AimController->GetControlRotation() : (Pawn ? Pawn->GetBaseAimRotation() : Viewer.GetActorRotation());
	const FVector Eye = Pawn ? Pawn->GetPawnViewLocation() : Viewer.GetActorLocation();
	return FVector::DotProduct(Aim.Vector(), (Point - Eye).GetSafeNormal()) >= FMath::Cos(FMath::DegreesToRadians(HalfAngle));
}

float UPDRaiderFlameAbility::GetRecentDamage(const double Now, const float Window, const AActor* Source) const
{
	const APDRangedEnemy* Enemy = OwnerEnemy.Get();
	const UPDRaiderStatsComponent* Stats = Enemy ? Enemy->FindComponentByClass<UPDRaiderStatsComponent>() : nullptr;
	return Stats ? Stats->GetRecentDamage(Now, Window, Source) : 0.0f;
}

AActor* UPDRaiderFlameAbility::PickThreatTarget(APDRangedEnemy& Enemy, const AActor* Current, const double Now) const
{
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	const UPDRaiderStatsComponent* Stats = Enemy.FindComponentByClass<UPDRaiderStatsComponent>();
	if (!Stats || T.ThreatSwitchDamage <= 0.0f) return nullptr;
	float TopDamage = 0.0f;
	APawn* Top = Stats->GetTopAttacker(Now, T.ThreatWindow, TopDamage);
	if (!Top || Top == Current || !IsFlameVictim(Top)) return nullptr;
	const float CurrentDamage = Current ? Stats->GetRecentDamage(Now, T.ThreatWindow, Current) : 0.0f;
	return TopDamage - CurrentDamage >= T.ThreatSwitchDamage && CanSee(Enemy, *Top) ? Top : nullptr;
}

bool UPDRaiderFlameAbility::FindFlankSpot(const APDRangedEnemy& Enemy, const AActor& Target, FVector& OutSpot) const
{
	UWorld* World = Enemy.GetWorld();
	const UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Nav) return false;
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	const FVector TargetLocation = Target.GetActorLocation();
	const FVector Boss = Enemy.GetActorLocation();
	const FVector ToBoss = (Boss - TargetLocation).GetSafeNormal2D();
	const float Distance = FVector::Dist2D(Boss, TargetLocation);
	// Each leg ends closer: the boss spirals in instead of circling at one distance.
	const float Radius = FMath::Clamp(Distance * 0.6f, Tuning.GetAttackStartRange() * 0.8f, T.FlankRadius);
	const APawn* TargetPawn = Cast<APawn>(&Target);
	const AController* AimController = TargetPawn ? TargetPawn->GetController() : nullptr;
	const FVector Aim = (AimController ? AimController->GetControlRotation() : Target.GetActorRotation()).Vector().GetSafeNormal2D();
	const float StandHeight = GetBossHalfHeight(Enemy, false) * 2.0f;
	TArray<TPair<float, FVector>, TInlineAllocator<8>> Candidates;
	for (const float Side : {1.0f, -1.0f})
	{
		for (const float Angle : {40.0f, 65.0f, 90.0f, 110.0f})
		{
			FNavLocation Projected;
			const FVector Candidate = TargetLocation + ToBoss.RotateAngleAxis(Side * Angle, FVector::UpVector) * Radius;
			if (!Nav->ProjectPointToNavigation(Candidate, Projected, FVector(150.0, 150.0, 300.0))) continue;
			const FVector Spot = Projected.Location;
			// Not a long walk back: the spot must not be much farther from the boss than the target is.
			if (FVector::Dist2D(Spot, Boss) > Distance + 150.0f) continue;
			const float OffAim = 1.0f - FVector::DotProduct(Aim, (Spot - TargetLocation).GetSafeNormal2D());
			const bool bCover = IsBodyHiddenFrom(*World, Target, Spot, StandHeight, T.CoverHideHeightRatio, &Enemy);
			Candidates.Emplace(OffAim + (bCover ? 0.5f : 0.0f) - FVector::Dist2D(Spot, Boss) / 2000.0f, Spot);
		}
	}
	// Best first; only a spot the boss can walk to (§51).
	Candidates.Sort([](const TPair<float, FVector>& A, const TPair<float, FVector>& B) { return A.Key > B.Key; });
	for (int32 Index = 0; Index < FMath::Min(Candidates.Num(), T.CoverMaxPathChecks); ++Index)
	{
		if (HasWalkablePath(*World, Enemy, Candidates[Index].Value, T.CoverPathMaxRatio))
		{
			OutSpot = Candidates[Index].Value;
			return true;
		}
	}
	return false;
}

bool UPDRaiderFlameAbility::FindCoverSpot(const APDRangedEnemy& Enemy, const AActor& Target, FVector& OutSpot, bool& bOutCrouch) const
{
	UWorld* World = Enemy.GetWorld();
	const UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Nav) return false;
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	const FVector Boss = Enemy.GetActorLocation();
	const float ToTarget = FVector::Dist2D(Boss, Target.GetActorLocation());
	const float Radius = T.CoverSearchRadius;
	const float StandHeight = GetBossHalfHeight(Enemy, false) * 2.0f;
	const float CrouchHeight = GetBossHalfHeight(Enemy, true) * 2.0f;
	const UCharacterMovementComponent* Movement = Enemy.GetCharacterMovement();
	const bool bCanCrouch = T.bAllowCrouchCover && Movement && Movement->CanEverCrouch() && CrouchHeight < StandHeight - 1.0f;
	// (walk distance, spot, crouch)
	TArray<TTuple<float, FVector, bool>, TInlineAllocator<36>> Candidates;
	for (const float Ring : {Radius * 0.35f, Radius * 0.65f, Radius})
	{
		for (int32 Step = 0; Step < 12; ++Step)
		{
			FNavLocation Projected;
			const FVector Candidate = Boss + FVector(1.0, 0.0, 0.0).RotateAngleAxis(Step * 30.0f, FVector::UpVector) * Ring;
			if (!Nav->ProjectPointToNavigation(Candidate, Projected, FVector(100.0, 100.0, 250.0))) continue;
			const FVector Spot = Projected.Location;
			// Cover that does not give up ground: no farther from the target than now (plus a step).
			if (FVector::Dist2D(Spot, Target.GetActorLocation()) > ToTarget + 200.0f) continue;
			// The whole body must be blocked for bullets (§51); low cover only when crouching fits there.
			bool bCrouch = false;
			if (!IsBodyHiddenFrom(*World, Target, Spot, StandHeight, T.CoverHideHeightRatio, &Enemy))
			{
				if (!bCanCrouch || !IsBodyHiddenFrom(*World, Target, Spot, CrouchHeight, T.CoverHideHeightRatio, &Enemy)
					|| !CanBossOccupy(Enemy, Spot, true)) continue;
				bCrouch = true;
			}
			Candidates.Emplace(FVector::Dist2D(Spot, Boss), Spot, bCrouch);
		}
	}
	// Nearest first; only a spot the boss can walk to (§51).
	Candidates.Sort([](const TTuple<float, FVector, bool>& A, const TTuple<float, FVector, bool>& B) { return A.Get<0>() < B.Get<0>(); });
	for (int32 Index = 0; Index < FMath::Min(Candidates.Num(), T.CoverMaxPathChecks); ++Index)
	{
		if (HasWalkablePath(*World, Enemy, Candidates[Index].Get<1>(), T.CoverPathMaxRatio))
		{
			OutSpot = Candidates[Index].Get<1>();
			bOutCrouch = Candidates[Index].Get<2>();
			return true;
		}
	}
	return false;
}

bool UPDRaiderFlameAbility::UpdateTactic(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Target,
	const double Now, const float Distance)
{
	const FPDRaiderBossTactics& T = Tuning.Tactics;
	UPDRaiderFlameState* State = FlameState.Get();
	const float Arrive = FMath::Max(Tuning.StepAcceptanceRadius * 3.0f, 60.0f);
	// Cover is reached tightly (§51): a narrow cover hides only its exact spot.
	auto GoalRadius = [&]() { return Tactic == EPDRaiderBossTactic::Cover ? T.CoverArriveRadius : Arrive; };
	auto IsAtGoal = [&]()
	{
		const float Dist = FVector::Dist2D(Enemy.GetActorLocation(), TacticGoal);
		if (Dist <= GoalRadius()) return true;
		if (Tactic != EPDRaiderBossTactic::Cover || Dist > FMath::Max(Arrive, 150.0f)) return false;
		// Near the spot and already hidden where it stands (in the posture the spot needs): that is arriving too.
		const float Height = GetBossHalfHeight(Enemy, bCoverCrouch) * 2.0f;
		return IsBodyHiddenFrom(*Enemy.GetWorld(), Target, Enemy.GetNavAgentLocation(), Height, T.CoverHideHeightRatio, &Enemy);
	};
	bool bAtGoal = IsAtGoal();
	const bool bLegDone = (Tactic == EPDRaiderBossTactic::Flank && (Now >= TacticDeadline || bAtGoal))
		|| (Tactic == EPDRaiderBossTactic::Cover && ((CoverWaitUntil >= 0.0 && Now >= CoverWaitUntil) || (CoverWaitUntil < 0.0 && Now >= TacticDeadline)));
	// A cover leg (getting there, then Cover Wait Seconds behind it) is kept: being hidden ends the fire that chose it.
	// Only an opening (the target reloading) cuts it short; the leg's own time limit covers a spot it cannot reach.
	const ATPSCharacterBase* TargetPlayer = Cast<ATPSCharacterBase>(&Target);
	const bool bHoldCover = Tactic == EPDRaiderBossTactic::Cover && !bLegDone
		&& !(TargetPlayer && TargetPlayer->IsHeldItemReloading());
	if ((Now >= NextDecision && !bHoldCover) || bLegDone)
	{
		FPDRaiderBossTacticInput In;
		In.Distance = Distance;
		In.RecentDamage = GetRecentDamage(Now, T.HitReactWindow);
		if (const UAbilitySystemComponent* ASC = Enemy.GetAbilitySystemComponent())
		{
			const float Max = ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute());
			In.HealthRatio = Max > 0.0f ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) / Max : 1.0f;
		}
		In.bTargetAimingAtBoss = IsAimingAt(Target, Enemy.GetActorLocation() + FVector(0.0, 0.0, 40.0), T.ExposedAngle);
		const ATPSCharacterBase* Player = Cast<ATPSCharacterBase>(&Target);
		In.bTargetReloading = Player && Player->IsHeldItemReloading();
		In.bOpeningReady = Now >= NextClosingRun && Tuning.ClosingRunSpeed > 0.0f && Tuning.ClosingRunDuration > 0.0f && Distance <= T.OpeningMaxDistance;
		In.CoverStreak = CoverStreak;
		FVector FlankSpot = FVector::ZeroVector, CoverSpot = FVector::ZeroVector;
		bool bCrouchSpot = false;
		In.bFlankSpot = FindFlankSpot(Enemy, Target, FlankSpot);
		In.bCoverSpot = CoverStreak < T.MaxCoverStreak && In.RecentDamage >= T.HitReactDamage && FindCoverSpot(Enemy, Target, CoverSpot, bCrouchSpot);
		// A finished leg gets no bonus for being kept.
		const EPDRaiderBossTactic Next = ChooseTactic(In, T, bLegDone ? EPDRaiderBossTactic::Direct : Tactic, &LastScores);
		UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s tactic %s (%s) dist %.0f dmg %.0f aimed %d reload %d cover %s"), *GetNameSafe(&Enemy),
			TacticName(Next), *LastScores, Distance, In.RecentDamage, In.bTargetAimingAtBoss, In.bTargetReloading,
			In.bCoverSpot ? (bCrouchSpot ? TEXT("crouch") : TEXT("stand")) : TEXT("none"));
		if (Next != Tactic || bLegDone)
		{
			CoverStreak = Next == EPDRaiderBossTactic::Cover ? CoverStreak + 1 : 0;
			CoverWaitUntil = -1.0;
			switch (Next)
			{
			case EPDRaiderBossTactic::Flank:
				TacticGoal = FlankSpot;
				TacticDeadline = Now + T.FlankMaxSeconds;
				if (State) State->TryBark(EPDRaiderBossBark::Flank, T.BarkCooldown, T.BarkGap);
				break;
			case EPDRaiderBossTactic::Cover:
				TacticGoal = CoverSpot;
				bCoverCrouch = bCrouchSpot;
				TacticDeadline = Now + 3.0;   // time to get there
				if (State) State->TryBark(EPDRaiderBossBark::TakeCover, T.BarkCooldown, T.BarkGap);
				break;
			case EPDRaiderBossTactic::Opening:
				SetPhase(EPhase::ClosingRun, Now + Tuning.ClosingRunDuration);
				NextClosingRun = PhaseEnd + Tuning.ClosingRunCooldown;
				if (State) State->TryBark(EPDRaiderBossBark::Opening, T.BarkCooldown, T.BarkGap);
				break;
			default:
				break;
			}
			Tactic = Next;
			NextApproach = 0.0;
		}
		NextDecision = Now + T.DecisionSeconds;
	}

	// The goal may have just changed (a new leg): measure against it.
	bAtGoal = IsAtGoal();
	// Crouched only while waiting at a low cover (§51).
	if (Tactic != EPDRaiderBossTactic::Cover || !bAtGoal) StandFromTacticCover();
	if (Tactic == EPDRaiderBossTactic::Direct) return false;
	if (Tactic == EPDRaiderBossTactic::Opening)
	{
		// One closing run; the usual approach code drives it.
		Tactic = EPDRaiderBossTactic::Direct;
		return false;
	}
	SetPhase(EPhase::Waiting);
	SetAttackMoveSpeed(T.TacticMoveSpeed);
#if ENABLE_DRAW_DEBUG
	if (CVarRaiderBossDebug.GetValueOnGameThread() > 0)
	{
		// Where the boss is heading: blue = flank spot, green = cover spot (cyan = crouch there).
		const FColor Color = Tactic == EPDRaiderBossTactic::Flank ? FColor(60, 140, 255)
			: bCoverCrouch ? FColor(60, 230, 230) : FColor(60, 220, 90);
		DrawDebugSphere(Enemy.GetWorld(), TacticGoal + FVector(0.0, 0.0, 20.0), 40.0f, 12, Color, false, UpdateInterval * 1.5f, 0, 3.0f);
		DrawDebugLine(Enemy.GetWorld(), Enemy.GetActorLocation(), TacticGoal + FVector(0.0, 0.0, 20.0), Color, false, UpdateInterval * 1.5f, 0, 2.0f);
	}
#endif
	if (Tactic == EPDRaiderBossTactic::Cover && bAtGoal)
	{
		if (CoverWaitUntil < 0.0)
		{
			CoverWaitUntil = Now + T.CoverWaitSeconds;
			StopApproach();
			UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s waits behind cover (%s)"), *GetNameSafe(&Enemy),
				bCoverCrouch ? TEXT("crouch") : TEXT("stand"));
		}
		if (!bTacticCoverHold)
		{
			// Hidden on purpose: UpdateAttack keeps the target while this is set (§57).
			bTacticCoverHold = true;
		}
		// Asked again while waiting, in case something stood the boss up in between.
		UE_LOG(LogPDRaiderFlame, VeryVerbose, TEXT("%s cover wait: crouch spot %d wants %d crouched %d"), *GetNameSafe(&Enemy),
			bCoverCrouch, Enemy.GetCharacterMovement()->bWantsToCrouch, Enemy.bIsCrouched);
		if (bCoverCrouch && (!bCrouchedForCover || !Enemy.GetCharacterMovement()->bWantsToCrouch))
		{
			Enemy.SetCrouchStance(true);
			bCrouchedForCover = true;
		}
		return true;
	}
	if (Now >= NextApproach)
	{
		NextApproach = Now + 0.5;
		// No partial paths: standing at the end of a broken path leaves the boss in the open (§51).
		if (!RequestMove(Enemy, Controller, TacticGoal, GoalRadius() * 0.5f, false))
		{
			// No way there: walk in instead and think again shortly.
			UE_LOG(LogPDRaiderFlame, Verbose, TEXT("%s gives up the %s leg (no move, %.0f cm to go)"), *GetNameSafe(&Enemy),
				TacticName(Tactic), FVector::Dist2D(Enemy.GetActorLocation(), TacticGoal));
			Tactic = EPDRaiderBossTactic::Direct;
			NextDecision = Now + T.DecisionSeconds * 0.5f;
			return false;
		}
	}
	return true;
}

void UPDRaiderFlameAbility::ShowDebug(const APDRangedEnemy& Enemy, const FString& Text) const
{
	if (UPDRaiderFlameState* State = FlameState.Get()) State->SetDebugText(Text);
#if ENABLE_DRAW_DEBUG
	if (CVarRaiderBossDebug.GetValueOnGameThread() > 0)
	{
		DrawDebugString(Enemy.GetWorld(), FVector(0.0, 0.0, 130.0), Text, const_cast<APDRangedEnemy*>(&Enemy), FColor::Yellow,
			UpdateInterval * 1.5f, true, 1.3f);
	}
#endif
}

bool UPDRaiderFlameAbility::CanSee(const APDRangedEnemy& Enemy, const AActor& Target) const
{
	FVector Eye;
	FRotator EyeRotation;
	Enemy.GetActorEyesViewPoint(Eye, EyeRotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderFlameKeepTarget), true, &Enemy);
	TArray<AActor*> Attached;
	Enemy.GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	FHitResult Hit;
	const FVector Point = Target.GetActorLocation() + FVector(0.0, 0.0, Tuning.UpperAimHeight);
	return !Enemy.GetWorld()->LineTraceSingleByChannel(Hit, Eye, Point, ECC_Visibility, Params) || Hit.GetActor() == &Target
		|| (Hit.GetActor() && Hit.GetActor()->IsOwnedBy(&Target));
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
	// Point blank: a target pressed against the boss in front burns even behind the muzzle tip. The reach is measured in 3D,
	// so someone on the floor above (straight over the boss) is not "pressed against" it.
	const FVector Flat = Center - Enemy.GetActorLocation();
	if (Flat.SizeSquared() <= FMath::Square(Tuning.CloseRangeReach) &&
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
		// Back to the saved attribute: whatever walking speed the AI brain set in the meantime is scaled back with it.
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
