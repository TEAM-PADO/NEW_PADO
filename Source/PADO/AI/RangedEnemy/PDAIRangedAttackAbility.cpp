#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemy.h"
#include "PDRangedEnemyController.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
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
	WeaponControlComponent = Enemy->FindComponentByClass<UPDAIWeaponControlComponent>();
	if (UPDAIWeaponControlComponent* Control = WeaponControlComponent.Get())
	{
		ReloadFinishedHandle = Control->OnReloadFinished.AddUObject(this, &ThisClass::HandleReloadFinished);
	}
	if (UPDHeldItemComponent* HeldItems = ShotHeldItems.Get())
	{
		ShotFiredHandle = HeldItems->OnLocalShotFired.AddUObject(this, &UPDAIRangedAttackAbility::HandleLocalShotFired);
		HeldItems->OnHeldItemChanged.AddUniqueDynamic(this, &UPDAIRangedAttackAbility::HandleHeldItemChanged);
	}
	CoverHoldHandle = Enemy->OnCoverHoldChanged.AddUObject(this, &UPDAIRangedAttackAbility::HandleCoverHoldChanged);
	CoverReloadHandle = Enemy->OnCoverReloadRequested.AddUObject(this, &UPDAIRangedAttackAbility::HandleCoverReloadRequested);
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
	// 엄폐 이동·대기 중에는 준비하지 않는다. 엄폐 보류가 풀리면 HandleCoverHoldChanged가 다시 부른다.
	if (Enemy->IsCoverHoldActive()) return;
	if (TryWaitForStanding()) return;
	// 검증된 엄폐 위치가 있으면 빈 탄창을 들고 시작해도 먼저 숨는다. 이동 실패 시 제자리 재장전으로 전환한다.
	if (const APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Enemy->GetController());
		Controller && Controller->HasSelectedCover())
	{
		const UPDWeaponMagazineComponent* Magazine = GetHeldMagazine();
		if (Magazine && Magazine->GetCurrentMagazineAmmo() <= 0) return;
	}
	// 무기가 없으면 준비하지 않고 무기를 들 때까지 기다린다. 빈 탄창이면 1.5초 준비 없이 재장전부터 한다.
	if (TryWaitForWeapon() || TryHandleEmptyMagazine()) return;
	if (auto* Controller = Cast<APDRangedEnemyController>(Enemy->GetController()))
	{
		FName AimBone;
		if (!Controller->IsMovingToFirePosition() && Controller->CanFireFromCurrentPosition(&AimBone))
		{
			Controller->SetShotSpread(0.0f, AimBone);
		}
	}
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

	if (Enemy->IsCoverHoldActive()) return;
	if (TryWaitForStanding()) return;
	// 준비 중에 무기를 내려놓았으면 능력을 끝내지 않고 다시 들 때까지 기다린다.
	if (TryWaitForWeapon()) return;
	// 준비 중 탄창이 비었으면 엄폐 이동을 먼저 끝낸다. 제자리 교전이면 기존처럼 즉시 재장전한다.
	if (Controller->HasSelectedCover())
	{
		const UPDWeaponMagazineComponent* Magazine = GetHeldMagazine();
		if (Magazine && Magazine->GetCurrentMagazineAmmo() <= 0) return;
	}
	// Press 반환값은 실제 발사 여부가 아니다.
	if (TryHandleEmptyMagazine()) return;
	const APDWorldItemActor* Item = ShotHeldItems->GetHeldItem();
	const UPDItemDefinition* ItemDefinition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	const UPDFireActionDefinition* FireDefinition = ItemDefinition ? Cast<UPDFireActionDefinition>(ItemDefinition->UseAction) : nullptr;
	if (!FireDefinition)
	{
		ScheduleRecheck(TEXT("현재 아이템은 Fire Action 총기가 아닙니다"), WeaponRecheckSeconds);
		return;
	}

	FName AimBone;
	if (Controller->IsMovingToFirePosition() || !Controller->CanFireFromCurrentPosition(&AimBone))
	{
		if (!Controller->HasSelectedCover())
		{
			Controller->TryMoveToFirePosition();
		}
		ScheduleRecheck(TEXT("사격 위치의 사선 또는 발사 공간이 막혔습니다"), WeaponRecheckSeconds);
		return;
	}

	// Combat 진입에서 허용한 첫 경고만 실행한다. 새 표적 발견 자체는 경고를 다시 허용하지 않는다.
	const bool bWarning = Enemy->ShouldFireWarningShot();
	if (bWarning)
	{
		const float MissAngle = GetWeaponSpreadHalfAngle(*Enemy) + WarningShotMissMarginDegrees;
		Controller->SetWarningShotAim(Target, MissAngle, WarningShotClearanceCm);
		ShotsRemaining = FMath::Max(1, WarningShotCount);
		if (FireDefinition->FireMode == EPDFireMode::Burst) ShotsRemaining = FMath::Max(ShotsRemaining, FireDefinition->BurstCount);
	}
	else
	{
		Controller->SetShotSpread(BurstSpreadHalfAngle, AimBone);
		ShotsRemaining = FireDefinition->FireMode == EPDFireMode::Automatic ? 0
			: (FireDefinition->FireMode == EPDFireMode::Burst ? FireDefinition->BurstCount : 1);
	}
	VolleyPhase = bWarning ? EPDAIVolleyPhase::Warning : EPDAIVolleyPhase::Burst;
	bTriggerReleasedForVolley = false;
	PressTrigger();
}

