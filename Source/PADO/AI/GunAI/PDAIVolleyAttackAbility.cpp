#include "PDAIVolleyAttackAbility.h"

#include "PDGunAICharacter.h"
#include "PDGunAIController.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Engine/World.h"
#include "TimerManager.h"

UPDAIVolleyAttackAbility::UPDAIVolleyAttackAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
}

APDGunAICharacter* UPDAIVolleyAttackAbility::GetBody() const
{
	return Cast<APDGunAICharacter>(GetAvatarActorFromActorInfo());
}

APDGunAIController* UPDAIVolleyAttackAbility::GetGunController() const
{
	const APDGunAICharacter* Body = GetBody();
	return Body ? Cast<APDGunAIController>(Body->GetController()) : nullptr;
}

void UPDAIVolleyAttackAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	APDGunAICharacter* Body = GetBody();
	if (!ActorInfo || !ActorInfo->IsNetAuthority() || !Body || !GetGunController()
		|| !Body->GetHeldItemComponent() || !Body->GetWeaponControlComponent())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	HeldItems = Body->GetHeldItemComponent();
	WeaponControl = Body->GetWeaponControlComponent();
	ShotFiredHandle = HeldItems->OnLocalShotFired.AddUObject(this, &ThisClass::HandleLocalShotFired);
	HeldItems->OnHeldItemChanged.AddUniqueDynamic(this, &ThisClass::HandleHeldItemChanged);
	ReloadFinishedHandle = WeaponControl->OnReloadFinished.AddUObject(this, &ThisClass::HandleReloadFinished);
	Schedule(PreparationSeconds, &ThisClass::StartVolley);
}

void UPDAIVolleyAttackAbility::Schedule(const float Seconds, void (UPDAIVolleyAttackAbility::*Function)())
{
	// 0초 타이머는 예약이 지워지므로 최소 간격을 둔다. 준비·휴식·재확인은 이 타이머 하나라 겹치지 않는다.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(StepTimer, this, Function, FMath::Max(Seconds, 0.01f), false);
	}
}

const UPDFireActionDefinition* UPDAIVolleyAttackAbility::GetHeldFireDefinition() const
{
	const UPDHeldItemComponent* Items = HeldItems.Get();
	const APDWorldItemActor* Item = Items ? Items->GetHeldItem() : nullptr;
	const UPDItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	return Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
}

float UPDAIVolleyAttackAbility::GetWeaponShotInterval() const
{
	const UPDFireActionDefinition* Fire = GetHeldFireDefinition();
	return Fire ? FMath::Max(Fire->ShotInterval, UPDFireActionDefinition::MinimumShotInterval) : 0.1f;
}

void UPDAIVolleyAttackAbility::StartVolley()
{
	const APDGunAICharacter* Body = GetBody();
	APDGunAIController* Controller = GetGunController();
	UPDAIWeaponControlComponent* Control = WeaponControl.Get();
	if (!IsActive() || !Body || !Body->IsAlive() || !Controller || !Control || !IsValid(Controller->GetCurrentTarget()))
	{
		CancelForLostTarget();
		return;
	}

	// 빈 탄창은 공용 재장전으로 채운다. 몽타주가 없는 AI 총기는 요청 안에서 채워지므로 따로 쉰다.
	const UPDWeaponMagazineComponent* Magazine = Control->GetHeldMagazine();
	const bool bWasEmpty = Magazine && !Magazine->IsReloading() && Magazine->GetCurrentMagazineAmmo() <= 0;
	switch (Control->EnsureLoaded())
	{
	case EPDAIWeaponReadiness::Reloading:
		// 재장전 완료 알림(HandleReloadFinished)이 이어서 준비한다.
		return;
	case EPDAIWeaponReadiness::NoWeapon:
	case EPDAIWeaponReadiness::ReloadRejected:
		Schedule(RecheckSeconds, &ThisClass::StartVolley);
		return;
	case EPDAIWeaponReadiness::Ready:
		break;
	}
	if (bWasEmpty)
	{
		Schedule(ReloadPauseSeconds, &ThisClass::StartVolley);
		return;
	}
	if (!GetHeldFireDefinition())
	{
		Schedule(RecheckSeconds, &ThisClass::StartVolley);
		return;
	}

	// 몸(포탑)이 표적 쪽으로 충분히 돌아야 연발을 시작한다. 사선이 막히면 쏘지 않는다.
	FName Bone;
	if (!Controller->IsFacingCurrentTarget(MaxFacingErrorDegrees) || !Controller->CanShootTarget(&Bone))
	{
		Schedule(RecheckSeconds, &ThisClass::StartVolley);
		return;
	}

	Controller->SetShotAim(VolleySpreadHalfAngle, Bone);
	ShotsToFire = FMath::RandRange(FMath::Max(1, MinShotsPerVolley), FMath::Max(MinShotsPerVolley, MaxShotsPerVolley));
	ShotsFired = 0;
	bVolleyActive = true;
	PendingAfterShot.Reset();
	PressTrigger();
}

