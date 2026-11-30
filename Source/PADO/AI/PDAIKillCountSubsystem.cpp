#include "AI/PDAIKillCountSubsystem.h"

#include "AI/PDAICharacterBase.h"
#include "AI/Boss/PDBossCharacterBase.h"
#include "Core/Raid/PDRaidGameState.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Character/Struct/PDLifeStateChangedMessage.h"
#include "Character/Tag/PDCharacterGameplayTags.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"

void UPDAIKillCountSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	if (!World.IsGameWorld() || World.GetNetMode() == NM_Client ||
		!UGameplayMessageSubsystem::HasInstance(this)) return;
	LifeStateHandle = UGameplayMessageSubsystem::Get(this).RegisterListener<FPDLifeStateChangedMessage>(
		TAG_PD_Message_Character_LifeStateChanged, this, &ThisClass::HandleLifeStateChanged);
}

void UPDAIKillCountSubsystem::Deinitialize()
{
	LifeStateHandle.Unregister();
	Super::Deinitialize();
}

int32 UPDAIKillCountSubsystem::GetKillCount(APlayerState* Player) const
{
	return KillCounts.FindRef(Player);
}

void UPDAIKillCountSubsystem::ResetKillCounts()
{
	KillCounts.Reset();
	CountedEnemies.Reset();
}

void UPDAIKillCountSubsystem::HandleLifeStateChanged(FGameplayTag Channel, const FPDLifeStateChangedMessage& Message)
{
	APDAICharacterBase* Enemy = Cast<APDAICharacterBase>(Message.Character);
	if (GetWorld()->GetNetMode() == NM_Client || Message.NewState != EPDLifeState::Dead ||
		Message.PreviousState == EPDLifeState::Dead || !IsValid(Enemy) ||
		Enemy->GetWorld() != GetWorld() || CountedEnemies.Contains(Enemy)) return;

	APlayerState* Killer = Cast<APlayerState>(Message.Instigator);
	if (const APawn* Pawn = Cast<APawn>(Message.Instigator)) Killer = Pawn->GetPlayerState();
	if (!IsValid(Killer) || Killer->GetWorld() != GetWorld()) return;

	CountedEnemies.Add(Enemy);
	++KillCounts.FindOrAdd(Killer);
	// Bosses already award party quest credit in their own death handler.
	if (Enemy->IsA<APDBossCharacterBase>()) return;
	const auto* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	auto* Service = UPDServiceComponent::Find(Killer);
	FGuid RaidId;
	int32 StartingPlayers = 0;
	if (!Service || !Raid || !Raid->TryGetRaidStartInfo(RaidId, StartingPlayers)) return;

	const FPDRaidParticipant* Participant = Raid->FindRaidParticipant(Killer);
	const bool bPartyKill = Participant && Participant->IsUnresolved() && !Participant->bLeaving && !Raid->IsRaidClosing();
	Service->RecordQuestKill(*Enemy, RaidId, FGuid::NewGuid(), bPartyKill ? Raid : nullptr);
}
