#include "PDHunterCombatComponent.h"
#include "PDHunter.h"
#include "AI/PDAIAim.h"
#include "AIController.h"
#include "AI/Components/PDAIWeaponControlComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/PDWorldItemActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"

UPDHunterCombatComponent::UPDHunterCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}
void UPDHunterCombatComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
		ShotHandle = CastChecked<APDHunter>(GetOwner())->GetHeldItemComponent()->OnLocalShotFired.AddUObject(this, &ThisClass::HandleShot);
}
void UPDHunterCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	StopAttack();
	CastChecked<APDHunter>(GetOwner())->GetHeldItemComponent()->OnLocalShotFired.Remove(ShotHandle);
	Super::EndPlay(Reason);
}
void UPDHunterCombatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UPDHunterCombatComponent, Phase);
	DOREPLIFETIME(UPDHunterCombatComponent, PhaseEndServerTime);
	DOREPLIFETIME(UPDHunterCombatComponent, AimPoint);
}
float UPDHunterCombatComponent::ServerTime() const
{
	const auto* State = GetWorld()->GetGameState();
	return State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}
void UPDHunterCombatComponent::SetPhase(EPDHunterAttackPhase NewPhase, float Duration)
{
	Phase = NewPhase;
	// BP 재인스턴싱의 EndPlay는 World가 사라진 뒤에도 호출될 수 있다.
	if (!GetWorld()) return;
	PhaseEndServerTime = ServerTime() + Duration;
	GetOwner()->ForceNetUpdate();
}
void UPDHunterCombatComponent::StopAttack()
{
	if (!GetOwner()->HasAuthority()) return;
	if (Phase == EPDHunterAttackPhase::Idle && !AttackWeapon.IsValid() && !bTriggerHeld) return;
	// 진행 중인 재장전과 스나이퍼 후딜 시각은 유지한다. 공격 중단으로 장전을 되돌리거나 후딜을 건너뛰지 않는다.
	// 종료 정리(EndPlay) 중에는 무기 제어 컴포넌트가 먼저 사라졌을 수 있다.
	if (auto* Control = GetOwner()->FindComponentByClass<UPDAIWeaponControlComponent>()) Control->ReleaseTrigger();
	bTriggerHeld = false;
	AttackTarget.Reset(); AttackWeapon.Reset(); LostSightSeconds = 0.f;
	if (Phase != EPDHunterAttackPhase::Idle) SetPhase(EPDHunterAttackPhase::Idle);
}
void UPDHunterCombatComponent::ReleaseTrigger()
{
	if (!bTriggerHeld) return;
	if (auto* Control = GetOwner()->FindComponentByClass<UPDAIWeaponControlComponent>()) Control->ReleaseTrigger();
	bTriggerHeld = false;
}
bool UPDHunterCombatComponent::IsInRecoveryDelay() const
{
	return Phase == EPDHunterAttackPhase::Recovery && ServerTime() < PhaseEndServerTime;
}