void UPDAIRangedAttackAbility::PressTrigger()
{
	UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	if (VolleyPhase == EPDAIVolleyPhase::None || !HeldItems) return;
	if (TryWaitForStanding()) return;
	// 자동 무기는 누르고 있는 동안 무기 정의의 발사 간격대로 쏜다. 경고 발수는 OnLocalShotFired로 센다.
	// 첫 발은 Press 안에서 바로 나갈 수 있으므로 발 처리 상태를 먼저 맞춘 뒤 누른다.
	bPressingTrigger = true;
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UPDAIWeaponControlComponent* WeaponControl = Avatar ? Avatar->FindComponentByClass<UPDAIWeaponControlComponent>() : nullptr;
	const bool bPressed = WeaponControl && WeaponControl->PressTrigger();
	bPressingTrigger = false;
	if (bReleasePendingAfterPress)
	{
		bReleasePendingAfterPress = false;
		ReleaseTriggerAfterShot();
	}
	if (!bPressed)
	{
		EndVolley();
		return;
	}
	if (!IsActive() || VolleyPhase == EPDAIVolleyPhase::None || bTriggerReleasedForVolley) return;
	const APDWorldItemActor* Item = HeldItems->GetHeldItem();
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	const UPDFireActionDefinition* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
	// 점사는 입력을 놓아도 끝까지 나간다. 마지막 발 전에 겨냥을 풀거나 다음 교전 준비로 넘어가지 않는다.
	const float TriggerTimeout = GetWeaponShotInterval()
		* (Fire && Fire->FireMode == EPDFireMode::Burst ? FMath::Max(1, Fire->BurstCount) : 1) + 0.3f;
	if (VolleyPhase == EPDAIVolleyPhase::Warning)
	{
		// 발사가 막혀 경고 탄이 나오지 않아도 방아쇠를 계속 누르고 있지 않는다.
		GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::EndVolley,
			TriggerTimeout, false);
	}
	else
	{
		const float MinDuration = FMath::Max(0.01f, BurstDurationMinSeconds);
		const float MaxDuration = FMath::Max(MinDuration, BurstDurationMaxSeconds);
		GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::EndVolley,
			Fire && Fire->FireMode != EPDFireMode::Automatic ? TriggerTimeout : FMath::FRandRange(MinDuration, MaxDuration), false);
	}
}