void UPDAIVolleyAttackAbility::PressTrigger()
{
	if (!IsActive() || !bVolleyActive) return;
	// 첫 발은 누르는 호출 안에서 바로 나갈 수 있다. 그 발의 처리는 누름 핸들이 저장된 뒤에 한다.
	bPressingTrigger = true;
	const bool bPressed = WeaponControl.IsValid() && WeaponControl->PressTrigger();
	bPressingTrigger = false;
	bTriggerHeld = bPressed;
	if (PendingAfterShot.IsSet())
	{
		const EAfterShot After = PendingAfterShot.GetValue();
		PendingAfterShot.Reset();
		ApplyAfterShot(After);
		return;
	}
	if (!bPressed)
	{
		FinishVolley(RecheckSeconds);
		return;
	}
	ArmWatchdog();
}

void UPDAIVolleyAttackAbility::HandleLocalShotFired(APDWorldItemActor* Item)
{
	const UPDHeldItemComponent* Items = HeldItems.Get();
	if (!IsActive() || !bVolleyActive || !Items || Item != Items->GetHeldItem()) return;
	++ShotsFired;
	const UPDWeaponMagazineComponent* Magazine = WeaponControl.IsValid() ? WeaponControl->GetHeldMagazine() : nullptr;
	// 발사 알림은 탄약 소비보다 먼저 오므로, 이 발로 탄창이 비는지를 본다.
	const bool bEmptyAfterShot = Magazine && Magazine->GetCurrentMagazineAmmo() <= 1;
	const UPDFireActionDefinition* Fire = GetHeldFireDefinition();
	EAfterShot After = EAfterShot::Continue;
	if (ShotsFired >= ShotsToFire || bEmptyAfterShot)
	{
		After = EAfterShot::Finish;
	}
	else if (Fire && (Fire->FireMode == EPDFireMode::SemiAutomatic
		|| (Fire->FireMode == EPDFireMode::Burst && ShotsFired % FMath::Max(1, Fire->BurstCount) == 0)))
	{
		// 단발·점사는 한 번 누를 때 정해진 발만 나간다. 다음 발 간격 뒤 다시 당긴다.
		After = EAfterShot::Repress;
	}
	if (bPressingTrigger)
	{
		PendingAfterShot = After;
		return;
	}
	ApplyAfterShot(After);
}

void UPDAIVolleyAttackAbility::ApplyAfterShot(const EAfterShot After)
{
	switch (After)
	{
	case EAfterShot::Continue:
		ArmWatchdog();
		return;
	case EAfterShot::Repress:
		if (WeaponControl.IsValid()) WeaponControl->ReleaseTrigger();
		bTriggerHeld = false;
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(WatchdogTimer);
		Schedule(GetWeaponShotInterval(), &ThisClass::PressTrigger);
		return;
	case EAfterShot::Finish:
		ReleaseTriggerAndFinish();
		return;
	}
}

