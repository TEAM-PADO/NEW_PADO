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
	// Normal enemies use the same final-blow owner as the existing personal kill count.
	// Boss objectives use confirmed damage contributors after FinalizeDeath instead.
	if(!Enemy->IsA<APDBossCharacterBase>())
		if(auto* Service=UPDServiceComponent::Find(Killer))
			if(const auto* State=GetWorld()->GetGameState<APDRaidGameState>())
			{
				FGuid RaidId;int32 Players=0;
				if(State->TryGetRaidStartInfo(RaidId,Players)) Service->RecordQuestKill(*Enemy,RaidId,FGuid::NewGuid());
			}
}
