#include "PDBossCharacterBase.h"

#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Ending/PDEndingSettings.h"
#include "NPC/Service/PDServiceComponent.h"

APDBossCharacterBase::APDBossCharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void APDBossCharacterBase::BeginPlay()
{
	Super::BeginPlay();
	if (UPDHealthComponent* Health = GetHealthComponent())
	{
		Health->OnLifeStateChanged.AddDynamic(this, &ThisClass::HandleLifeStateChanged);
	}
	if (HasAuthority())
	{
		if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
			{
				DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
			}
		}
	}
}

void APDBossCharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			HealthSet->OnDamaged.Remove(DamagedHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void APDBossCharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDBossCharacterBase, EncounterPhase);
	DOREPLIFETIME(APDBossCharacterBase, StartingPlayerCount);
}

bool APDBossCharacterBase::InitializeForRaid(const int32 InStartingPlayerCount)
{
	if (!HasAuthority() || bRaidInitialized || !IsAlive() || InStartingPlayerCount < 1 ||
		!MaxHealthByStartingPlayerCount.IsValidIndex(InStartingPlayerCount - 1)) return false;

	UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent();
	if (!ASC || !ASC->GetSet<UPDHealthAttributeSet>()) return false;
	const float MaxHealth = MaxHealthByStartingPlayerCount[InStartingPlayerCount - 1];
	if (MaxHealth <= 0.0f) return false;

	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealth);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), MaxHealth);
	if (ASC->GetSet<UPDCombatAttributeSet>())
	{
		ASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), FMath::Max(0, HeadArmorGrade));
		ASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), FMath::Max(0, BodyArmorGrade));
	}
	StartingPlayerCount = InStartingPlayerCount;
	bRaidInitialized = true;
	return true;
}

float APDBossCharacterBase::GetDamageContribution(const APlayerState* Contributor) const
{
	if (!HasAuthority() || !IsValid(Contributor)) return 0.0f;
	const float* Contribution = DamageContributions.Find(TWeakObjectPtr<APlayerState>(const_cast<APlayerState*>(Contributor)));
	return Contribution ? *Contribution : 0.0f;
}

void APDBossCharacterBase::GetDamageContributors(TArray<APlayerState*>& OutPlayers) const
{
	OutPlayers.Reset();
	if (!HasAuthority()) return;
	for (const TPair<TWeakObjectPtr<APlayerState>, float>& Entry : DamageContributions)
	{
		if (IsValid(Entry.Key.Get()) && Entry.Value > 0.0f) OutPlayers.Add(Entry.Key.Get());
	}
}

bool APDBossCharacterBase::SetEncounterPhase(const EPDBossEncounterPhase NewPhase)
{
	if (!HasAuthority() || !bRaidInitialized || bDeathProcessed ||
		EncounterPhase == EPDBossEncounterPhase::RaidEnded ||
		NewPhase == EPDBossEncounterPhase::Dead || NewPhase == EPDBossEncounterPhase::RaidEnded) return false;
	if (EncounterPhase == NewPhase) return true;
	const EPDBossEncounterPhase PreviousPhase = EncounterPhase;
	EncounterPhase = NewPhase;
	NotifyPhaseChanged(PreviousPhase);
	return true;
}

bool APDBossCharacterBase::ResetEncounterAtHome()
{
	if (!HasAuthority() || !bRaidInitialized || bDeathProcessed || !IsAlive() ||
		EncounterPhase != EPDBossEncounterPhase::Returning) return false;
	UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent();
	const UPDHealthAttributeSet* HealthSet = ASC ? ASC->GetSet<UPDHealthAttributeSet>() : nullptr;
	if (!ASC || !HealthSet) return false;
	StopBossActions();
	if (bRestoreHealthOnReturn)
	{
		ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), HealthSet->GetMaxHealth());
	}
	DamageContributions.Reset();
	return SetEncounterPhase(EPDBossEncounterPhase::Dormant);
}

void APDBossCharacterBase::EndBossRaid()
{
	if (!HasAuthority() || EncounterPhase == EPDBossEncounterPhase::RaidEnded) return;
	StopBossActions();
	const EPDBossEncounterPhase PreviousPhase = EncounterPhase;
	EncounterPhase = EPDBossEncounterPhase::RaidEnded;
	NotifyPhaseChanged(PreviousPhase);
}