bool UPDHunterCombatComponent::GetShotView(FVector& Location, FRotator& Rotation) const
{
	if (Phase == EPDHunterAttackPhase::Idle) return false;
	GetOwner()->GetActorEyesViewPoint(Location, Rotation);
	Rotation = IsFixedShot() ? FixedRotation : (AimPoint - Location).Rotation();
	return true;
}
void UPDHunterCombatComponent::HandleShot(APDWorldItemActor* Item)
{
	if (!Item || AttackWeapon.Get() != Item) return;
	if (Phase == EPDHunterAttackPhase::Firing)
	{
		SetPhase(EPDHunterAttackPhase::Recovery, SniperRecoverySeconds);
		RecoveryEndServerTime = PhaseEndServerTime;
	}
	else if (Phase == EPDHunterAttackPhase::Shotgun)
	{
		// 누르고 있는 동안의 발 간격은 공용 발사 반복이 지킨다. 이 시각은 놓았다 다시 누르거나 교체한 뒤에만 쓴다.
		const auto* Fire = Cast<UPDFireActionDefinition>(Item->GetItemDefinition()->UseAction);
		NextShotgunShotServerTime = ServerTime() + (Fire ? Fire->ShotInterval : 0.f);
	}
}
void UPDHunterCombatComponent::UpdateShotgun(AActor& Target, const bool bVisible)
{
	auto* Hunter = CastChecked<APDHunter>(GetOwner());
	// 시야를 잃으면 바로 놓는다. 추격·수색은 컨트롤러가 이어서 한다.
	if (!bVisible) { if (Phase != EPDHunterAttackPhase::Idle) StopAttack(); return; }
	// 스나이퍼 추적 중 가까워지면 추적을 끝내고 샷건으로 바꾼다. 이미 시작한 고정 사격은 호출 전에 마친다.
	if (Phase == EPDHunterAttackPhase::Tracking) StopAttack();
	auto* Control = Hunter->FindComponentByClass<UPDAIWeaponControlComponent>();
	auto* Inventory = Hunter->GetInventoryComponent();
	if (Inventory->GetSelectedEquipmentSlot() != ShotgunSlot)
	{
		AttackWeapon.Reset();
		Inventory->ServerSelectEquipmentSlot(ShotgunSlot);
	}
	APDWorldItemActor* Weapon = Control->GetHeldWeapon();
	auto* Magazine = Control->GetHeldMagazine();
	if (Inventory->GetSelectedEquipmentSlot() != ShotgunSlot || !Weapon || !Magazine) return;
	if (Phase != EPDHunterAttackPhase::Shotgun)
	{
		AttackTarget = &Target;
		AimBone = PDAIAim::SelectBone(*Hunter, Target);
		SetPhase(EPDHunterAttackPhase::Shotgun);
	}
	AttackWeapon = Weapon;
	AimPoint = PDAIAim::GetPoint(Target, AimBone);
	if (auto* AI = Cast<AAIController>(Hunter->GetController())) AI->SetFocalPoint(AimPoint);
	// 꺼내기·재장전이 끝나기 전과 빈 탄창에서는 쏘지 않는다.
	if (!Hunter->GetHeldItemComponent()->IsReadyToUse(Weapon) || Magazine->IsReloading()) { ReleaseTrigger(); return; }
	if (Magazine->GetCurrentMagazineAmmo() == 0)
	{
		ReleaseTrigger();
		if (ServerTime() >= NextReloadAttempt) { Control->TryReload(); NextReloadAttempt = ServerTime() + .5f; }
		return;
	}
	if (!bTriggerHeld && ServerTime() >= NextShotgunShotServerTime) bTriggerHeld = Control->PressTrigger();
}
void UPDHunterCombatComponent::MulticastLockSound_Implementation(float StartServerTime)
{
	const auto* Hunter = CastChecked<APDHunter>(GetOwner());
	if (LockSound && Hunter->IsAlive() && Hunter->GetEncounterPhase() == EPDBossEncounterPhase::Engaged
		&& ServerTime() - StartServerTime < 1.f)
		UGameplayStatics::PlaySoundAtLocation(this, LockSound, GetOwner()->GetActorLocation());
}
void UPDHunterCombatComponent::UpdateAttack(AActor* Target, bool bVisible, float DeltaSeconds, float AttackRange)
{
	auto* Hunter = CastChecked<APDHunter>(GetOwner());
	if (!Hunter->HasAuthority()) return;
	if (!IsValid(Target) || !Hunter->IsAlive() || Hunter->GetEncounterPhase() != EPDBossEncounterPhase::Engaged)
	{ StopAttack(); return; }
	auto* Control = Hunter->FindComponentByClass<UPDAIWeaponControlComponent>();
	if (AttackWeapon.IsValid() && AttackWeapon.Get() != Control->GetHeldWeapon()) StopAttack();
	if (Phase == EPDHunterAttackPhase::Recovery)
	{
		// 빈 탄창의 재장전은 반격 기회인 후딜 동안 먼저 요청한다.
		auto* Magazine = Control->GetHeldMagazine();
		if (Magazine && Magazine->GetCurrentMagazineAmmo() == 0 && !Magazine->IsReloading() && ServerTime() >= NextReloadAttempt)
		{ Control->TryReload(); NextReloadAttempt = ServerTime() + .5f; }
		if (IsInRecoveryDelay() || (Magazine && Magazine->IsReloading())) return;
		SetPhase(EPDHunterAttackPhase::Idle);
	}
	if (AttackTarget.IsValid() && AttackTarget.Get() != Target) StopAttack();
	if (IsFixedShot())
	{
		if (ServerTime() < PhaseEndServerTime) return;
		if (Phase == EPDHunterAttackPhase::Firing) { StopAttack(); return; }
		// Press 성공과 실제 발사는 다르다. 실제 발사 알림이 올 때만 후딜을 시작한다.
		SetPhase(EPDHunterAttackPhase::Firing, .5f);
		Control->PressTrigger(); Control->ReleaseTrigger();
		return;
	}
	const float DistanceSquared = FVector::DistSquared(Hunter->GetActorLocation(), Target->GetActorLocation());
	if (DistanceSquared > FMath::Square(AttackRange)) { StopAttack(); return; }
	// 후딜은 반격 기회다. 공격이 중단됐거나 표적이 샷건 거리로 들어와도 끝날 때까지 새 공격을 시작하지 않는다.
	if (ServerTime() < RecoveryEndServerTime) return;
	auto* Inventory = Hunter->GetInventoryComponent();
	bool bUseShotgun = Inventory->GetSelectedEquipmentSlot() == ShotgunSlot;
	const APDWorldItemActor* HeldWeapon = Control->GetHeldWeapon();
	// 꺼내기는 끝까지 마친다. 준비 후에는 8~10m에서 현재 무기를 유지해 공격 공백을 만들지 않는다.
	if (!HeldWeapon || Hunter->GetHeldItemComponent()->IsReadyToUse(HeldWeapon))
	{
		const float SwitchRange = bUseShotgun ? ShotgunRange : FMath::Min(ShotgunEquipRange, ShotgunRange);
		bUseShotgun = DistanceSquared <= FMath::Square(SwitchRange);
	}
	if (bUseShotgun) { UpdateShotgun(*Target, bVisible); return; }
	if (Phase == EPDHunterAttackPhase::Shotgun) StopAttack();
	LostSightSeconds = bVisible ? 0.f : LostSightSeconds + DeltaSeconds;
	if (IsTracking() && LostSightSeconds >= .5f) { StopAttack(); return; }
	if (!bVisible && Phase == EPDHunterAttackPhase::Idle) return;
	if (Inventory->GetSelectedEquipmentSlot() != SniperSlot) Inventory->ServerSelectEquipmentSlot(SniperSlot);
	auto* Magazine = Control->GetHeldMagazine();
	if (Inventory->GetSelectedEquipmentSlot() != SniperSlot || !Magazine) return;
	if (Magazine->IsReloading()) return;
	if (Magazine->GetCurrentMagazineAmmo() == 0)
	{
		if (ServerTime() >= NextReloadAttempt) { Control->TryReload(); NextReloadAttempt = ServerTime() + .5f; }
		return;
	}
	if (Phase == EPDHunterAttackPhase::Idle) AimBone = PDAIAim::SelectBone(*Hunter, *Target);
	if (bVisible) AimPoint = PDAIAim::GetPoint(*Target, AimBone);
	if (auto* AI = Cast<AAIController>(Hunter->GetController())) AI->SetFocalPoint(AimPoint);
	if (Phase == EPDHunterAttackPhase::Idle)
	{
		AttackTarget = Target; AttackWeapon = Control->GetHeldWeapon();
		SetPhase(EPDHunterAttackPhase::Tracking, 1.5f);
	}
	else if (ServerTime() >= PhaseEndServerTime)
	{
		if (!bVisible) { StopAttack(); return; }
		// 전환 동작은 추적 시간에 포함한다. 꺼내기가 추적보다 길면 준비될 때까지 고정을 미룬다.
		if (!Hunter->GetHeldItemComponent()->IsReadyToUse(Control->GetHeldWeapon())) return;
		FVector Location; GetShotView(Location, FixedRotation);
		SetPhase(EPDHunterAttackPhase::Locked, SniperLockSeconds);
		if (auto* AI = Cast<AAIController>(Hunter->GetController())) { AI->StopMovement(); AI->SetFocalPoint(AimPoint); }
		Hunter->GetCharacterMovement()->StopMovementImmediately();
		MulticastLockSound(ServerTime());
	}
}
