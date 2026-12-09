#include "PDHunterCombatComponent.h"
#include "PDHunter.h"
#include "PDHunterAIController.h"
#include "PDHunterTrap.h"
#include "PDHunterTrapComponent.h"
#include "AI/PDAIAim.h"
#include "AIController.h"
#include "AI/Components/PDAIWeaponControlComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Struct/PDItemInstance.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Trait/PDItemMagazineTrait.h"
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
	bTrapShot = false; LockedTrap.Reset();
	if (Phase != EPDHunterAttackPhase::Idle) SetPhase(EPDHunterAttackPhase::Idle);
}
void UPDHunterCombatComponent::QueueTrapShot(APDHunterTrap& Trap)
{
	const bool bFirst = !bTrapShot && !GetNextTrapShot();
	TrapShots.Add(&Trap);
	// 앞선 덫 반응이 없으면 바로 그 플레이어로 우선 전환한다. 나머지는 차례가 오면 UpdateTrapShot이 전환한다.
	if (bFirst)
		if (auto* AI = Cast<APDHunterAIController>(CastChecked<APawn>(GetOwner())->GetController())) AI->SetPriorityTarget(Trap.GetCapturedPlayer());
}
APDHunterTrap* UPDHunterCombatComponent::GetNextTrapShot()
{
	// 덫은 속박이 끝나면 제거된다. 대기 중 풀렸거나 부서진 요청은 건너뛴다.
	TrapShots.RemoveAll([](const TWeakObjectPtr<APDHunterTrap>& Trap) { return !Trap.IsValid() || !Trap->GetCapturedPlayer(); });
	return TrapShots.IsEmpty() ? nullptr : TrapShots[0].Get();
}
const APDHunterTrap* UPDHunterCombatComponent::FindPendingTrap() const
{
	const TWeakObjectPtr<APDHunterTrap>* Found = TrapShots.FindByPredicate([](const TWeakObjectPtr<APDHunterTrap>& Trap)
		{ return Trap.IsValid() && Trap->GetCapturedPlayer(); });
	return Found ? Found->Get() : nullptr;
}
bool UPDHunterCombatComponent::CanPauseForThrow() const
{
	return !IsFixedShot() && !FindPendingTrap();
}
AActor* UPDHunterCombatComponent::GetTrapShotTarget() const
{
	const APDHunterTrap* Trap = bTrapShot ? LockedTrap.Get() : FindPendingTrap();
	return Trap ? Trap->GetCapturedPlayer() : nullptr;
}
bool UPDHunterCombatComponent::HasTrapShotFor(const AActor& Target) const
{
	const AActor* Player = GetTrapShotTarget();
	return Player && Player == &Target;
}
bool UPDHunterCombatComponent::PrepareTrapSniper()
{
	auto* Hunter = CastChecked<APDHunter>(GetOwner());
	auto* Control = Hunter->FindComponentByClass<UPDAIWeaponControlComponent>();
	auto* Inventory = Hunter->GetInventoryComponent();
	if (Inventory->GetSelectedEquipmentSlot() == SniperSlot)
	{
		// 꺼내는 중이면 들고 있는 탄창으로 판단한다. 빈 탄창은 기존 재장전을 요청하고 끝날 때까지 기다린다.
		auto* Magazine = Control->GetHeldMagazine();
		if (!Magazine || Magazine->IsReloading()) return false;
		if (Magazine->GetCurrentMagazineAmmo() > 0) return true;
		if (ServerTime() >= NextReloadAttempt) { Control->TryReload(); NextReloadAttempt = ServerTime() + .5f; }
		return false;
	}
	// 넣어 둔 스나이퍼에 탄이 있으면 전환을 고정 시간 안에서 한다. 없으면 먼저 꺼내 재장전한다.
	FPDItemInstance Sniper;
	if (Inventory->GetEquippedItem(SniperSlot, Sniper) && Sniper.LoadedAmmo > 0) return true;
	StopAttack();
	Inventory->ServerSelectEquipmentSlot(SniperSlot);
	return false;
}
void UPDHunterCombatComponent::LockAim(const float LockSeconds, const bool bWarningSound)
{
	auto* Hunter = CastChecked<APDHunter>(GetOwner());
	FVector Eye;
	Hunter->GetActorEyesViewPoint(Eye, FixedRotation);
	FixedRotation = (AimPoint - Eye).Rotation();
	SetPhase(EPDHunterAttackPhase::Locked, LockSeconds);
	if (auto* AI = Cast<AAIController>(Hunter->GetController())) { AI->StopMovement(); AI->SetFocalPoint(AimPoint); }
	Hunter->GetCharacterMovement()->StopMovementImmediately();
	if (bWarningSound) MulticastLockSound(ServerTime());
	Hunter->PlayVoice(EPDHunterVoice::Lock);
}
bool UPDHunterCombatComponent::UpdateTrapShot(AActor& Target, const bool bVisible, const float AttackRange)
{
	auto* Hunter = CastChecked<APDHunter>(GetOwner());
	auto* Control = Hunter->FindComponentByClass<UPDAIWeaponControlComponent>();
	auto* Inventory = Hunter->GetInventoryComponent();
	if (bTrapShot)
	{
		// 고정 중 먼저 풀렸으면(덫 제거) 사격을 취소한다. 다른 덫의 속박은 같은 속박으로 보지 않는다.
		const APDHunterTrap* Trap = LockedTrap.Get();
		if (!Trap || Trap->GetCapturedPlayer() != AttackTarget.Get()) { StopAttack(); return false; }
		// 속박된 표적은 피할 수 없으므로 발사 직전까지 머리를 따라 고정 방향을 갱신한다(속박 동작으로 머리가 움직여도 맞게).
		if (bVisible && &Target == AttackTarget.Get())
		{
			FVector Eye;
			Hunter->GetActorEyesViewPoint(Eye, FixedRotation);
			AimPoint = PDAIAim::GetPoint(Target, TEXT("head"));
			FixedRotation = (AimPoint - Eye).Rotation();
			if (auto* AI = Cast<AAIController>(Hunter->GetController())) AI->SetFocalPoint(AimPoint);
		}
		if (ServerTime() < PhaseEndServerTime) return true;
		// 고정 시간(0.3초)이 꺼내기(0.4초)·재장전보다 짧을 수 있다. 속박이 이어지는 동안은 스나이퍼가 준비될 때까지 기다린다.
		// 여기서 취소하면 덫 요청이 이미 대기열에서 빠져 다시 오지 않고, 샷건 거리면 샷건으로 돌아간다.
		APDWorldItemActor* Weapon = Control->GetHeldWeapon();
		auto* Magazine = Control->GetHeldMagazine();
		if (Inventory->GetSelectedEquipmentSlot() != SniperSlot) Inventory->ServerSelectEquipmentSlot(SniperSlot);
		if (Inventory->GetSelectedEquipmentSlot() != SniperSlot || !Weapon || !Hunter->GetHeldItemComponent()->IsReadyToUse(Weapon)
			|| !Magazine || Magazine->IsReloading()) return true;
		if (Magazine->GetCurrentMagazineAmmo() == 0)
		{
			if (ServerTime() >= NextReloadAttempt) { Control->TryReload(); NextReloadAttempt = ServerTime() + .5f; }
			return true;
		}
		bTrapShot = false; LockedTrap.Reset();
		AttackWeapon = Weapon;
		SetPhase(EPDHunterAttackPhase::Firing, .5f);
		Control->PressTrigger(); Control->ReleaseTrigger();
		return true;
	}
	// 이미 방아쇠를 당긴 사격(Firing)만 마친다. 아직 쏘지 않은 일반 고정은 덫에 걸리기 전 위치를 겨눈 것이라 덫 반응이 취소한다.
	APDHunterTrap* Trap = Phase == EPDHunterAttackPhase::Firing ? nullptr : GetNextTrapShot();
	if (!Trap) return false;
	AActor* Player = Trap->GetCapturedPlayer();
	if (&Target != Player)
	{
		// 다른 플레이어를 겨눈 일반 고정은 지금 끊는다. 컨트롤러가 덫 표적으로 바꾸기 전에 고정이 끝나 쏘지 않게.
		if (Phase == EPDHunterAttackPhase::Locked) StopAttack();
		if (auto* AI = Cast<APDHunterAIController>(Hunter->GetController())) AI->SetPriorityTarget(Player);
		return false;
	}
	// 덫 반응은 후딜을 기다리지 않는다. 후딜은 반격 기회인데 속박된 표적은 반격할 수 없다(속박이 먼저 끝나면 덫이 무의미해진다).
	// 사거리·사선은 컨트롤러가 사격 위치로 이동해 확보한다.
	if (!bVisible || FVector::DistSquared(Hunter->GetActorLocation(), Target.GetActorLocation()) > FMath::Square(AttackRange))
	{
		if (Phase != EPDHunterAttackPhase::Idle) StopAttack();
		return true;
	}
	// 빈 탄창으로 고정을 시작하지 않는다. 준비하는 동안 속박이 끝나면 다음 판단에서 요청이 사라진다.
	if (!PrepareTrapSniper()) return true;
	// 진행 중인 다른 공격을 취소하고 추적 조준 없이 머리 위치로 고정한다. 탄창·재장전 상태는 그대로다.
	TrapShots.RemoveAt(0);
	StopAttack();
	if (Inventory->GetSelectedEquipmentSlot() != SniperSlot) Inventory->ServerSelectEquipmentSlot(SniperSlot);
	AttackTarget = &Target;
	LockedTrap = Trap;
	bTrapShot = true;
	AimPoint = PDAIAim::GetPoint(Target, TEXT("head"));
	LockAim(TrapLockSeconds, false);
	return true;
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

bool UPDHunterCombatComponent::IsBodyFacingAim(const float MaxAngleDegrees) const
{
	// 실제 몸 방향(컨트롤러 시선이 아님)과 조준점의 수평 방향만 비교한다. 위아래 조준은 발사 방향이 맡는다.
	const FVector Location = GetOwner()->GetActorLocation();
	const FVector ToAim(AimPoint.X - Location.X, AimPoint.Y - Location.Y, 0.0);
	const double AimLengthSquared = ToAim.SizeSquared();
	// 거의 바로 위·아래면 수평 방향이 정해지지 않는다. 높이만 다른 표적을 막지 않는다.
	if (AimLengthSquared < FMath::Square(50.0)) return true;
	FVector Forward = GetOwner()->GetActorForwardVector();
	Forward.Z = 0.0;
	const double ForwardLengthSquared = Forward.SizeSquared();
	if (ForwardLengthSquared < UE_KINDA_SMALL_NUMBER) return true;
	// 각도 대신 코사인과 내적으로 비교한다(acos 없음).
	const double MinCos = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(MaxAngleDegrees, 0.f, 180.f)));
	return FVector::DotProduct(Forward, ToAim) >= MinCos * FMath::Sqrt(ForwardLengthSquared * AimLengthSquared);
}

