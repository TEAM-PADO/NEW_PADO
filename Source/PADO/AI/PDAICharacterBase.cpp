#include "PDAICharacterBase.h"

#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Core/Raid/PDRaidGameState.h"

APDAICharacterBase::APDAICharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bReplicates = true;
	OwnedAbilitySystem = CreateDefaultSubobject<UPDAbilitySystemComponent>(TEXT("AbilitySystem"));
	OwnedAbilitySystem->SetIsReplicated(true);
	OwnedAbilitySystem->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
	HealthAttributes = CreateDefaultSubobject<UPDHealthAttributeSet>(TEXT("HealthAttributes"));
	MovementAttributes = CreateDefaultSubobject<UPDMovementAttributeSet>(TEXT("MovementAttributes"));
	CombatAttributes = CreateDefaultSubobject<UPDCombatAttributeSet>(TEXT("CombatAttributes"));
	Inventory = CreateDefaultSubobject<UPDInventoryComponent>(TEXT("Inventory"));
}

UAbilitySystemComponent* APDAICharacterBase::GetAbilitySystemComponent() const
{
	// 공통 초기화 참조와 분리한다. ASC의 ActorInfo·체력·이동 초기화는 기존 생명 주기를 따른다.
	return OwnedAbilitySystem;
}

void APDAICharacterBase::BeginPlay()
{
	Super::BeginPlay();
	InitializeOwnedAbilitySystem();
	if (HasAuthority() && MinimumStartingPlayers > 0)
	{
		if (APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>())
		{
			FGuid RaidId;
			int32 StartingPlayers = 0;
			if (Raid->TryGetRaidStartInfo(RaidId, StartingPlayers))
			{
				ResolveRaidPlacement(RaidId, StartingPlayers);
			}
			else
			{
				Raid->OnRaidStarted().AddUObject(this, &ThisClass::ResolveRaidPlacement);
			}
		}
		else
		{
			// Standalone AI preview worlds have no raid start event.
			bRaidPlacementResolved = true;
			SpawnDefaultController();
		}
	}
}

void APDAICharacterBase::SpawnDefaultController()
{
	// APawn normally possesses placed enemies during PostInitializeComponents, before the raid gates.
	if (MinimumStartingPlayers <= 0 || bRaidPlacementResolved)
	{
		Super::SpawnDefaultController();
	}
}

void APDAICharacterBase::ResolveRaidPlacement(const FGuid& RaidId, int32 StartingPlayers)
{
	if (StartingPlayers < MinimumStartingPlayers)
	{
		Destroy();
		return;
	}
	bRaidPlacementResolved = true;
	SpawnDefaultController();
}

void APDAICharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (MinimumStartingPlayers > 0 && HasAuthority())
	{
		if (APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>())
		{
			Raid->OnRaidStarted().RemoveAll(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void APDAICharacterBase::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	InitializeOwnedAbilitySystem();
}

void APDAICharacterBase::InitializeOwnedAbilitySystem()
{
	InitializeAbilitySystem(OwnedAbilitySystem, this);
}
