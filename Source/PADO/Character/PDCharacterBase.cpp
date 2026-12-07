// Copyright Epic Games, Inc. All Rights Reserved.

#include "PDCharacterBase.h"

#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Component/PDKnockbackComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_FallDamage.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Character/PDResearchComponent.h"
#include "PADO/Core/Raid/PDRaidGameMode.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "PADO/Inventory/Loot/PDCorpseLootComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Component/PDEquipmentVisualComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "TPSCharacterMovementComponent.h"

APDCharacterBase::APDCharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 서브오브젝트 이름은 파생 Blueprint에 저장된 컴포넌트 값의 키다. 바꾸지 않는다.
	HeldItemComponent =
		CreateDefaultSubobject<UPDHeldItemComponent>(TEXT("HeldItem"));
	KnockbackComponent =
		CreateDefaultSubobject<UPDKnockbackComponent>(TEXT("Knockback"));
	InteractionComponent =
		CreateDefaultSubobject<UPDInteractionComponent>(TEXT("Interaction"));
	HealthComponent = CreateDefaultSubobject<UPDHealthComponent>(TEXT("Health"));
	CorpseLootComponent = CreateDefaultSubobject<UPDCorpseLootComponent>(TEXT("CorpseLoot"));
	EquipmentVisualComponent = CreateDefaultSubobject<UPDEquipmentVisualComponent>(TEXT("EquipmentVisual"));
}

UAbilitySystemComponent* APDCharacterBase::GetAbilitySystemComponent() const
{
	return AbilitySystem.Get();
}

bool APDCharacterBase::IsHeadHit(const AActor* Target, const FHitResult& Hit)
{
	const APDCharacterBase* Character = Cast<APDCharacterBase>(Target);
	return Character && !Hit.BoneName.IsNone() && Character->HeadHitBones.Contains(Hit.BoneName);
}

UPDAbilitySystemComponent* APDCharacterBase::GetPDAbilitySystemComponent() const
{
	return AbilitySystem.Get();
}

void APDCharacterBase::Landed(const FHitResult& Hit)
{
	// CMC가 착지 후 수직 속도를 지우기 전이다. Blueprint 착지 이벤트도 속도를 바꿀 수 있다.
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float LandingSpeed = Movement
		? static_cast<float>(FVector::DotProduct(Movement->Velocity, Movement->GetGravityDirection()))
		: 0.0f;

	Super::Landed(Hit);
	ApplyFallDamage(LandingSpeed);
}

void APDCharacterBase::ApplyFallDamage(float LandingSpeed)
{
	UPDAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
	if (!HasAuthority() || !bEnableFallDamage || !IsAlive() || !CurrentAbilitySystem ||
		!FMath::IsFinite(LandingSpeed) || !FMath::IsFinite(SafeLandingSpeed) ||
		!FMath::IsFinite(MaxDamageLandingSpeed))
	{
		return;
	}

	const float SafeSpeed = FMath::Max(0.0f, SafeLandingSpeed);
	if (LandingSpeed <= SafeSpeed)
	{
		return;
	}

	const UPDHealthAttributeSet* HealthSet = CurrentAbilitySystem->GetSet<UPDHealthAttributeSet>();
	if (!HealthSet)
	{
		return;
	}

	// 최대 피해 속도가 안전 속도 이하로 잘못 설정되면 안전 구간을 넘는 순간 최대 피해다.
	const float DamageFraction = MaxDamageLandingSpeed > SafeSpeed
		? FMath::Clamp((LandingSpeed - SafeSpeed) / (MaxDamageLandingSpeed - SafeSpeed), 0.0f, 1.0f)
		: 1.0f;
	FGameplayEffectContextHandle Context = CurrentAbilitySystem->MakeEffectContext();
	Context.AddInstigator(CurrentAbilitySystem->GetOwnerActor(), this);
	const FGameplayEffectSpecHandle Spec = CurrentAbilitySystem->MakeOutgoingSpec(
		UPDGE_FallDamage::StaticClass(), 1.0f, Context);
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, HealthSet->GetMaxHealth() * DamageFraction);
		CurrentAbilitySystem->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}
}