bool UPDHunterCombatComponent::IsShotgunShotAllowed() const
{
	const auto* Hunter = Cast<APDHunter>(GetOwner());
	const auto* Traps = Hunter ? Hunter->GetTrapComponent() : nullptr;
	if (Traps && Traps->IsThrowingOrReturning()) return false;
	// 교전 한도에 닿은 뒤 다음 판단 전에 공용 발사 반복이 한 발 더 쏘지 않게 한다.
	if (IsShotgunBurstOver() || IsShotgunLockedOut()) return false;
	return IsBodyFacingAim(FMath::Max(ShotgunFireStartAngleDegrees, ShotgunFireStopAngleDegrees));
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
		bSniperShotSignal = true;
	}
	else if (Phase == EPDHunterAttackPhase::Shotgun)
	{
		// 누르고 있는 동안의 발 간격은 공용 발사 반복이 지킨다. 이 시각은 놓았다 다시 누르거나 교체한 뒤에만 쓴다.
		const auto* Fire = Cast<UPDFireActionDefinition>(Item->GetItemDefinition()->UseAction);
		NextShotgunShotServerTime = ServerTime() + (Fire ? Fire->ShotInterval : 0.f);
		if (bShotgunBurstActive) ++ShotgunBurstShotCount;
	}
}
bool UPDHunterCombatComponent::IsShotgunBurstOver() const
{
	return bShotgunBurstActive && (ShotgunBurstShotCount >= ShotgunBurstShots
		|| ServerTime() - ShotgunBurstStartServerTime >= ShotgunBurstSeconds);
}
void UPDHunterCombatComponent::EndShotgunBurst()
{
	StopAttack();
	ResetShotgunBurst();
	ShotgunLockoutEndServerTime = ServerTime() + ShotgunLockoutSeconds;
	bShotgunBurstEndedSignal = true;
}
void UPDHunterCombatComponent::ResetShotgunBurst()
{
	bShotgunBurstActive = false;
	ShotgunBurstShotCount = 0;
	ShotgunBurstStartServerTime = 0.f;
	bShotgunBurstEndedSignal = false;
}
bool UPDHunterCombatComponent::IsShotgunLockedOut() const
{
	return ServerTime() < ShotgunLockoutEndServerTime;
}
bool UPDHunterCombatComponent::ConsumeSniperShotFired()
{
	const bool bFired = bSniperShotSignal;
	bSniperShotSignal = false;
	return bFired;
}
bool UPDHunterCombatComponent::ConsumeShotgunBurstEnded()
{
	const bool bEnded = bShotgunBurstEndedSignal;
	bShotgunBurstEndedSignal = false;
	return bEnded;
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
		// 교전 한도는 첫 진입부터 센다. 투척·잠깐 가려짐으로 단계를 다시 들어와도 같은 교전으로 이어 센다.
		if (!bShotgunBurstActive)
		{
			bShotgunBurstActive = true;
			ShotgunBurstStartServerTime = ServerTime();
			ShotgunBurstShotCount = 0;
		}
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
	// 몸이 조준점 쪽으로 돌아선 뒤에만 쏜다. 누를 때는 시작 각, 누르고 있는 동안은 더 넓은 중단 각으로 봐서
	// 경계에서 누름·놓음이 반복되지 않게 한다. 몸은 기존 시선 회전으로만 돌린다(순간 회전 없음).
	// 판단 사이의 발은 공용 발사 반복이 발마다 IsShotgunShotAllowed로 막는다.
	const float AlignAngle = bTriggerHeld ? FMath::Max(ShotgunFireStartAngleDegrees, ShotgunFireStopAngleDegrees)
		: ShotgunFireStartAngleDegrees;
	if (!IsBodyFacingAim(AlignAngle)) { ReleaseTrigger(); return; }
	if (!bTriggerHeld && ServerTime() >= NextShotgunShotServerTime) bTriggerHeld = Control->PressTrigger();
}
void UPDHunterCombatComponent::MulticastLockSound_Implementation(float StartServerTime)
{
	const auto* Hunter = CastChecked<APDHunter>(GetOwner());
	if (LockSound && Hunter->IsAlive() && Hunter->GetEncounterPhase() == EPDBossEncounterPhase::Engaged
		&& ServerTime() - StartServerTime < 1.f)
		UGameplayStatics::PlaySoundAtLocation(this, LockSound, GetOwner()->GetActorLocation());
}
void UPDHunterCombatComponent::UpdateHolsteredReload()
{
	auto* Hunter = CastChecked<APDHunter>(GetOwner());
	auto* Inventory = Hunter->GetInventoryComponent();
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	if (!Catalog || !Hunter->IsAlive()) { HolsteredRefillServerTimes.Reset(); return; }
	const float Now = ServerTime();
	for (const int32 Slot : {ShotgunSlot, SniperSlot})
	{
		FPDItemInstance Weapon;
		const UPDItemDefinition* Definition = Inventory->GetEquippedItem(Slot, Weapon) ? Catalog->FindDefinition(Weapon.ItemId) : nullptr;
		const UPDItemMagazineTrait* Magazine = Definition ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr;
		// 손에 든 무기는 손 재장전 규칙을 따른다. 가득 찬 무기는 셀 것이 없다.
		if (!Magazine || Slot == Inventory->GetSelectedEquipmentSlot() || Weapon.LoadedAmmo >= Magazine->Capacity)
		{
			HolsteredRefillServerTimes.Remove(Slot);
			continue;
		}
		const float* RefillTime = HolsteredRefillServerTimes.Find(Slot);
		if (!RefillTime) { HolsteredRefillServerTimes.Add(Slot, Now + HolsteredReloadSeconds); continue; }
		if (Now < *RefillTime) continue;
		HolsteredRefillServerTimes.Remove(Slot);
		int32 Ammo = Magazine->Capacity;
		FGameplayTag Kind = Weapon.LoadedAmmoItemId.IsValid() ? Weapon.LoadedAmmoItemId : Magazine->StartingAmmoItemId;
		if (Magazine->UsesInventoryAmmo())
		{
			// 인벤토리 탄을 쓰는 무기는 손 재장전과 같은 규칙으로 탄종을 고르고 정산한다. 탄이 없으면 채우지 않는다.
			const FGameplayTag Target = Inventory->ResolveReloadAmmo(*Magazine, Weapon.LoadedAmmo, Weapon.LoadedAmmoItemId, FGameplayTag());
			if (!Target.IsValid() || !Inventory->ServerSettleReload(*Magazine, Weapon.LoadedAmmo, Weapon.LoadedAmmoItemId, Target, Ammo, Kind))
				continue;
		}
		// 장착칸의 장전 탄만 바꾼다. 꺼내면 무기 액터가 이 값으로 탄창을 만든다.
		Inventory->RecordEquippedAmmo(Weapon.InstanceId, Ammo, Kind);
	}
}
void UPDHunterCombatComponent::UpdateAttack(AActor* Target, bool bVisible, float DeltaSeconds, float AttackRange)
{
	auto* Hunter = CastChecked<APDHunter>(GetOwner());
	if (!Hunter->HasAuthority()) return;
	// 넣어 둔 무기는 교전 여부와 상관없이 채운다(빈 스나이퍼를 넣고 샷건을 쓰다 다시 꺼내도 바로 쏘게).
	UpdateHolsteredReload();
	if (!IsValid(Target) || !Hunter->IsAlive() || Hunter->GetEncounterPhase() != EPDBossEncounterPhase::Engaged)
	{ StopAttack(); ResetShotgunBurst(); return; }
	// 덫 투척 동작과 그 뒤 무기 자세 복귀 동안에는 공격하지 않는다. 투척 시작이 진행 중인 공격을 멈췄다.
	// 컨트롤러가 투척을 먼저 갱신하므로 투척이 끝난 같은 판단에서도 복귀 대기가 남아 바로 쏘지 않는다.
	if (Hunter->GetTrapComponent()->IsThrowingOrReturning()) return;
	auto* Control = Hunter->FindComponentByClass<UPDAIWeaponControlComponent>();
	if (AttackWeapon.IsValid() && AttackWeapon.Get() != Control->GetHeldWeapon()) StopAttack();
	if (Phase == EPDHunterAttackPhase::Recovery)
	{
		// 발사는 끝났다. 후딜과 재장전은 유지하면서 보이는 현재 표적을 계속 주시한다.
		// 가려진 표적의 실제 위치는 새로 읽지 않는다.
		if (bVisible)
		{
			AimPoint = PDAIAim::GetPoint(*Target, NAME_None);
			if (auto* AI = Cast<AAIController>(Hunter->GetController())) AI->SetFocalPoint(AimPoint);
		}
		// 빈 탄창의 재장전은 반격 기회인 후딜 동안 먼저 요청한다.
		auto* Magazine = Control->GetHeldMagazine();
		if (Magazine && Magazine->GetCurrentMagazineAmmo() == 0 && !Magazine->IsReloading() && ServerTime() >= NextReloadAttempt)
		{ Control->TryReload(); NextReloadAttempt = ServerTime() + .5f; }
		// 덫 반응 요청이 있으면 후딜을 기다리지 않고 덫 처리로 넘어간다. 재장전은 끝까지 기다린다.
		if ((IsInRecoveryDelay() && !GetNextTrapShot()) || (Magazine && Magazine->IsReloading())) return;
		SetPhase(EPDHunterAttackPhase::Idle);
	}
	if (UpdateTrapShot(*Target, bVisible, AttackRange)) return;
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
	// 샷건 교전이 끝난 뒤 정해진 시간 동안은 거리와 상관없이 스나이퍼를 쓴다.
	if (IsShotgunLockedOut()) bUseShotgun = false;
	if (bUseShotgun)
	{
		// 샷건 교전 한 번은 발 수·시간 한도까지다. 닿으면 놓고 이탈 신호를 낸다(같은 판단에 컨트롤러가 받는다).
		if (IsShotgunBurstOver()) { EndShotgunBurst(); return; }
		UpdateShotgun(*Target, bVisible);
		return;
	}
	// 거리로 스나이퍼에 돌아오면 다음 샷건 교전은 새로 센다.
	ResetShotgunBurst();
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
		SetPhase(EPDHunterAttackPhase::Tracking, SniperTrackSeconds);
	}
	else if (ServerTime() >= PhaseEndServerTime)
	{
		if (!bVisible) { StopAttack(); return; }
		// 전환 동작은 추적 시간에 포함한다. 꺼내기가 추적보다 길면 준비될 때까지 고정을 미룬다.
		if (!Hunter->GetHeldItemComponent()->IsReadyToUse(Control->GetHeldWeapon())) return;
		LockAim(SniperLockSeconds);
	}
}