void UPDAIRangedAttackAbility::HandleTriggerShotsDone()
{
	if (!IsActive() || VolleyPhase == EPDAIVolleyPhase::None) return;
	if (VolleyPhase == EPDAIVolleyPhase::Warning && ShotsRemaining > 0)
	{
		bTriggerReleasedForVolley = false;
		// 경고 연발은 발마다 방아쇠를 따로 당겨 간격을 무기 발사 간격과 별도로 맞춘다.
		GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::PressTrigger,
			FMath::Max(GetWeaponShotInterval(), WarningShotIntervalSeconds), false);
		return;
	}
	EndVolley();
}

void UPDAIRangedAttackAbility::ReleaseTriggerAfterShot()
{
	if (!IsActive() || VolleyPhase == EPDAIVolleyPhase::None || bTriggerReleasedForVolley) return;
	if (AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		if (UPDAIWeaponControlComponent* WeaponControl = Avatar->FindComponentByClass<UPDAIWeaponControlComponent>()) WeaponControl->ReleaseTrigger();
	}
	bTriggerReleasedForVolley = true;
	// 발사 콜백 안에서 무기 능력의 나머지 처리가 끝나도록 상태 전환만 미룬다.
	TriggerReleaseTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UPDAIRangedAttackAbility::HandleTriggerShotsDone);
}

void UPDAIRangedAttackAbility::EndVolley()
{
	if (!IsActive()) return;
	const UPDWeaponMagazineComponent* Magazine = GetHeldMagazine();
	const bool bBurstEnded = VolleyPhase == EPDAIVolleyPhase::Burst
		|| (VolleyPhase == EPDAIVolleyPhase::Warning && IsValid(Magazine)
			&& Magazine->GetCurrentMagazineAmmo() <= 0);
	AbortVolley();
	// 남은 간격 후 다시 확인한다. 엄폐 보류가 켜지면 이 예약은 취소된다.
	GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::BeginPreparation,
		FMath::Max(0.01f, VolleyRestSeconds), false);
	// 일반 연발이나 탄창을 비운 경고사격 뒤에는 엄폐 주기에 숨으러 갈 것을 알린다.
	if (bBurstEnded)
	{
		if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo())) Enemy->NotifyBurstEnded();
	}
}

void UPDAIRangedAttackAbility::AbortVolley()
{
	// 새 발만 막는다. 이미 나간 발의 판정·연출은 무기 쪽이 그대로 처리한다.
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(TriggerReleaseTimer);
	if (AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		if (UPDAIWeaponControlComponent* WeaponControl = Avatar->FindComponentByClass<UPDAIWeaponControlComponent>()) WeaponControl->ReleaseTrigger();
	}
	if (const APawn* Enemy = Cast<APawn>(GetAvatarActorFromActorInfo()))
	{
		if (APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Enemy->GetController()))
		{
			Controller->ClearShotAim();
		}
	}
	VolleyPhase = EPDAIVolleyPhase::None;
	ShotsRemaining = 0;
	bPressingTrigger = false;
	bReleasePendingAfterPress = false;
	bTriggerReleasedForVolley = false;
}

float UPDAIRangedAttackAbility::GetWeaponShotInterval() const
{
	const UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	const UPDFireActionDefinition* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
	return Fire ? FMath::Max(Fire->ShotInterval, UPDFireActionDefinition::MinimumShotInterval) : 0.1f;
}

float UPDAIRangedAttackAbility::GetWeaponSpreadHalfAngle(const AActor& Shooter) const
{
	// 경고사격이 무기 자체의 퍼짐으로 표적에 들어오지 않도록 지금 조준 상태의 최대 퍼짐을 읽는다.
	const UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	const UPDAbilityDefinition* UseAction = Definition ? Definition->UseAction.Get() : nullptr;
	const UPDAimLineTraceTargeting* Targeting = UseAction ? Cast<UPDAimLineTraceTargeting>(UseAction->ActionTargeting) : nullptr;
	return Targeting ? Targeting->GetSpreadHalfAngleDegrees(&Shooter) : 0.0f;
}

