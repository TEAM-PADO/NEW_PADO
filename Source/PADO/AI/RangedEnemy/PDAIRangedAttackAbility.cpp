#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemy.h"
#include "PDRangedEnemyController.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Engine/World.h"
#include "Perception/AISense_Hearing.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAIRangedAttack, Log, All);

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
		HeldItems->OnHeldItemChanged.AddUniqueDynamic(this, &UPDAIRangedAttackAbility::HandleHeldItemChanged);
	}
	// 이전 교전에서 시작한 재장전이 아직 진행 중이면 BeginPreparation이 완료를 기다린다.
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
	// 무기가 없으면 준비하지 않고 무기를 들 때까지 기다린다. 빈 탄창이면 1.5초 준비 없이 재장전부터 한다.
	if (TryWaitForWeapon() || TryHandleEmptyMagazine()) return;
	LastWaitReason.Reset();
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

	// 준비 중에 무기를 내려놓았으면 능력을 끝내지 않고 다시 들 때까지 기다린다.
	if (TryWaitForWeapon()) return;
	UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	// 준비 중에 탄창이 비었으면(무기 교체 등) 빈 방아쇠를 당기지 않는다. Press 반환값은 발사 여부가 아니다.
	if (TryHandleEmptyMagazine()) return;
	// 자동 발사 무기도 방아쇠를 바로 떼어 한 번의 준비에 한 발만 쏜다.
	if (HeldItems->PressHeldItemUse()) HeldItems->ReleaseHeldItemUse();
	if (!IsActive()) return;

	// 2초는 발사 시점 사이의 간격이다. 남은 간격 후 다음 1.5초 준비를 시작한다.
	// 마지막 발로 탄창이 비었으면 그 시점의 BeginPreparation이 준비 대신 재장전을 요청한다.
	const float BetweenPreparations = FMath::Max(0.01f, ShotIntervalSeconds - PreparationSeconds);
	GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::BeginPreparation, BetweenPreparations, false);
}

UPDWeaponMagazineComponent* UPDAIRangedAttackAbility::GetHeldMagazine() const
{
	const UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	return IsValid(Item) ? Item->GetMagazineComponent() : nullptr;
}

bool UPDAIRangedAttackAbility::TryWaitForWeapon()
{
	if (!ShotHeldItems.IsValid())
	{
		// 무기를 들 수 없는 몸이면 기다려도 쏠 수 없다.
		CancelForLostTarget();
		return true;
	}
	if (IsValid(ShotHeldItems->GetHeldItem())) return false;
	// 표적은 그대로이므로 능력을 끝내지 않는다. 새 무기를 들면 HandleHeldItemChanged가 바로 이어서 준비한다.
	ScheduleRecheck(TEXT("든 무기가 없습니다"), WeaponRecheckSeconds);
	return true;
}

bool UPDAIRangedAttackAbility::TryHandleEmptyMagazine()
{
	// 탄창이 없는 무기는 기존처럼 쏜다. 이미 완료를 기다리는 중이면 새 요청을 만들지 않는다.
	UPDWeaponMagazineComponent* Magazine = GetHeldMagazine();
	if (!Magazine) return false;
	if (WatchedMagazine.IsValid()) return true;
	if (Magazine->IsReloading())
	{
		// 표적을 잃은 동안에도 계속된 재장전이다. 끝날 때까지 기다린다.
		WatchedMagazine = Magazine;
		Magazine->OnReloadStateChanged.AddUniqueDynamic(this, &UPDAIRangedAttackAbility::HandleReloadStateChanged);
		return true;
	}
	// 전술 재장전은 하지 않는다. 탄이 남아 있으면 그대로 쏜다.
	if (Magazine->GetCurrentMagazineAmmo() > 0) return false;
	RequestReload(*Magazine);
	return true;
}

