#include "PDAICharacterBase.h"

#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Core/Raid/PDRaidGameState.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "GameFramework/PlayerState.h"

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
	if (HasAuthority() && HealthAttributes)
	{
		CreditDamagedHandle = HealthAttributes->OnDamaged.AddUObject(this, &ThisClass::HandleCreditDamage);
	}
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
		// 인원 미달로 빠지는 적은 죽은 게 아니다. 손의 무기가 EndPlay에서 바닥에 남지 않게 먼저 없앤다.
		if (UPDHeldItemComponent* Hand = GetHeldItemComponent())
		{
			Hand->DestroyHeldItem();
		}
		Destroy();
		return;
	}
	bRaidPlacementResolved = true;
	SpawnDefaultController();
}

void APDAICharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HealthAttributes)
	{
		HealthAttributes->OnDamaged.Remove(CreditDamagedHandle);
	}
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

APlayerState* APDAICharacterBase::ResolveInstigatingPlayer(AActor* DamageInstigator, AActor* DamageCauser)
{
	if (APlayerState* Player = Cast<APlayerState>(DamageInstigator)) return Player;
	const APawn* Pawn = Cast<APawn>(DamageInstigator);
	if (!Pawn) Pawn = Cast<APawn>(DamageCauser ? DamageCauser->GetOwner() : nullptr);
	return Pawn ? Pawn->GetPlayerState() : nullptr;
}

void APDAICharacterBase::HandleCreditDamage(const FPDDamageEvent& Event)
{
	RecordPlayerDamage(Event.Instigator, Event.EffectCauser,
		FMath::Min(Event.Damage, FMath::Max(0.0f, Event.OldHealth - Event.NewHealth)));
}

void APDAICharacterBase::RecordPlayerDamage(AActor* DamageInstigator, AActor* DamageCauser, const float AppliedDamage)
{
	if (!HasAuthority() || AppliedDamage <= 0.0f) return;
	APlayerState* Player = ResolveInstigatingPlayer(DamageInstigator, DamageCauser);
	if (!IsValid(Player)) return;
	PlayerDamage.FindOrAdd(Player) += AppliedDamage;
	LastPlayerAttacker = Player;
}

void APDAICharacterBase::GetPlayerDamageContributors(TArray<APlayerState*>& OutPlayers) const
{
	OutPlayers.Reset();
	for (const TPair<TWeakObjectPtr<APlayerState>, float>& Entry : PlayerDamage)
	{
		if (IsValid(Entry.Key.Get()) && Entry.Value > 0.0f) OutPlayers.Add(Entry.Key.Get());
	}
}
