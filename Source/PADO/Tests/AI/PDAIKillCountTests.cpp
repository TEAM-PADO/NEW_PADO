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
	APlayerState* Leaving = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("Leaving party member"), Leaving)) return false;
	Raid->InitializeRaidParticipants({First, Second, Leaving});
	const FGuid RaidId = FGuid::NewGuid();
	Raid->SetRaidStartPending(RaidId, true);
	TestFalse(TEXT("Pending raid does not start"), Raid->ConfirmRaidStart(RaidId, 3));
	TestEqual(TEXT("Pending raid preserves the count"), Counts->GetKillCount(First), 1);
	Raid->SetRaidStartPending(RaidId, false);
	TestTrue(TEXT("New raid starts"), Raid->ConfirmRaidStart(RaidId, 3));
	TestEqual(TEXT("Confirmed start clears first player"), Counts->GetKillCount(First), 0);
	TestEqual(TEXT("Confirmed start clears second player"), Counts->GetKillCount(Second), 0);
	APDBigOne* NextEnemy = World->SpawnActor<APDBigOne>(Spawn);
	if (!TestNotNull(TEXT("Enemy in the new raid"), NextEnemy)) return false;
	NextEnemy->GetHealthComponent()->Kill(First, nullptr);
	TestFalse(TEXT("Same raid cannot start twice"), Raid->ConfirmRaidStart(RaidId, 3));
	TestEqual(TEXT("Repeated start preserves the count"), Counts->GetKillCount(First), 1);
	// Exercise the actual health -> personal kill listener -> service objective path.
	auto* FirstOwner=World->SpawnActor<APDPlayerController>();FirstOwner->PlayerState=First;First->SetOwner(FirstOwner);
	auto* SecondOwner=World->SpawnActor<APDPlayerController>();SecondOwner->PlayerState=Second;Second->SetOwner(SecondOwner);
	auto* LeavingOwner = World->SpawnActor<APDPlayerController>();
	LeavingOwner->PlayerState = Leaving;
	Leaving->SetOwner(LeavingOwner);
	auto* Quests=NewObject<UDataTable>();Quests->RowStruct=FPDServiceQuestData::StaticStruct();
	FPDQuestObjective Goal;Goal.Id=TEXT("EnemyKills");Goal.Type=EPDQuestObjectiveType::Kill;Goal.Targets={TEXT("RangedEnemy")};Goal.Count=2;
	FPDServiceQuestData Quest;Quest.Objectives={Goal};Quests->AddRow(TEXT("PersonalKillQuest"),Quest);
	auto* Targets=NewObject<UDataTable>();Targets->RowStruct=FPDQuestTargetData::StaticStruct();
	FPDQuestTargetData Target;Target.Type=EPDQuestObjectiveType::Kill;Target.ActorClass=APDRangedEnemy::StaticClass();Targets->AddRow(TEXT("RangedEnemy"),Target);
	for(auto* Owner:{FirstOwner,SecondOwner,LeavingOwner})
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

	const auto* LiveQuests = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests"));
	const auto* LiveTargets = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_QuestTargets.DT_QuestTargets"));
	if (!TestTrue(TEXT("Carcass quest and target tables load"), LiveQuests && LiveTargets)) return false;
	auto* SecondService = UPDServiceComponent::Find(Second);
	auto* LeavingService = UPDServiceComponent::Find(Leaving);
	Raid->MarkParticipantLeaving(Leaving);
	for (const FName QuestId : {FName(TEXT("Quest_CarcassEliteZombie")), FName(TEXT("Quest_CarcassEliteRaider"))})
	{
		const auto* EliteQuest = LiveQuests->FindRow<FPDServiceQuestData>(QuestId, TEXT("Party kill"));
		if (!TestTrue(TEXT("Elite quest has one kill target"), EliteQuest && EliteQuest->Objectives.Num() == 1
			&& EliteQuest->Objectives[0].Targets.Num() == 1)) return false;
		const FPDQuestObjective& Objective = EliteQuest->Objectives[0];
		const FName TargetId = Objective.Targets[0];
		const auto* EliteTarget = LiveTargets->FindRow<FPDQuestTargetData>(TargetId, TEXT("Party kill"));
		UClass* EliteClass = EliteTarget ? EliteTarget->ActorClass.LoadSynchronous() : nullptr;
		if (!TestTrue(TEXT("Elite target resolves to its authored AI class"), EliteClass && EliteClass->IsChildOf(APDAICharacterBase::StaticClass()))) return false;

		// The standalone test world has no selected region. Keep the shipped class and objective.
		FPDQuestTargetData LocalTarget = *EliteTarget;
		LocalTarget.RegionId = NAME_None;
		Targets->AddRow(TargetId, LocalTarget);
		Quests->AddRow(QuestId, *EliteQuest);
		for (auto* Service : {FirstService, SecondService, LeavingService})
			Service->RuntimeState.AcceptedQuests.AddUnique(QuestId);

		auto* Elite = World->SpawnActor<APDAICharacterBase>(EliteClass, Spawn);
		if (!TestNotNull(*QuestId.ToString(), Elite)) return false;
		const int32 KillsBefore = Counts->GetKillCount(First);
		TestTrue(TEXT("Player kills the authored elite"), Elite->GetHealthComponent()->Kill(First, nullptr));
		TestEqual(TEXT("Killer gets elite objective"), FirstService->GetObjectiveCount(QuestId, Objective.Id), 1);
		TestEqual(TEXT("Party member gets elite objective without damage"), SecondService->GetObjectiveCount(QuestId, Objective.Id), 1);
		TestEqual(TEXT("Leaving member gets no elite objective"), LeavingService->GetObjectiveCount(QuestId, Objective.Id), 0);
		TestEqual(TEXT("Elite increments the killer's personal statistic"), Counts->GetKillCount(First), KillsBefore + 1);
		TestEqual(TEXT("Shared quest credit leaves teammate's personal statistic at zero"), Counts->GetKillCount(Second), 0);
		const int64 RevisionAfterKill = SecondService->GetRuntimeState().Revision;
		Message.Character = Elite;
		Broadcast();
		TestEqual(TEXT("Duplicate elite death does not commit progress again"), SecondService->GetRuntimeState().Revision, RevisionAfterKill);

		if (QuestId == TEXT("Quest_CarcassEliteZombie"))
			TestTrue(TEXT("Teammate is extracting during the flame raider kill"), Raid->BeginExtraction(Second, TEXT("Exit_01"), 5.f, 10.0));
	}
	TestEqual(TEXT("Killer also gets the overlapping ordinary ranged target for the flame raider"),
		FirstService->GetObjectiveCount(TEXT("PersonalKillQuest"), Goal.Id), 2);
	TestEqual(TEXT("Party credit for the flame raider does not share the ordinary ranged target"),
		SecondService->GetObjectiveCount(TEXT("PersonalKillQuest"), Goal.Id), 0);
	const int32 BeforeUnregister=Counts->GetKillCount(First);
	Counts->Deinitialize();
	Message.Character = Enemy;
	Message.NewState = EPDLifeState::Dead;
	Broadcast();
	TestEqual(TEXT("Unregistered subsystem receives no messages"), Counts->GetKillCount(First), BeforeUnregister);
	return true;
}
#endif