UPDWeaponMagazineComponent* UPDAIRangedAttackAbility::GetHeldMagazine() const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const UPDAIWeaponControlComponent* WeaponControl = Avatar ? Avatar->FindComponentByClass<UPDAIWeaponControlComponent>() : nullptr;
	return WeaponControl ? WeaponControl->GetHeldMagazine() : nullptr;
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
	UPDAIWeaponControlComponent* Control = WeaponControlComponent.Get();
	if (Control && Control->GetWatchedMagazine()) return true;
	if (Magazine->IsReloading())
	{
		// 표적을 잃은 동안에도 계속된 재장전이다. 끝날 때까지 기다린다.
		if (Control) Control->WatchReload(*Magazine);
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
	// 플레이어와 같은 공용 재장전이다. AI 인벤토리의 호환 탄약이 있어야 채워진다.
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UPDAIWeaponControlComponent* WeaponControl = Avatar ? Avatar->FindComponentByClass<UPDAIWeaponControlComponent>() : nullptr;
	if (!HeldItems || !WeaponControl || !WeaponControl->TryReload())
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
		WeaponControlComponent->WatchReload(Magazine);
		return;
	}
	ScheduleRecheck(TEXT("재장전을 요청했지만 탄창이 채워지지 않았습니다"), ReloadRetrySeconds);
}

void UPDAIRangedAttackAbility::HandleReloadFinished(UPDWeaponMagazineComponent* Magazine)
{
	if (!Magazine || !IsActive()) return;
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
	UPDWeaponMagazineComponent* Watched = WeaponControlComponent.IsValid() ? WeaponControlComponent->GetWatchedMagazine() : nullptr;
	if (Watched && IsValid(NewHeldItem) && NewHeldItem->GetMagazineComponent() == Watched) return;
	// 내려놓은 무기의 재장전 알림은 이 사격과 관계없다. 구독을 바로 끊고, 당기던 방아쇠도 놓는다.
	StopWatchingReload();
	AbortVolley();
	// 하나의 타이머만 다시 건다. 새 무기면 탄창·재장전 상태를 본 뒤 준비를 처음부터 하고,
	// 무기가 없으면 재확인을 기다린다. 표적을 잃었거나 죽었으면 여기서 능력이 끝난다.
	BeginPreparation();
}

void UPDAIRangedAttackAbility::HandleCoverHoldChanged(const bool bHold)
{
	if (!IsActive()) return;
	if (bHold)
	{
		// 이동 중에는 새 발을 막고 준비·재확인 예약도 지운다. 진행 중인 재장전 대기는 유지한다.
		GetWorld()->GetTimerManager().ClearTimer(AttackTimer);
		AbortVolley();
		return;
	}
	bCoverReloadRequested = false;
	// 재장전 완료를 기다리는 중이면 완료 알림이 준비를 이어간다.
	if (!WeaponControlComponent.IsValid() || !WeaponControlComponent->GetWatchedMagazine()) BeginPreparation();
}

void UPDAIRangedAttackAbility::HandleCoverReloadRequested()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	if (!IsActive() || !Enemy || !Enemy->IsCoverHoldActive()) return;
	bCoverReloadRequested = true;
	// 엄폐 보류는 유지한다. 공용 재장전만 허용하고, 완료 후에도 사격 준비는 보류한다.
	TryHandleEmptyMagazine();
}

void UPDAIRangedAttackAbility::RetryCoverReload()
{
	if (!bCoverReloadRequested) { BeginPreparation(); return; }
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	if (!Enemy || !Enemy->IsCoverHoldActive()) { bCoverReloadRequested = false; BeginPreparation(); return; }
	TryHandleEmptyMagazine();
}