void UPDAIVolleyAttackAbility::ArmWatchdog()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(WatchdogTimer, this, &ThisClass::HandleWatchdog,
			GetWeaponShotInterval() * 2.0f + 0.3f, false);
	}
}

void UPDAIVolleyAttackAbility::HandleWatchdog()
{
	// 누르고 있어도 발이 나오지 않는다(발사 공간 막힘 등). 계속 누르지 않는다.
	if (IsActive() && bVolleyActive) ReleaseTriggerAndFinish();
}

void UPDAIVolleyAttackAbility::ReleaseTriggerAndFinish()
{
	if (WeaponControl.IsValid()) WeaponControl->ReleaseTrigger();
	bTriggerHeld = false;
	UWorld* World = GetWorld();
	if (!World) return;
	World->GetTimerManager().ClearTimer(WatchdogTimer);
	// 발사 콜백 안에서 무기 쪽 나머지 처리가 끝나도록 상태 전환만 다음 틱으로 미룬다.
	World->GetTimerManager().ClearTimer(StepTimer);
	StepTimer = World->GetTimerManager().SetTimerForNextTick(this, &ThisClass::FinishVolleyWithRest);
}

void UPDAIVolleyAttackAbility::FinishVolleyWithRest()
{
	if (!IsActive()) return;
	FinishVolley(FMath::FRandRange(MinVolleyRestSeconds, FMath::Max(MinVolleyRestSeconds, MaxVolleyRestSeconds)));
}

void UPDAIVolleyAttackAbility::FinishVolley(const float RestSeconds)
{
	AbortVolley();
	Schedule(RestSeconds, &ThisClass::StartVolley);
}

void UPDAIVolleyAttackAbility::AbortVolley()
{
	// 새 발만 막는다. 이미 나간 발의 판정·연출은 무기 쪽이 그대로 처리한다.
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(WatchdogTimer);
	if (bTriggerHeld && WeaponControl.IsValid()) WeaponControl->ReleaseTrigger();
	if (APDGunAIController* Controller = GetGunController()) Controller->ClearShotAim();
	bTriggerHeld = false;
	bVolleyActive = false;
	bPressingTrigger = false;
	PendingAfterShot.Reset();
	ShotsToFire = 0;
	ShotsFired = 0;
}

void UPDAIVolleyAttackAbility::HandleReloadFinished(UPDWeaponMagazineComponent* Magazine)
{
	if (!IsActive() || bVolleyActive) return;
	// 완료면 탄이 채워진 뒤 이 알림이 온다. 끊겼으면 다음 준비가 다시 재장전을 요청한다.
	Schedule(RecheckSeconds, &ThisClass::StartVolley);
}

void UPDAIVolleyAttackAbility::HandleHeldItemChanged(APDWorldItemActor* NewHeldItem)
{
	if (!IsActive()) return;
	// 내려놓은 무기의 연발·재장전 대기는 이어 쓰지 않는다. 새 무기로 준비부터 다시 한다.
	if (WeaponControl.IsValid()) WeaponControl->StopWatchingReload();
	AbortVolley();
	Schedule(RecheckSeconds, &ThisClass::StartVolley);
}

void UPDAIVolleyAttackAbility::CancelForLostTarget()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
}

void UPDAIVolleyAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const bool bReplicateEndAbility, const bool bWasCancelled)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(StepTimer);
	AbortVolley();
	// 진행 중인 공용 재장전은 취소하지 않는다. 구독만 끊는다.
	if (UPDAIWeaponControlComponent* Control = WeaponControl.Get())
	{
		Control->StopWatchingReload();
		Control->OnReloadFinished.Remove(ReloadFinishedHandle);
	}
	if (UPDHeldItemComponent* Items = HeldItems.Get())
	{
		Items->OnLocalShotFired.Remove(ShotFiredHandle);
		Items->OnHeldItemChanged.RemoveDynamic(this, &ThisClass::HandleHeldItemChanged);
	}
	ReloadFinishedHandle.Reset();
	ShotFiredHandle.Reset();
	WeaponControl.Reset();
	HeldItems.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
