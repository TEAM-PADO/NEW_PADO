#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AI/PDAIKillCountSubsystem.h"
#include "AI/Boss/BigOne/PDBigOne.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "Character/PDPlayerController.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Character/PDHealthComponent.h"
#include "Character/Struct/PDLifeStateChangedMessage.h"
#include "Character/Tag/PDCharacterGameplayTags.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerState.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIKillCountTest, "PADO.AI.KillCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAIKillCountTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	ON_SCOPE_EXIT { Instance->Shutdown(); PDTestWorldUtils::DestroyTestWorld(World); Instance->RemoveFromRoot(); };
	World->InitializeActorsForPlay(FURL());
	UPDAIKillCountSubsystem* Counts = World->GetSubsystem<UPDAIKillCountSubsystem>();
	if (!TestNotNull(TEXT("World creates kill count subsystem"), Counts)) return false;
	Counts->OnWorldBeginPlay(*World);
	APlayerState* First = World->SpawnActor<APlayerState>();
	APlayerState* Second = World->SpawnActor<APlayerState>();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDBigOne* Enemy = World->SpawnActor<APDBigOne>(Spawn);
	APDBigOne* Other = World->SpawnActor<APDBigOne>(Spawn);
	APDBigOne* EnvironmentVictim = World->SpawnActor<APDBigOne>(Spawn);
	if (!First || !Second || !Enemy || !Other || !EnvironmentVictim) return false;
	TestEqual(TEXT("No recorded kills is zero"), Counts->GetKillCount(First), 0);
	TestTrue(TEXT("Real health death succeeds"), Enemy->GetHealthComponent()->Kill(First, nullptr));
	TestEqual(TEXT("Real death message credits killer"), Counts->GetKillCount(First), 1);
	TestFalse(TEXT("Dead enemy cannot die twice"), Enemy->GetHealthComponent()->Kill(First, nullptr));

	FPDLifeStateChangedMessage Message;
	Message.Character = Enemy;
	Message.Instigator = First;
	Message.NewState = EPDLifeState::Dead;
	auto Broadcast = [&] { UGameplayMessageSubsystem::Get(Instance).BroadcastMessage(TAG_PD_Message_Character_LifeStateChanged, Message); };
	Broadcast();
	TestEqual(TEXT("Replayed death is not counted twice"), Counts->GetKillCount(First), 1);
	Message.Character = Other;
	Message.NewState = EPDLifeState::Downed;
	Broadcast();
	TestEqual(TEXT("Downing is not a kill"), Counts->GetKillCount(First), 1);
	Other->GetHealthComponent()->Kill(Second, nullptr);
	TestEqual(TEXT("Second player has an independent count"), Counts->GetKillCount(Second), 1);
	EnvironmentVictim->GetHealthComponent()->Kill(nullptr, nullptr);
	TestEqual(TEXT("Environment death does not credit last player"), Counts->GetKillCount(Second), 1);

	auto* PlayerBody = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1000, 0, 100));
	if (!TestNotNull(TEXT("Player body"), PlayerBody)) return false;
	PlayerBody->GetHealthComponent()->Kill(First, nullptr);
	TestEqual(TEXT("Player deaths are excluded"), Counts->GetKillCount(First), 1);
	TestEqual(TEXT("Null player returns zero"), Counts->GetKillCount(nullptr), 0);
	APDRaidGameState* Raid = World->SpawnActor<APDRaidGameState>();
	if (!TestNotNull(TEXT("Raid state"), Raid)) return false;
	World->SetGameState(Raid);
	const FGuid RaidId = FGuid::NewGuid();
	Raid->SetRaidStartPending(RaidId, true);
	TestFalse(TEXT("Pending raid does not start"), Raid->ConfirmRaidStart(RaidId, 2));
	TestEqual(TEXT("Pending raid preserves the count"), Counts->GetKillCount(First), 1);
	Raid->SetRaidStartPending(RaidId, false);
	TestTrue(TEXT("New raid starts"), Raid->ConfirmRaidStart(RaidId, 2));
	TestEqual(TEXT("Confirmed start clears first player"), Counts->GetKillCount(First), 0);
	TestEqual(TEXT("Confirmed start clears second player"), Counts->GetKillCount(Second), 0);
	APDBigOne* NextEnemy = World->SpawnActor<APDBigOne>(Spawn);
	if (!TestNotNull(TEXT("Enemy in the new raid"), NextEnemy)) return false;
	NextEnemy->GetHealthComponent()->Kill(First, nullptr);
	TestFalse(TEXT("Same raid cannot start twice"), Raid->ConfirmRaidStart(RaidId, 2));
	TestEqual(TEXT("Repeated start preserves the count"), Counts->GetKillCount(First), 1);
	// Exercise the actual health -> personal kill listener -> service objective path.
	auto* FirstOwner=World->SpawnActor<APDPlayerController>();FirstOwner->PlayerState=First;First->SetOwner(FirstOwner);
	auto* SecondOwner=World->SpawnActor<APDPlayerController>();SecondOwner->PlayerState=Second;Second->SetOwner(SecondOwner);
	auto* Quests=NewObject<UDataTable>();Quests->RowStruct=FPDServiceQuestData::StaticStruct();
	FPDQuestObjective Goal;Goal.Id=TEXT("EnemyKills");Goal.Type=EPDQuestObjectiveType::Kill;Goal.Targets={TEXT("RangedEnemy")};Goal.Count=2;
	FPDServiceQuestData Quest;Quest.Objectives={Goal};Quests->AddRow(TEXT("PersonalKillQuest"),Quest);
	auto* Targets=NewObject<UDataTable>();Targets->RowStruct=FPDQuestTargetData::StaticStruct();
	FPDQuestTargetData Target;Target.Type=EPDQuestObjectiveType::Kill;Target.ActorClass=APDRangedEnemy::StaticClass();Targets->AddRow(TEXT("RangedEnemy"),Target);
	for(auto* Owner:{FirstOwner,SecondOwner})
	{
		auto* Service=Owner->FindComponentByClass<UPDServiceComponent>();Service->ServiceQuests=Quests;Service->QuestTargets=Targets;
		Service->RuntimeState.AcceptedQuests={TEXT("PersonalKillQuest")};Service->BeginQuestRaid(RaidId);
	}
	auto* ActualEnemy=World->SpawnActor<APDRangedEnemy>(Spawn);
	if(!TestNotNull(TEXT("Normal enemy for quest integration"),ActualEnemy))return false;
	TestTrue(TEXT("Actual personal kill event succeeds"),ActualEnemy->GetHealthComponent()->Kill(First,nullptr));
	auto* FirstService=FirstOwner->FindComponentByClass<UPDServiceComponent>();
	TestEqual(TEXT("Actual health death reaches the killer's quest"),FirstService->GetObjectiveCount(TEXT("PersonalKillQuest"),Goal.Id),1);
	TestEqual(TEXT("Actual health death does not advance the teammate's quest"),SecondOwner->FindComponentByClass<UPDServiceComponent>()->GetObjectiveCount(TEXT("PersonalKillQuest"),Goal.Id),0);
	Message.Character=ActualEnemy;Message.Instigator=First;Message.NewState=EPDLifeState::Dead;Broadcast();
	TestEqual(TEXT("Replayed actual death does not advance the quest"),FirstService->GetObjectiveCount(TEXT("PersonalKillQuest"),Goal.Id),1);
	const int32 BeforeUnregister=Counts->GetKillCount(First);
	Counts->Deinitialize();
	Message.Character = Enemy;
	Message.NewState = EPDLifeState::Dead;
	Broadcast();
	TestEqual(TEXT("Unregistered subsystem receives no messages"), Counts->GetKillCount(First), BeforeUnregister);
	return true;
}
#endif
