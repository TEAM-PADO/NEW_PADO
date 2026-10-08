#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemy.h"
#include "PDRangedEnemyController.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "Perception/AISense_Hearing.h"
#include "TimerManager.h"

UPDAIRangedAttackAbility::UPDAIRangedAttackAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

void UPDAIRangedAttackAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!ActorInfo || !ActorInfo->IsNetAuthority() || !Cast<APDRangedEnemy>(ActorInfo->AvatarActor.Get()))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	BeginPreparation();
}

void UPDAIRangedAttackAbility::BeginPreparation()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	if (!Enemy || !Enemy->IsAlive() || !IsValid(Enemy->GetAttackTarget()))
	{
		CancelForLostTarget();
		return;
	}
	GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::FireOnce, PreparationSeconds, false);
}

void UPDAIRangedAttackAbility::FireOnce()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	AActor* Target = Enemy ? Enemy->GetAttackTarget() : nullptr;
	APDRangedEnemyController* Controller = Enemy ? Cast<APDRangedEnemyController>(Enemy->GetController()) : nullptr;
	if (!Enemy || !Enemy->IsAlive() || !IsValid(Target) || !Controller || Controller->GetCurrentTarget() != Target)
	{
		CancelForLostTarget();
		return;
	}

	FVector TraceStart;
	FRotator UnusedViewRotation;
	Enemy->GetActorEyesViewPoint(TraceStart, UnusedViewRotation);
	FVector TargetCenter, TargetExtent;
	Target->GetActorBounds(true, TargetCenter, TargetExtent);
	const FVector TraceEnd = TraceStart + (TargetCenter - TraceStart).GetClampedToMaxSize(MaxRange);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(PDRangedEnemyShot), false, Enemy);
	FHitResult Hit;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, PDCollisionChannel::Weapon, QueryParams);
	Enemy->NotifyShotFired();
	UAISense_Hearing::ReportNoiseEvent(Enemy, TraceStart, 1.0f, Enemy, 1000.0f, TEXT("EnemyShot"));

	if (bHit && Hit.GetActor() == Target && DamageEffectClass && DamageMagnitudeTag.IsValid())
	{
		UAbilitySystemComponent* SourceASC = GetAbilitySystemComponentFromActorInfo();
		UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target);
		if (SourceASC && TargetASC)
		{
			FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(DamageEffectClass, 1.0f);
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(DamageMagnitudeTag, ShotDamage);
				SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
			}
		}
	}

	// 2초는 발사 시점 사이의 간격이다. 남은 간격 후 다음 1.5초 준비를 시작한다.
	const float BetweenPreparations = FMath::Max(0.01f, ShotIntervalSeconds - PreparationSeconds);
	GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::BeginPreparation, BetweenPreparations, false);
}

void UPDAIRangedAttackAbility::CancelForLostTarget()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
}

void UPDAIRangedAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(AttackTimer);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
