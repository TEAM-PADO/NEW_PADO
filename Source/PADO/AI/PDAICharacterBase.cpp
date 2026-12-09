#include "PDAICharacterBase.h"

#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Core/Raid/PDRaidGameState.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "GameFramework/PlayerState.h"
#include "AIController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "PADO/AI/Zombie/PDZombieController.h"
#include "PADO/AI/GunAI/PDGunAIController.h"
#include "PADO/AI/Boss/Octo/PDOctoAIController.h"
#include "PADO/AI/Boss/BigOne/PDBigOneAIController.h"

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
	if (HasAuthority())
	{
		GetWorldTimerManager().SetTimer(EngagedPlayersTimer, this, &ThisClass::RefreshEngagedPlayers, .25f, true, FMath::FRandRange(0.f, .25f));
	}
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

void APDAICharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDAICharacterBase, EngagedPlayers);
}

void APDAICharacterBase::GatherEngagedPlayers(TArray<AActor*>& OutPlayers) const
{
	const AController* Brain = GetController();
	if (!Brain) return;
	if (const auto* Memory = Brain->FindComponentByClass<UPDAIThreatMemoryComponent>())
	{
		// 아직 인지가 차는 중(Suspected)인 대상은 빼고, 확정했거나 알고 쫓는 대상만 싸우는 중으로 본다.
		for (const FPDAIThreatRecord& Record : Memory->GetRecords())
			if (Record.State != EPDAIThreatState::Suspected) OutPlayers.Add(Record.Actor.Get());
	}
	if (const auto* Zombie = Cast<APDZombieController>(Brain)) OutPlayers.Add(Zombie->GetTarget());
	else if (const auto* Gun = Cast<APDGunAIController>(Brain)) OutPlayers.Add(Gun->GetCurrentTarget());
	else if (const auto* Octo = Cast<APDOctoAIController>(Brain)) OutPlayers.Add(Octo->GetCurrentTarget());
	else if (const auto* BigOne = Cast<APDBigOneAIController>(Brain)) OutPlayers.Add(BigOne->GetTarget());
	if (const auto* AI = Cast<AAIController>(Brain)) OutPlayers.Add(AI->GetFocusActor());
}

void APDAICharacterBase::RefreshEngagedPlayers()
{
	if (!IsAlive())
	{
		if (!EngagedPlayers.IsEmpty()) EngagedPlayers.Reset();
		return;
	}
	TArray<AActor*> Found;
	GatherEngagedPlayers(Found);
	TArray<TObjectPtr<AActor>> Players;
	for (AActor* Actor : Found)
	{
		// 플레이어 폰만 남긴다. 다른 적·미끼·소리 위치 같은 대상은 표식 색과 상관없다.
		const auto* Pawn = Cast<APawn>(Actor);
		if (Pawn && Pawn->GetPlayerState() && !Pawn->GetPlayerState()->IsABot() && !Players.Contains(Pawn)) Players.Add(Actor);
	}
	if (Players != EngagedPlayers) EngagedPlayers = MoveTemp(Players);
}

void APDAICharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(EngagedPlayersTimer);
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