bool APDCharacterBase::IsAlive() const
{
	return !HealthComponent || HealthComponent->IsAlive();
}

bool APDCharacterBase::IsDead() const
{
	return HealthComponent && HealthComponent->IsDead();
}

void APDCharacterBase::InterruptHandActions()
{
	// 취소가 먼저다. 방아쇠를 먼저 놓으면 놓는 순간 실행하는 Action(충전 투척)이
	// 그대로 실행된다. 취소된 Action에 도착한 Release는 아무 일도 하지 않는다.
	if (UPDAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get())
	{
		const FGameplayTagContainer ActionTags(TAG_PD_Ability_Action);
		CurrentAbilitySystem->CancelAbilities(&ActionTags);
	}

	if (HeldItemComponent)
	{
		HeldItemComponent->ReleaseHeldItemUse();
		if (HasAuthority())
		{
			HeldItemComponent->CancelHeldItemReload();
		}
	}
}

bool APDCharacterBase::CancelTimedActions()
{
	if (!HasAuthority())
	{
		return false;
	}

	bool bCancelled = false;
	if (UPDAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get())
	{
		bCancelled = CurrentAbilitySystem->IsTimedActionActive();
		const FGameplayTagContainer TimedActionTags(TAG_PD_Ability_Action_Timed);
		CurrentAbilitySystem->CancelAbilities(&TimedActionTags);
	}

	// 재장전은 Ability가 아니라 손 무기의 상태다.
	if (HeldItemComponent && HeldItemComponent->CancelHeldItemReload())
	{
		bCancelled = true;
	}
	return bCancelled;
}

bool APDCharacterBase::CancelTimedActionAbilities()
{
	UPDAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
	if (!HasAuthority() || !CurrentAbilitySystem || !CurrentAbilitySystem->IsTimedActionActive())
	{
		return false;
	}
	const FGameplayTagContainer TimedActionTags(TAG_PD_Ability_Action_Timed);
	CurrentAbilitySystem->CancelAbilities(&TimedActionTags);
	return true;
}

void APDCharacterBase::ReleaseBelongingsOnDeath()
{
	if (!HasAuthority())
	{
		return;
	}

	// 몸은 시체가 된다. 조종하던 플레이어의 소지품은 손의 무기까지 시체에 남는다.
	if (CorpseLootComponent && CorpseLootComponent->ServerBecomeCorpse())
	{
		// 입던 장비는 시체에 남아 있는 동안 보인다. 옮기면서 비는 장착칸을 따라 벗지 않게 먼저 붙잡는다.
		if (EquipmentVisualComponent)
		{
			EquipmentVisualComponent->ServerFollowCorpse(*CorpseLootComponent);
		}
		UPDInventoryComponent* Inventory = CorpseLootComponent->KeepsBelongings() ? UPDInventoryComponent::FindForPawn(this) : nullptr;
		if (Inventory)
		{
			if (APDRaidGameMode* Raid = GetWorld()->GetAuthGameMode<APDRaidGameMode>())
			{
				Raid->RememberInventoryBeforeCorpseLoot(*Inventory);
			}
			Inventory->ServerMoveAllIntoContainer(*CorpseLootComponent);
			// AI 프리셋이 정한 대로 적 전용 무기를 플레이어용으로 바꾸거나 빼고, 보상 물품을 더한다.
			if (const auto* AIEquipment = FindComponentByClass<UPDAIEquipmentComponent>())
			{
				AIEquipment->ApplyCorpseLoot(*CorpseLootComponent);
			}
		}
		// 시체에 다 담지 못해 인벤토리에 남은 장비는 시체에서 보이지 않는다.
		if (EquipmentVisualComponent)
		{
			EquipmentVisualComponent->ServerSyncWithCorpse();
		}
	}

	// 인벤토리에 없는 물건(인벤토리 없는 몸이 주운 무기 등)은 손 자리에서 떨어뜨린다.
	APDWorldItemActor* Item = HeldItemComponent ? HeldItemComponent->GetHeldItem() : nullptr;
	if (!Item)
	{
		return;
	}

	// 뒤질 수 없는 시체(튜토리얼 적 등)나 소지품을 남기지 않는 시체는 손의 물건도 주울 수 있게 남기지 않는다.
	if (CorpseLootComponent && (!CorpseLootComponent->IsLootable() || !CorpseLootComponent->KeepsBelongings()))
	{
		HeldItemComponent->DestroyHeldItem();
		return;
	}

	// 퀵슬롯 아이템은 인벤토리에 그대로 있다. 손의 액터는 보여 주기용이라 떨어뜨리지 않고 없앤다.
	if (Item->IsQuickslotItem())
	{
		HeldItemComponent->DestroyHeldItem();
	}
	else
	{
		HeldItemComponent->DropHeldItem(Item->GetActorTransform());
	}
}