void UPDAIRangedAttackAbility::RequestReload(UPDWeaponMagazineComponent& Magazine)
{
	GetWorld()->GetTimerManager().ClearTimer(AttackTimer);
	UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	// AI는 인벤토리가 없어 공용 탄창 코드가 탄을 빼지 않고 용량만큼 채운다.
	if (!HeldItems || !HeldItems->TryReloadHeldItem())
	{
		// 손이 막혔거나 다른 시간 행동 중이거나 재장전 몽타주를 재생하지 못했다.
		ScheduleRecheck(TEXT("재장전 요청이 거부됐습니다"), ReloadRetrySeconds);
		return;
	}
	if (Magazine.GetCurrentMagazineAmmo() > 0)
	{
		// 재장전 몽타주가 없는 무기는 요청 안에서 바로 채워진다.
		BeginPreparation();
		return;
	}
	if (Magazine.IsReloading())
	{
		WatchedMagazine = &Magazine;
		Magazine.OnReloadStateChanged.AddUniqueDynamic(this, &UPDAIRangedAttackAbility::HandleReloadStateChanged);
		return;
	}
	ScheduleRecheck(TEXT("재장전을 요청했지만 탄창이 채워지지 않았습니다"), ReloadRetrySeconds);
}

void UPDAIRangedAttackAbility::HandleReloadStateChanged(bool bIsReloading, float ReloadEndServerTime)
{
	UPDWeaponMagazineComponent* Magazine = WatchedMagazine.Get();
	if (bIsReloading || !Magazine || !IsActive()) return;
	StopWatchingReload();
	// 완료면 탄이 먼저 채워진 뒤 이 알림이 온다. 탄이 없으면 피격 몽타주 등으로 끊긴 것이다.
	if (Magazine->GetCurrentMagazineAmmo() > 0)
	{
		BeginPreparation();
		return;
	}
	ScheduleRecheck(TEXT("재장전이 완료 전에 중단됐습니다"), ReloadRetrySeconds);
}

void UPDAIRangedAttackAbility::HandleHeldItemChanged(APDWorldItemActor* NewHeldItem)
{
	if (!IsActive()) return;
	// 기다리던 재장전의 무기를 그대로 들고 있으면 계속 기다린다.
	UPDWeaponMagazineComponent* Watched = WatchedMagazine.Get();
	if (Watched && IsValid(NewHeldItem) && NewHeldItem->GetMagazineComponent() == Watched) return;
	// 내려놓은 무기의 재장전 알림은 이 사격과 관계없다. 구독을 바로 끊는다.
	StopWatchingReload();
	// 하나의 타이머만 다시 건다. 새 무기면 탄창·재장전 상태를 본 뒤 준비를 처음부터 하고,
	// 무기가 없으면 재확인을 기다린다. 표적을 잃었거나 죽었으면 여기서 능력이 끝난다.
	BeginPreparation();
}

void UPDAIRangedAttackAbility::ScheduleRecheck(const TCHAR* Reason, float DelaySeconds)
{
	// 횟수 제한 없이 다시 확인한다. 같은 원인이 이어지는 동안에는 로그를 한 번만 남긴다.
	if (LastWaitReason != Reason)
	{
		LastWaitReason = Reason;
		UE_LOG(LogPDAIRangedAttack, Warning, TEXT("%s: %s. %.1f초 후 다시 확인합니다."),
			*GetNameSafe(GetAvatarActorFromActorInfo()), Reason, DelaySeconds);
	}
	GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::BeginPreparation, DelaySeconds, false);
}

void UPDAIRangedAttackAbility::StopWatchingReload()
{
	if (UPDWeaponMagazineComponent* Magazine = WatchedMagazine.Get())
	{
		Magazine->OnReloadStateChanged.RemoveDynamic(this, &UPDAIRangedAttackAbility::HandleReloadStateChanged);
	}
	WatchedMagazine.Reset();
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
	// 진행 중인 공용 재장전은 취소하지 않는다. 구독만 끊고, 다음 교전이 완료를 기다린다.
	StopWatchingReload();
	if (UPDHeldItemComponent* HeldItems = ShotHeldItems.Get())
	{
		HeldItems->ReleaseHeldItemUse();
		HeldItems->OnLocalShotFired.Remove(ShotFiredHandle);
		HeldItems->OnHeldItemChanged.RemoveDynamic(this, &UPDAIRangedAttackAbility::HandleHeldItemChanged);
	}
	ShotFiredHandle.Reset();
	ShotHeldItems.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
