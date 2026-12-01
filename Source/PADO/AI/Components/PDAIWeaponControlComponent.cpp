#include "PDAIWeaponControlComponent.h"

#include "PADO/Character/PDCharacterBase.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Abilities/GameplayAbility.h"

namespace
{
	UPDHeldItemComponent* HeldItems(const UActorComponent& Component)
	{
		const APDCharacterBase* Character = Cast<APDCharacterBase>(Component.GetOwner());
		return Character ? Character->GetHeldItemComponent() : nullptr;
	}
}

APDWorldItemActor* UPDAIWeaponControlComponent::GetHeldWeapon() const
{
	const UPDHeldItemComponent* Items = HeldItems(*this);
	return Items ? Items->GetHeldItem() : nullptr;
}

UPDWeaponMagazineComponent* UPDAIWeaponControlComponent::GetHeldMagazine() const
{
	APDWorldItemActor* Weapon = GetHeldWeapon();
	return IsValid(Weapon) ? Weapon->GetMagazineComponent() : nullptr;
}

bool UPDAIWeaponControlComponent::PressTrigger()
{
	UPDHeldItemComponent* Items = HeldItems(*this);
	return GetOwner() && GetOwner()->HasAuthority() && Items && Items->PressHeldItemUse();
}

void UPDAIWeaponControlComponent::ReleaseTrigger()
{
	if (UPDHeldItemComponent* Items = HeldItems(*this)) Items->ReleaseHeldItemUse();
}

bool UPDAIWeaponControlComponent::TryReload()
{
	UPDHeldItemComponent* Items = HeldItems(*this);
	return GetOwner() && GetOwner()->HasAuthority() && Items && Items->TryReloadHeldItem();
}

bool UPDAIWeaponControlComponent::WatchReload(UPDWeaponMagazineComponent& Magazine)
{
	if (WatchedMagazine.Get() == &Magazine) return true;
	StopWatchingReload();
	if (!Magazine.IsReloading()) return false;
	WatchedMagazine = &Magazine;
	Magazine.OnReloadStateChanged.AddUniqueDynamic(this, &ThisClass::HandleReloadStateChanged);
	return true;
}

EPDAIWeaponReadiness UPDAIWeaponControlComponent::EnsureLoaded()
{
	if (!IsValid(GetHeldWeapon())) return EPDAIWeaponReadiness::NoWeapon;
	UPDWeaponMagazineComponent* Magazine = GetHeldMagazine();
	if (!Magazine) return EPDAIWeaponReadiness::Ready;
	if (WatchedMagazine.IsValid() && WatchedMagazine.Get() != Magazine) StopWatchingReload();
	if (Magazine->IsReloading())
	{
		WatchReload(*Magazine);
		return EPDAIWeaponReadiness::Reloading;
	}
	if (Magazine->GetCurrentMagazineAmmo() > 0) return EPDAIWeaponReadiness::Ready;
	if (!TryReload()) return EPDAIWeaponReadiness::ReloadRejected;
	if (Magazine->GetCurrentMagazineAmmo() > 0) return EPDAIWeaponReadiness::Ready;
	return Magazine->IsReloading() && WatchReload(*Magazine)
		? EPDAIWeaponReadiness::Reloading : EPDAIWeaponReadiness::ReloadRejected;
}

void UPDAIWeaponControlComponent::StopWatchingReload()
{
	if (UPDWeaponMagazineComponent* Magazine = WatchedMagazine.Get())
	{
		Magazine->OnReloadStateChanged.RemoveDynamic(this, &ThisClass::HandleReloadStateChanged);
	}
	WatchedMagazine.Reset();
}

void UPDAIWeaponControlComponent::HandleReloadStateChanged(const bool bIsReloading, const float ReloadEndServerTime)
{
	if (bIsReloading) return;
	UPDWeaponMagazineComponent* Magazine = WatchedMagazine.Get();
	StopWatchingReload();
	if (Magazine) OnReloadFinished.Broadcast(Magazine);
}

void UPDAIWeaponControlComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopWatchingReload();
	Super::EndPlay(EndPlayReason);
}

void UPDAIWeaponControlComponent::GrantAttackAbility(TSubclassOf<UGameplayAbility> AbilityClass)
{
	APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	UPDAbilitySystemComponent* ASC = Character ? Character->GetPDAbilitySystemComponent() : nullptr;
	if (Character && Character->HasAuthority() && ASC && AbilityClass && !ASC->FindAbilitySpecFromClass(AbilityClass))
	{
		ASC->GiveAbility(FGameplayAbilitySpec(AbilityClass, 1));
	}
}

bool UPDAIWeaponControlComponent::ActivateAttackAbility(TSubclassOf<UGameplayAbility> AbilityClass)
{
	APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	UPDAbilitySystemComponent* ASC = Character ? Character->GetPDAbilitySystemComponent() : nullptr;
	if (!Character || !Character->HasAuthority() || !ASC || !AbilityClass) return false;
	if (const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromClass(AbilityClass))
	{
		if (Spec->IsActive()) return true;
	}
	return ASC->TryActivateAbilityByClass(AbilityClass);
}

void UPDAIWeaponControlComponent::CancelAttackAbility(TSubclassOf<UGameplayAbility> AbilityClass)
{
	APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	UPDAbilitySystemComponent* ASC = Character ? Character->GetPDAbilitySystemComponent() : nullptr;
	if (!Character || !Character->HasAuthority() || !ASC || !AbilityClass) return;
	if (const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromClass(AbilityClass)) ASC->CancelAbilityHandle(Spec->Handle);
}