void APDCharacterBase::InitializeAbilitySystem(
	UPDAbilitySystemComponent* InAbilitySystem,
	AActor* InOwnerActor)
{
	if (!InAbilitySystem || !InOwnerActor)
	{
		return;
	}

	if (AbilitySystem.Get() != InAbilitySystem)
	{
		UninitializeAbilitySystem();
		AbilitySystem = InAbilitySystem;
	}

	// 같은 PlayerState로 새 몸이 먼저 도착하면 이전 몸이 아직 아바타일 수 있다.
	// 클라이언트에서는 이전 몸의 파괴가 복제로 늦게 온다. 이전 몸의 연결부터 푼다.
	APDCharacterBase* PreviousAvatar =
		Cast<APDCharacterBase>(InAbilitySystem->GetAvatarActor());
	if (PreviousAvatar && PreviousAvatar != this)
	{
		PreviousAvatar->UninitializeAbilitySystem();
	}

	InAbilitySystem->InitAbilityActorInfo(InOwnerActor, this);
	if (HasAuthority())
	{
		if (UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(this))
		{
			Inventory->RefreshEquipmentEffects(true);
			// 새 몸(스폰·리스폰·맵 이동)에도 지금 입은 장비를 입힌다.
			Inventory->RefreshEquipmentVisuals();
		}
		// 장비 효과와 같이 연구 효과도 준비된 ASC에 건다.
		if (const APDPlayerState* Player = Cast<APDPlayerState>(InOwnerActor))
		{
			Player->GetResearchComponent()->RefreshEffects();
		}
	}
	if (HealthComponent)
	{
		HealthComponent->InitializeWithAbilitySystem(InAbilitySystem);
	}

	// 이 함수는 초기화 경계마다 불린다. 같은 ASC에 두 번 등록하지 않는다.
	if (!MoveSpeedChangedHandle.IsValid())
	{
		MoveSpeedChangedHandle = InAbilitySystem
			->GetGameplayAttributeValueChangeDelegate(
				UPDMovementAttributeSet::GetMoveSpeedAttribute())
			.AddUObject(this, &APDCharacterBase::HandleMoveSpeedChanged);
	}
	if (!UnaimedSpeedScaleChangedHandle.IsValid())
	{
		UnaimedSpeedScaleChangedHandle = InAbilitySystem
			->GetGameplayAttributeValueChangeDelegate(
				UPDMovementAttributeSet::GetUnaimedMoveSpeedScaleAttribute())
			.AddUObject(this, &APDCharacterBase::HandleUnaimedSpeedScaleChanged);
	}

	PushMoveSpeedToMovement();
}

void APDCharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 컴포넌트 정리가 먼저다. 들고 있던 아이템은 Held Item Component가 내려놓으며
	// 부여했던 Ability를 회수한다. 그 뒤에 아바타 연결을 푼다.
	Super::EndPlay(EndPlayReason);
	UninitializeAbilitySystem();
}