bool UPDAIRangedAttackAbility::TryWaitForStanding()
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	if (!Enemy || Enemy->HasCoverPosture(EPDAICoverPosture::Standing)) return false;
	AbortVolley();
	ScheduleRecheck(TEXT("기립 완료 전 사격 보류"), WeaponRecheckSeconds);
	return true;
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
	if (bCoverReloadRequested)
		GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::RetryCoverReload, DelaySeconds, false);
	else
		GetWorld()->GetTimerManager().SetTimer(AttackTimer, this, &UPDAIRangedAttackAbility::BeginPreparation, DelaySeconds, false);
}

void UPDAIRangedAttackAbility::StopWatchingReload()
{
	if (UPDAIWeaponControlComponent* Control = WeaponControlComponent.Get()) Control->StopWatchingReload();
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

	if (VolleyPhase == EPDAIVolleyPhase::None) return;
	// 실제로 나간 발이 있어야 이번 교전의 경고가 끝난 것이다.
	if (VolleyPhase == EPDAIVolleyPhase::Warning) Enemy->MarkWarningShotFired();
	const UPDItemDefinition* Definition = Item->GetItemDefinition();
	const UPDFireActionDefinition* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
	const bool bDiscreteTrigger = Fire && Fire->FireMode != EPDFireMode::Automatic;
	if (VolleyPhase == EPDAIVolleyPhase::Warning || bDiscreteTrigger) --ShotsRemaining;
	const UPDWeaponMagazineComponent* Magazine = GetHeldMagazine();
	// 발사 알림은 탄약 소비보다 먼저 오므로, 이 발로 탄창이 비는지를 본다.
	const bool bMagazineEmptyAfterShot = Magazine && Magazine->GetCurrentMagazineAmmo() <= 1;
	if ((VolleyPhase == EPDAIVolleyPhase::Warning && (!Fire || Fire->FireMode != EPDFireMode::Burst || ShotsRemaining <= 0))
		|| (bDiscreteTrigger && ShotsRemaining <= 0) || bMagazineEmptyAfterShot)
	{
		if (bMagazineEmptyAfterShot) ShotsRemaining = 0;
		// Press 내부의 첫 발은 Press가 누름 핸들을 저장한 직후, 이후의 발은 이 콜백에서 즉시 놓는다.
		if (bPressingTrigger) bReleasePendingAfterPress = true;
		else ReleaseTriggerAfterShot();
	}
}

void UPDAIRangedAttackAbility::CancelForLostTarget()
{
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
}

void UPDAIRangedAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(AttackTimer);
	// 공격 종료·표적 상실·사망: 방아쇠를 놓아 새 발을 즉시 막고 조준 보정을 지운다.
	AbortVolley();
	// 진행 중인 공용 재장전은 취소하지 않는다. 구독만 끊고, 다음 교전이 완료를 기다린다.
	StopWatchingReload();
	if (UPDAIWeaponControlComponent* Control = WeaponControlComponent.Get()) Control->OnReloadFinished.Remove(ReloadFinishedHandle);
	ReloadFinishedHandle.Reset();
	WeaponControlComponent.Reset();
	if (UPDHeldItemComponent* HeldItems = ShotHeldItems.Get())
	{
		HeldItems->OnLocalShotFired.Remove(ShotFiredHandle);
		HeldItems->OnHeldItemChanged.RemoveDynamic(this, &UPDAIRangedAttackAbility::HandleHeldItemChanged);
	}
	ShotFiredHandle.Reset();
	ShotHeldItems.Reset();
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo()))
	{
		Enemy->OnCoverHoldChanged.Remove(CoverHoldHandle);
		Enemy->OnCoverReloadRequested.Remove(CoverReloadHandle);
	}
	CoverHoldHandle.Reset();
	CoverReloadHandle.Reset();
	bCoverReloadRequested = false;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
