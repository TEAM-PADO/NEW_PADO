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
#include "PDRaiderStatsComponent.h"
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
	constexpr float TauntAnimationLength = 3.0f;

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
}

UPDRaiderFlameState::UPDRaiderFlameState()
{
	SetIsReplicatedByDefault(true);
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

	const float Elapsed = FMath::Max(0.0, GetServerTime(*GetWorld()) - FlameStartTime);
	UpdateAttackLaugh(Elapsed);
	if (!FlameSound) return;
	const float SoundDuration = FlameSound->GetDuration();
	const float BurstDuration = GetFlameStats(GetOwner()).BurstDuration;
	const float Pitch = SoundDuration / BurstDuration;
	const float Offset = Elapsed * Pitch;
	if (Pitch <= 0.0f || Offset >= SoundDuration) return;
	if (!FlameAudio)
	{
		FlameAudio = NewObject<UAudioComponent>(GetOwner(), TEXT("RaiderFlameAudio"));
		FlameAudio->bAutoActivate = false;
		FlameAudio->bOverrideAttenuation = true;
		FlameAudio->AttenuationOverrides.AttenuationShapeExtents = FVector(400.0, 0.0, 0.0);
		FlameAudio->AttenuationOverrides.FalloffDistance = 1600.0f;
		FlameAudio->SetupAttachment(Muzzle);
		FlameAudio->SetSound(FlameSound);
		FlameAudio->RegisterComponent();
	}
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
	const float Offset = FMath::Max(0.0, GetServerTime(*GetWorld()) - TauntStartAndDuration.X) * Pitch;
	if (Pitch <= 0.0f || Offset >= Duration) return;
	if (!TauntAudio) TauntAudio = CreateVoiceAudio(TEXT("RaiderTauntAudio"), TauntSound);
	TauntAudio->SetSound(TauntSound);
	TauntAudio->SetPitchMultiplier(Pitch);
	TauntAudio->Play(Offset);
}

void UPDRaiderFlameState::UpdateAttackLaugh(float Elapsed)
{
	if (AttackLaughAudio) AttackLaughAudio->Stop();
	if (!AttackLaughSound || Elapsed >= FMath::Min(AttackLaughSound->GetDuration(), GetFlameStats(GetOwner()).BurstDuration)) return;
	if (!AttackLaughAudio) AttackLaughAudio = CreateVoiceAudio(TEXT("RaiderAttackLaughAudio"), AttackLaughSound);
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
	Audio->AttenuationOverrides.AttenuationShapeExtents = FVector(400.0, 0.0, 0.0);
	Audio->AttenuationOverrides.FalloffDistance = 1600.0f;
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(Owner);
	const UPDHealthComponent* Health = Raider ? Raider->GetHealthComponent() : nullptr;
	USkeletalMeshComponent* Body = Health ? Health->GetRagdollMesh() : nullptr;
	static const FName HeadBone(TEXT("head"));
	if (Body && Body->DoesSocketExist(HeadBone))
	{
		Audio->SetupAttachment(Body, HeadBone);
	}
	else
	{
		Audio->SetupAttachment(Owner->GetRootComponent());
		Audio->SetRelativeLocation(FVector(0.0, 0.0, 65.0));
	}
	Audio->SetSound(Sound);
	Audio->RegisterComponent();
	return Audio;
}

bool UPDRaiderFlameState::TryCallBackup(const float Cooldown)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;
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
	const float Offset = FMath::Max(0.0, GetServerTime(*GetWorld()) - BackupCallTime);
	if (Offset >= Sound->GetDuration()) return;
	if (!BackupCallAudio) BackupCallAudio = CreateVoiceAudio(TEXT("RaiderBackupCallAudio"), Sound);
	// The backup call carries farther than the taunt, with distance falloff from the boss.
	const UPDRaiderBossStatsData* Boss = Cast<UPDRaiderBossStatsData>(UPDRaiderStatsComponent::FindStats(GetOwner()));
	const UPDRaiderBossStatsData& Stats = Boss ? *Boss : *GetDefault<UPDRaiderBossStatsData>();
	BackupCallAudio->AttenuationOverrides.AttenuationShapeExtents = FVector(Stats.BackupCallFullVolumeRadius, 0.0, 0.0);
	BackupCallAudio->AttenuationOverrides.FalloffDistance = Stats.BackupCallFalloffDistance;
	BackupCallAudio->SetVolumeMultiplier(Stats.BackupCallVolume);
	BackupCallAudio->SetSound(Sound);
	BackupCallAudio->Play(Offset);
}

