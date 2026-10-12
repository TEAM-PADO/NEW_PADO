#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemy.h"
#include "PDRangedEnemyController.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Engine/World.h"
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
	APDRangedEnemy* Enemy = ActorInfo ? Cast<APDRangedEnemy>(ActorInfo->AvatarActor.Get()) : nullptr;
	if (!ActorInfo || !ActorInfo->IsNetAuthority() || !Enemy)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	ShotHeldItems = Enemy->GetHeldItemComponent();
	if (UPDHeldItemComponent* HeldItems = ShotHeldItems.Get())
	{
		ShotFiredHandle = HeldItems->OnLocalShotFired.AddUObject(this, &UPDAIRangedAttackAbility::HandleLocalShotFired);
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

	UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	if (!HeldItems || !IsValid(HeldItems->GetHeldItem()))
	{
		CancelForLostTarget();
		return;
	}
	// 자동 발사 무기도 방아쇠를 바로 떼어 한 번의 준비에 한 발만 쏜다.
	if (HeldItems->PressHeldItemUse()) HeldItems->ReleaseHeldItemUse();
	if (!IsActive()) return;

	// 2초는 발사 시점 사이의 간격이다. 남은 간격 후 다음 1.5초 준비를 시작한다.
	const float BetweenPreparations = FMath::Max(0.01f, ShotIntervalSeconds - PreparationSeconds);
	GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::BeginPreparation, BetweenPreparations, false);
}

void UPDAIRangedAttackAbility::HandleLocalShotFired(APDWorldItemActor* Item)
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	if (!Enemy || !HeldItems || Item != HeldItems->GetHeldItem()) return;
	Enemy->NotifyShotFired();
	FVector ViewLocation;
	FRotator ViewRotation;
	Enemy->GetActorEyesViewPoint(ViewLocation, ViewRotation);
	UAISense_Hearing::ReportNoiseEvent(Enemy, ViewLocation, 1.0f, Enemy, 1000.0f, TEXT("EnemyShot"));
}

void UPDAIRangedAttackAbility::CancelForLostTarget()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
}

void UPDAIRangedAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(AttackTimer);
	if (UPDHeldItemComponent* HeldItems = ShotHeldItems.Get())
	{
		HeldItems->ReleaseHeldItemUse();
		HeldItems->OnLocalShotFired.Remove(ShotFiredHandle);
	}
	ShotFiredHandle.Reset();
	ShotHeldItems.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
