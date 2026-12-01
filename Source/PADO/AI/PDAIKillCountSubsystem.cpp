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

	// 다른 적이나 환경이 막타를 치면, 그 전에 마지막으로 피해를 준 플레이어가 처치 집계를 받는다.
	APlayerState* Killer = APDAICharacterBase::ResolveInstigatingPlayer(Message.Instigator, Message.EffectCauser);
	if (!IsValid(Killer)) Killer = Enemy->GetLastPlayerAttacker();
	if (!IsValid(Killer) || Killer->GetWorld() != GetWorld()) return;

	CountedEnemies.Add(Enemy);
	++KillCounts.FindOrAdd(Killer);
	// Bosses already award party quest credit in their own death handler.
	if (Enemy->IsA<APDBossCharacterBase>()) return;
	const auto* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	FGuid RaidId;
	int32 StartingPlayers = 0;
	if (!Raid || !Raid->TryGetRaidStartInfo(RaidId, StartingPlayers)) return;

	// 피해를 준 플레이어 전원이 퀘스트 처치를 받는다. 같은 EventId라 정예 파티 공유와 겹쳐도 한 번만 오른다.
	TArray<APlayerState*> Credited;
	Enemy->GetPlayerDamageContributors(Credited);
	Credited.Remove(Killer);
	Credited.Insert(Killer, 0);
	const FGuid EventId = FGuid::NewGuid();
	for (APlayerState* Player : Credited)
	{
		auto* Service = Player->GetWorld() == GetWorld() ? UPDServiceComponent::Find(Player) : nullptr;
		if (!Service) continue;
		const FPDRaidParticipant* Participant = Raid->FindRaidParticipant(Player);
		const bool bPartyKill = Participant && Participant->IsUnresolved() && !Participant->bLeaving && !Raid->IsRaidClosing();
		Service->RecordQuestKill(*Enemy, RaidId, EventId, bPartyKill ? Raid : nullptr);
	}
}