float UPDRaiderFlameState::GetTauntPlaybackPosition(const AActor* Raider)
{
	const UPDRaiderFlameState* State = Raider ? Raider->FindComponentByClass<UPDRaiderFlameState>() : nullptr;
	if (!State || State->TauntStartAndDuration.Y <= 0.0) return 0.0f;
	const double Elapsed = GetServerTime(*Raider->GetWorld()) - State->TauntStartAndDuration.X;
	return FMath::Clamp(Elapsed / State->TauntStartAndDuration.Y, 0.0, 1.0) * TauntAnimationLength;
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
		UCharacterMovementComponent* Movement = Enemy->GetCharacterMovement();
		if (bFiring || bTaunting || Phase == EPhase::Reposition)
		{
			const float Scale = FMath::Max(Enemy->GetMoveSpeedScale(), UE_SMALL_NUMBER);
			if (!SavedMoveSpeed.IsSet()) SavedMoveSpeed = Movement->MaxWalkSpeed / Scale;
			Movement->MaxWalkSpeed = bTaunting ? 0.0f : Tuning.FireMoveSpeed * Scale;
			if (bTaunting)
			{
				StopApproach();
				if (AController* Controller = Enemy->GetController()) Controller->StopMovement();
				Movement->StopMovementImmediately();
			}
		}
		else
		{
			RestoreMoveSpeed();
		}
	}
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
			if (Now >= NextPulse)
			{
				NextPulse = Now + Tuning.PulseInterval;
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

	StopApproach();
	if (!CanReach(*Enemy, *Target, *Muzzle))
	{
		SetPhase(EPhase::Waiting);
		return;
	}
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

bool UPDRaiderFlameAbility::CanReach(const APDRangedEnemy& Enemy, const AActor& Target,
	const UParticleSystemComponent& Muzzle) const
{
	const FVector Origin = Muzzle.GetComponentLocation();
	const FVector TargetPoint = Target.GetActorLocation();
	const FVector ToTarget = TargetPoint - Origin;
	if (ToTarget.IsNearlyZero() || ToTarget.SizeSquared() > FMath::Square(Tuning.Range)) return false;
	// The existing Cascade emitter is authored along its local Z.
	if (FVector::DotProduct(Muzzle.GetUpVector(), ToTarget.GetSafeNormal()) < FMath::Cos(FMath::DegreesToRadians(Tuning.ConeHalfAngle)))
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderFlameLine), true, &Enemy);
	FHitResult Hit;
	return !Enemy.GetWorld()->LineTraceSingleByChannel(Hit, Origin, TargetPoint, PDCollisionChannel::Weapon, Params)
		|| Hit.GetActor() == &Target;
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
		if (!IsValid(Target) || !CanReach(Enemy, *Target, Muzzle)
			|| !APDRaiderZone::IsHostileForRaider(&Controller, Target)) continue;
		if (UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target))
		{
			UPDGE_Damage::ApplyDamage(*Source, *TargetASC, Tuning.DamagePerPulse, &Enemy);
		}
	}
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
	if (AdvanceDistance > 45.0f && RequestMove(Enemy, Controller,
		Origin + Forward * FMath::Min(AdvanceDistance, Tuning.MaxAdvanceStep), 20.0f, false)) return;

	const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward) * Tuning.StrafeDistance;
	if (!RequestMove(Enemy, Controller, Origin + Side * StrafeSide, 20.0f, false))
	{
		StrafeSide = -StrafeSide;
		RequestMove(Enemy, Controller, Origin + Side * StrafeSide, 20.0f, false);
	}
}

bool UPDRaiderFlameAbility::RequestMove(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller,
	FVector Goal, float AcceptanceRadius, bool bAllowPartialPath)
{
	if (const APDRaiderZone* Zone = APDRaiderZone::FindZoneForPawn(&Enemy))
	{
		const FVector FromCenter = Goal - Zone->GetActorLocation();
		const float Limit = FMath::Max(0.0f, Zone->GetZoneRadius() - 100.0f);
		if (FromCenter.SizeSquared2D() > FMath::Square(Limit))
		{
			const FVector Edge = Zone->GetActorLocation() + FromCenter.GetSafeNormal2D() * Limit;
			Goal.X = Edge.X;
			Goal.Y = Edge.Y;
			AcceptanceRadius = FMath::Min(AcceptanceRadius, 75.0f);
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
	if (!SavedMoveSpeed.IsSet()) return;
	if (APDRangedEnemy* Enemy = OwnerEnemy.Get())
	{
		// Saved without the move speed scale, like the other AI speed changes, so a scale change in between is kept.
		Enemy->GetCharacterMovement()->MaxWalkSpeed = SavedMoveSpeed.GetValue() * Enemy->GetMoveSpeedScale();
	}
	SavedMoveSpeed.Reset();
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
