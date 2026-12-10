// Copyright Epic Games, Inc. All Rights Reserved.

#include "PDPlayerState.h"

#include "Character/PDClothingMaterialComponent.h"
#include "Net/UnrealNetwork.h"
#include "TPSCharacterBase.h"
#include "GameplayEffect.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/Character/PDResearchComponent.h"

namespace PDPlayerStateDefaults
{
	/**
	 * PlayerState 기본값은 초당 1회다. ASC의 Attribute와 Gameplay Effect가
	 * 여기로 복제되므로 그대로 두면 최대 1초 늦게 도착한다. Lyra와 같은 값이다.
	 */
	constexpr float NetUpdateFrequency = 100.0f;
}

APDPlayerState::APDPlayerState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetNetUpdateFrequency(PDPlayerStateDefaults::NetUpdateFrequency);

	AbilitySystemComponent =
		CreateDefaultSubobject<UPDAbilitySystemComponent>(TEXT("AbilitySystem"));
	AbilitySystemComponent->SetIsReplicated(true);
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);

	MovementAttributes =
		CreateDefaultSubobject<UPDMovementAttributeSet>(TEXT("MovementAttributes"));
	HealthAttributes =
		CreateDefaultSubobject<UPDHealthAttributeSet>(TEXT("HealthAttributes"));

	Inventory = CreateDefaultSubobject<UPDInventoryComponent>(TEXT("Inventory"));
	CombatAttributes = CreateDefaultSubobject<UPDCombatAttributeSet>(TEXT("CombatAttributes"));
	Research = CreateDefaultSubobject<UPDResearchComponent>(TEXT("Research"));
}

UAbilitySystemComponent* APDPlayerState::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

void APDPlayerState::SetOwner(AActor* NewOwner)
{
	Super::SetOwner(NewOwner);
	if (Research)
	{
		Research->RefreshServiceBinding();
	}
}

void APDPlayerState::SeamlessTravelTo(APlayerState* NewPlayerState)
{
	Super::SeamlessTravelTo(NewPlayerState);
	if (APDPlayerState* Player = Cast<APDPlayerState>(NewPlayerState))
	{
		Player->RaidReturnWeaponId = RaidReturnWeaponId;
		Player->SetClothingSelection(ClothingSelection);
	}
}

void APDPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDPlayerState, ClothingSelection);
}

void APDPlayerState::SetClothingSelection(const FPDClothingSelection& Selection)
{
	if (!HasAuthority() || ClothingSelection == Selection) return;
	ClothingSelection = Selection;
	OnRep_ClothingSelection();
	ForceNetUpdate();
}

void APDPlayerState::OnRep_ClothingSelection()
{
	if (auto* Character = Cast<ATPSCharacterBase>(GetPawn()))
	{
		Character->GetClothingMaterialComponent()->ApplySelection(ClothingSelection);
	}
}

void APDPlayerState::RememberRaidReturnWeapon()
{
	RaidReturnWeaponId.Invalidate();
	FPDItemInstance Weapon;
	if (Inventory->GetEquippedItem(Inventory->GetSelectedEquipmentSlot(), Weapon))
	{
		RaidReturnWeaponId = Weapon.InstanceId;
		return;
	}
	for (int32 Slot = 0; Slot < UPDInventoryComponent::WeaponSlotCount; ++Slot)
	{
		if (Inventory->GetEquippedItem(Slot, Weapon))
		{
			RaidReturnWeaponId = Weapon.InstanceId;
			return;
		}
	}
}

void APDPlayerState::RestoreRaidReturnWeapon()
{
	if (!RaidReturnWeaponId.IsValid()) return;
	int32 Slot = INDEX_NONE;
	Inventory->GetEquipment().FindByInstanceId(RaidReturnWeaponId, &Slot);
	RaidReturnWeaponId.Invalidate();
	if (UPDInventoryComponent::IsWeaponSlot(Slot)) Inventory->ServerSelectEquipmentSlot(Slot);
}

void APDPlayerState::ResetForRespawn()
{
	if (!HasAuthority() || !AbilitySystemComponent)
	{
		return;
	}

	// 지난 몸에 걸려 있던 효과를 모두 지운다. 조건이 빈 Query는 모든 효과와 맞는다.
	// 죽어도 남아야 하는 플레이어 효과가 생기면 여기서 제외 규칙을 둔다.
	AbilitySystemComponent->RemoveActiveEffects(FGameplayEffectQuery());
	Inventory->RefreshEquipmentEffects(true);
	Research->RefreshEffects();
	FillHealthToMax();
}

void APDPlayerState::FillHealthToMax()
{
	if (!HasAuthority() || !AbilitySystemComponent || !HealthAttributes)
	{
		return;
	}
	AbilitySystemComponent->SetNumericAttributeBase(
		UPDHealthAttributeSet::GetHealthAttribute(),
		HealthAttributes->GetMaxHealth());
}