void APDBossCharacterBase::HandleDamaged(const FPDDamageEvent& Event)
{
	if (!HasAuthority() || !bRaidInitialized || bDeathProcessed ||
		EncounterPhase == EPDBossEncounterPhase::RaidEnded) return;
	APlayerState* Contributor = Cast<APlayerState>(Event.Instigator);
	if (!Contributor)
	{
		const APawn* Pawn = Cast<APawn>(Event.Instigator);
		if (!Pawn) Pawn = Cast<APawn>(Event.EffectCauser ? Event.EffectCauser->GetOwner() : nullptr);
		Contributor = Pawn ? Pawn->GetPlayerState() : nullptr;
	}
	if (!Contributor) return;
	const float AppliedDamage = FMath::Min(Event.Damage, FMath::Max(0.0f, Event.OldHealth - Event.NewHealth));
	if (AppliedDamage > 0.0f)
	{
		DamageContributions.FindOrAdd(Contributor) += AppliedDamage;
	}
}

bool APDBossCharacterBase::ShouldSkipDeathPresentation() const
{
	if (!bEndsRaidOnDeath || !GetDefault<UPDEndingSettings>()->bPlayEndingOnFinalBossClear) return false;
	const UWorld* World = GetWorld();
	if (!World) return false;
	if (HasAuthority())
	{
		const APDRaidGameMode* Mode = World->GetAuthGameMode<APDRaidGameMode>();
		return Mode && Mode->WillPlayRaidEndingForBoss(this);
	}
	const APDRaidGameState* Raid = World->GetGameState<APDRaidGameState>();
	return Raid && !Raid->IsRaidClosing();
}

void APDBossCharacterBase::HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState)
{
	if (!HasAuthority() || NewState != EPDLifeState::Dead || bDeathProcessed) return;
	/** 체력 0이 된 같은 프레임에 엔딩 화면을 시작한다. 퀘스트 처치 기록·탈출 확정은 아래 다음 Tick 흐름이 그대로 한다. */
	if (bEndsRaidOnDeath)
	{
		if (APDRaidGameMode* Mode = GetWorld()->GetAuthGameMode<APDRaidGameMode>())
		{
			Mode->HandleRaidBossLethal(this);
		}
	}
	// HealthComponent가 OnDamaged를 먼저 구독한다. 같은 피해의 참여 기록까지 받은 뒤 처치를 알린다.
	GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::FinalizeDeath);
}

void APDBossCharacterBase::FinalizeDeath()
{
	if (!HasAuthority() || bDeathProcessed || !IsDead()) return;
	bDeathProcessed = true;
	StopBossActions();
	const EPDBossEncounterPhase PreviousPhase = EncounterPhase;
	EncounterPhase = EPDBossEncounterPhase::Dead;
	NotifyPhaseChanged(PreviousPhase);
	OnBossDied.Broadcast(this);

	const auto* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	FGuid RaidId;
	int32 StartingPlayers = 0;
	if (!Raid || Raid->IsRaidClosing() || !Raid->TryGetRaidStartInfo(RaidId, StartingPlayers)) return;

	const FGuid EventId = FGuid::NewGuid();
	for (const FPDRaidParticipant& Participant : Raid->GetRaidParticipants())
	{
		if (Participant.bLeaving || !IsValid(Participant.PlayerState)
			|| (Participant.State != EPDRaidParticipantState::Active && Participant.State != EPDRaidParticipantState::Extracting)) continue;
		if (auto* Service = UPDServiceComponent::Find(Participant.PlayerState))
		{
			Service->RecordQuestKill(*this, RaidId, EventId);
		}
	}
}

void APDBossCharacterBase::OnRep_EncounterPhase(const EPDBossEncounterPhase PreviousPhase)
{
	NotifyPhaseChanged(PreviousPhase);
}

void APDBossCharacterBase::NotifyPhaseChanged(const EPDBossEncounterPhase PreviousPhase)
{
	BP_EncounterPhaseChanged(PreviousPhase, EncounterPhase);
}