void APDCharacterBase::UninitializeAbilitySystem()
{
	if (HealthComponent)
	{
		HealthComponent->UninitializeFromAbilitySystem();
	}

	UPDAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
	AbilitySystem.Reset();
	if (!CurrentAbilitySystem)
	{
		MoveSpeedChangedHandle.Reset();
		UnaimedSpeedScaleChangedHandle.Reset();
		return;
	}

	if (MoveSpeedChangedHandle.IsValid())
	{
		CurrentAbilitySystem
			->GetGameplayAttributeValueChangeDelegate(
				UPDMovementAttributeSet::GetMoveSpeedAttribute())
			.Remove(MoveSpeedChangedHandle);
		MoveSpeedChangedHandle.Reset();
	}
	if (UnaimedSpeedScaleChangedHandle.IsValid())
	{
		CurrentAbilitySystem
			->GetGameplayAttributeValueChangeDelegate(
				UPDMovementAttributeSet::GetUnaimedMoveSpeedScaleAttribute())
			.Remove(UnaimedSpeedScaleChangedHandle);
		UnaimedSpeedScaleChangedHandle.Reset();
	}

	if (CurrentAbilitySystem->GetAvatarActor() != this)
	{
		return;
	}

	// 몸 없이 이어 갈 실행은 없다. Spec은 남기고 활성 실행만 끝낸다.
	// 사망 시 무엇을 남길지는 피해 시스템에서 "누가 부여했나"로 따로 정한다.
	CurrentAbilitySystem->CancelAllAbilities();
	if (CurrentAbilitySystem->GetOwnerActor())
	{
		CurrentAbilitySystem->SetAvatarActor(nullptr);
	}
	else
	{
		CurrentAbilitySystem->ClearActorInfo();
	}
}

void APDCharacterBase::PushMoveSpeedToMovement()
{
	const UPDAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
	if (!CurrentAbilitySystem)
	{
		return;
	}

	// Attribute Set이 없는 ASC는 0을 돌려준다. 그대로 넣으면 움직일 수 없으므로
	// 이 경우에는 무브먼트의 기본 속도를 둔다.
	bool bFound = false;
	const float MoveSpeed = CurrentAbilitySystem->GetGameplayAttributeValue(
		UPDMovementAttributeSet::GetMoveSpeedAttribute(),
		bFound);
	if (bFound)
	{
		ApplyMoveSpeedToMovement(MoveSpeed);
	}

	const float UnaimedScale = CurrentAbilitySystem->GetGameplayAttributeValue(
		UPDMovementAttributeSet::GetUnaimedMoveSpeedScaleAttribute(),
		bFound);
	if (bFound)
	{
		ApplyUnaimedSpeedScaleToMovement(UnaimedScale);
	}
}

void APDCharacterBase::HandleMoveSpeedChanged(
	const FOnAttributeChangeData& ChangeData)
{
	ApplyMoveSpeedToMovement(ChangeData.NewValue);
}

void APDCharacterBase::HandleUnaimedSpeedScaleChanged(
	const FOnAttributeChangeData& ChangeData)
{
	ApplyUnaimedSpeedScaleToMovement(ChangeData.NewValue);
}

void APDCharacterBase::ApplyUnaimedSpeedScaleToMovement(float Scale)
{
	// 조준 중인지는 무브먼트가 이동 예측과 함께 판단하므로 배율만 넘긴다.
	if (UTPSCharacterMovementComponent* Movement =
		Cast<UTPSCharacterMovementComponent>(GetCharacterMovement()))
	{
		Movement->SetUnaimedSpeedScale(Scale);
	}
}

void APDCharacterBase::ApplyMoveSpeedToMovement(float MoveSpeed)
{
	const float Scale = FMath::Max(UE_SMALL_NUMBER, MoveSpeed / UPDMovementAttributeSet::DefaultMoveSpeed);
	// 걷기·질주·조준 속도는 무브먼트가 정한다. Attribute는 그 위에 곱하는 외부 효과다.
	if (UTPSCharacterMovementComponent* Movement =
		Cast<UTPSCharacterMovementComponent>(GetCharacterMovement()))
	{
		Movement->SetExternalSpeedScale(Scale);
	}
	else if (UCharacterMovementComponent* AIMovement = GetCharacterMovement())
	{
		// AI는 기본 CMC를 사용한다. 기존 속도에 이전 배율을 빼고 새 배율을 적용해 갱신 중 누적을 막는다.
		const float Ratio = Scale / AppliedMoveSpeedScale;
		AIMovement->MaxWalkSpeed *= Ratio;
		AIMovement->MaxWalkSpeedCrouched *= Ratio;
		AIMovement->MaxSwimSpeed *= Ratio;
		AIMovement->MaxFlySpeed *= Ratio;
	}
	AppliedMoveSpeedScale = Scale;
}
