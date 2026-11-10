#include "PDHunterCombatComponent.h"
#include "PDHunter.h"
#include "AI/PDAIAim.h"
#include "AIController.h"
#include "AI/Components/PDAIWeaponControlComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/PDWorldItemActor.h"
#include "Engine/World.h"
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
	PhaseEndServerTime = ServerTime() + Duration;
	GetOwner()->ForceNetUpdate();
}
void UPDHunterCombatComponent::StopAttack()
{
	if (!GetOwner()->HasAuthority()) return;
	if (Phase == EPDHunterAttackPhase::Idle && !AttackWeapon.IsValid()) return;
	auto* Control = GetOwner()->FindComponentByClass<UPDAIWeaponControlComponent>();
	Control->ReleaseTrigger();
	if (auto* Magazine = Control->GetHeldMagazine()) Magazine->CancelReload();
	AttackTarget.Reset(); AttackWeapon.Reset(); LostSightSeconds = 0.f;
	if (Phase != EPDHunterAttackPhase::Idle) SetPhase(EPDHunterAttackPhase::Idle);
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
	if (Phase == EPDHunterAttackPhase::Firing && AttackWeapon.Get() == Item)
		SetPhase(EPDHunterAttackPhase::Recovery, 2.5f);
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
		if (ServerTime() < PhaseEndServerTime || (Magazine && Magazine->IsReloading())) return;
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
	LostSightSeconds = bVisible ? 0.f : LostSightSeconds + DeltaSeconds;
	if (FVector::DistSquared(Hunter->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(AttackRange)
		|| (IsTracking() && LostSightSeconds >= .5f)) { StopAttack(); return; }
	if (!bVisible && Phase == EPDHunterAttackPhase::Idle) return;
	auto* Inventory = Hunter->GetInventoryComponent();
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
		FVector Location; GetShotView(Location, FixedRotation);
		SetPhase(EPDHunterAttackPhase::Locked, 1.f);
		if (auto* AI = Cast<AAIController>(Hunter->GetController())) { AI->StopMovement(); AI->SetFocalPoint(AimPoint); }
		MulticastLockSound(ServerTime());
	}
}
