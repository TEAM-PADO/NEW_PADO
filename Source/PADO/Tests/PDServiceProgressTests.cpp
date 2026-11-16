#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "NPC/PDServiceNPC.h"
#include "Character/PDPlayerController.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Core/Station/PDStationGameState.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UObject/UnrealType.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "Core/Profile/PDProfileSaveGame.h"
#include "Kismet/GameplayStatics.h"

namespace PDServiceProgressTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Product, "Test.Progress.Product");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Material, "Test.Progress.Material");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Core, "Test.Progress.Core");
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceProgressTest, "PADO.NPC.Service.Progress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceProgressTest::RunTest(const FString&)
{
	using namespace PDServiceProgressTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->Possess(Body);
	APDStationGameState* Station = World->SpawnActor<APDStationGameState>();
	World->SetGameState(Station);
	FPDStationSnapshot* StationState = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	StationState->Participants.AddDefaulted_GetRef().PlayerState = Controller->PlayerState;
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Controller, true);
	UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
	UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
	TArray<UPDItemDefinition*> Definitions;
	for (FGameplayTag Id : {Product.GetTag(), Material.GetTag(), Core.GetTag()})
	{
		UPDItemDefinition* Definition = NewObject<UPDItemDefinition>();
		Definition->ItemId = Id;
		Definition->MaxStackSize = 20;
		Definition->Weight = 1.f;
		Definitions.Add(Definition);
	}
	FString Error;
	TestTrue(TEXT("Catalog"), Catalog->Initialize(Definitions, Error));
	Inventory->SetCatalogOverride(Catalog);
	UPDServiceComponent* Service = Controller->FindComponentByClass<UPDServiceComponent>();
	UDataTable* Quests = NewObject<UDataTable>();
	Quests->RowStruct = FPDServiceQuestData::StaticStruct();
	FPDServiceQuestData Quest;
	Quest.NpcId = TEXT("NPC_Test");
	FPDServiceQuestItem Need;
	Need.ItemId = Material.GetTag().GetTagName();
	Need.Count = 3;
	Quest.Materials = {Need};
	FPDServiceQuestItem Reward;
	Reward.ItemId = Product.GetTag().GetTagName();
	Reward.Count = 2;
	Quest.Rewards = {Reward};
	Quest.UnlockItems = {Product.GetTag().GetTagName()};
	Quest.UnlockServices = {FName(TEXT("Research"))};
	Quest.UnlockRegions = {FName(TEXT("Region_Next"))};
	Quests->AddRow(TEXT("Q_A"), Quest);
	const auto Requirement = [](const TCHAR* Id, EPDServiceQuestState State = EPDServiceQuestState::Completed)
	{
		FPDServiceQuestRequirement Out;
		Out.QuestId = Id;
		Out.State = State;
		return Out;
	};
	const auto Group = [](TArray<FPDServiceQuestRequirement> AllOf)
	{
		FPDServiceQuestPrerequisite Out;
		Out.AllOf = MoveTemp(AllOf);
		return Out;
	};
	Quest.Prerequisites = {Group({Requirement(TEXT("Q_A"))})};
	Quest.Materials[0].Count = 1;
	Quest.Rewards[0].Count = 3;
	Quests->AddRow(TEXT("Q_B"), Quest);
	Quest.Prerequisites = {Group({Requirement(TEXT("Q_A"))}), Group({Requirement(TEXT("Q_B"))})};
	Quests->AddRow(TEXT("Q_OR"), Quest);
	Quest.bAutoAccept = true;
	Quests->AddRow(TEXT("Q_Boss"), Quest);
	Service->ServiceQuests = Quests;
	UDataTable* Research = NewObject<UDataTable>();
	Research->RowStruct = FPDServiceResearchData::StaticStruct();
	FPDServiceResearchData Row;
	Row.CostItemId = Core.GetTag().GetTagName();
	Row.Costs = {1, 1, 2, 2, 3};
	Row.Values = {1, 2, 3, 4, 5};
	Research->AddRow(TEXT("R"), Row);
	Service->ServiceResearch = Research;
	UDataTable* NPCs = NewObject<UDataTable>();
	NPCs->RowStruct = FPDNPCData::StaticStruct();
	FPDNPCData NPCData;
	NPCData.Services = {EPDNPCService::Research};
	NPCData.Quests = {FName(TEXT("Q_A")), FName(TEXT("Q_B")), FName(TEXT("Q_OR")), FName(TEXT("Q_Boss"))};
	NPCs->AddRow(TEXT("NPC_Test"), NPCData);
	APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>(FVector(100, 0, 0), FRotator::ZeroRotator);
	NPC->SetData(NPCs, TEXT("NPC_Test"));
	TestTrue(TEXT("NPC session"), Controller->GetInventoryCommandComponent()->ServerOpenService(NPC));
	FPDServiceRequest Request;
	Request.NpcId = TEXT("NPC_Test");
	Request.Service = EPDServiceType::ResearchUpgrade;
	Request.DefinitionId = TEXT("R");
	const auto Send = [&]()
	{
		++Request.RequestId;
		Request.ViewRevision = Service->RuntimeState.Revision;
		return Service->HandleRequest(Request);
	};
	// Prerequisite grammar (통합 #60): `&` binds before `|`; `:Accepted` = accepted or completed; empty group never met.
	{
		const FName X(TEXT("Q_X")), Y(TEXT("Q_Y")), Z(TEXT("Q_Z"));
		FPDServiceQuestData Check;
		Check.Prerequisites = {Group({Requirement(TEXT("Q_X")), Requirement(TEXT("Q_Y"))}), Group({Requirement(TEXT("Q_Z"), EPDServiceQuestState::Accepted)})};
		TestFalse(TEXT("Nothing met"), Service->HasQuestPrerequisite(Check));
		Service->RuntimeState.CompletedQuests = {X};
		TestFalse(TEXT("AND group needs every requirement"), Service->HasQuestPrerequisite(Check));
		Service->RuntimeState.CompletedQuests.Add(Y);
		TestTrue(TEXT("Full AND group satisfies the OR"), Service->HasQuestPrerequisite(Check));
		Service->RuntimeState.CompletedQuests = {Y};
		Service->RuntimeState.AcceptedQuests = {Z};
		TestTrue(TEXT("Accepted requirement is met by an accepted quest"), Service->HasQuestPrerequisite(Check));
		Service->RuntimeState.AcceptedQuests.Reset();
		Service->RuntimeState.CompletedQuests = {Z};
		TestTrue(TEXT("Accepted requirement is met by a completed quest"), Service->HasQuestPrerequisite(Check));
		Service->RuntimeState.CompletedQuests.Reset();
		Service->RuntimeState.AcceptedQuests = {X, Y};
		TestFalse(TEXT("Completed requirement is not met by acceptance"), Service->HasQuestPrerequisite(Check));
		Check.Prerequisites = {Group({})};
		TestFalse(TEXT("Empty group is never met"), Service->HasQuestPrerequisite(Check));
		Service->RuntimeState = FPDServiceRuntimeState();
	}
	const FName NextRegion(TEXT("Region_Next"));
	int32 RegionNotices = 0;
	Service->OnUnlockedRegionsChanged.AddLambda([&RegionNotices](UPDServiceComponent&) { ++RegionNotices; });
	Controller->PlayerState->SetOwner(Controller); // As APlayerController::InitPlayerState does in game.
	TestTrue(TEXT("Find resolves the player's service component"),UPDServiceComponent::Find(Controller->PlayerState) == Service);
	TestNull(TEXT("Find without a player state"), UPDServiceComponent::Find(nullptr));
	TestFalse(TEXT("Region starts locked"), Service->HasUnlockedRegion(NextRegion));
	TArray<FName> UnlockingQuests;
	Service->FindQuestsUnlockingRegion(NextRegion, UnlockingQuests);
	TestTrue(TEXT("Region unlock is traced back to quest rows"), UnlockingQuests.Num() == 4 && UnlockingQuests.Contains(FName(TEXT("Q_A"))));
	Service->FindQuestsUnlockingRegion(TEXT("Region_Unknown"), UnlockingQuests);
	TestTrue(TEXT("Unknown region has no unlocking quest"), UnlockingQuests.IsEmpty());
	TestTrue(TEXT("Research starts locked"), Send().Code == EPDServiceResultCode::Locked);
	Request.Service = EPDServiceType::QuestAccept;
	Request.DefinitionId = TEXT("Q_OR");
	TestTrue(TEXT("OR prerequisite requires one completed quest"), Send().Code == EPDServiceResultCode::PrerequisiteMissing);
	Request.DefinitionId = TEXT("Q_A");
	TestTrue(TEXT("Name tag shows ! while a quest can be accepted"), PDServiceNPCUI::GetQuestMarker(*NPC, *Service, Inventory) == EPDQuestMarker::Available);
	const int32 BeforeAccept = Inventory->GetRevision();
	TestTrue(TEXT("Accept succeeds without material possession"), Send().IsSuccess());
	TestEqual(TEXT("Accept does not consume/grant inventory"), Inventory->GetRevision(), BeforeAccept);
	const int64 AcceptedRevision = Service->RuntimeState.Revision;
	TestTrue(TEXT("Same ID replays accept"), Service->HandleRequest(Request).IsSuccess());
	TestEqual(TEXT("Accept replay does not advance"), Service->RuntimeState.Revision, AcceptedRevision);
	TestTrue(TEXT("Different ID cannot accept twice"), Send().Code == EPDServiceResultCode::InvalidRequest);
	TestTrue(TEXT("No marker while the accepted quest lacks materials and nothing else is open"), PDServiceNPCUI::GetQuestMarker(*NPC, *Service, Inventory) == EPDQuestMarker::None);
	Request.Service = EPDServiceType::QuestSubmit;
	const FPDServiceResult Missing = Send();
	TestTrue(TEXT("Submission reports missing materials"), Missing.Code == EPDServiceResultCode::NotEnoughItems && Missing.Missing.Num() == 1 && Missing.Missing[0].Count == 3);
	Inventory->ServerCreateItem(Material, 1);
	Inventory->ServerCreateInStash(Material, 2);
	TestTrue(TEXT("Name tag shows ? once bag + stash cover the materials"), PDServiceNPCUI::GetQuestMarker(*NPC, *Service, Inventory) == EPDQuestMarker::Ready);
	const int32 BeforeSubmit = Inventory->GetRevision();
	const FPDServiceResult Submitted = Send();
	TestTrue(TEXT("Submit commits materials and reward"), Submitted.IsSuccess());
	TestEqual(TEXT("One inventory commit"), Inventory->GetRevision(), BeforeSubmit + 1);
	TestEqual(TEXT("Uses bag then stash"), Inventory->CountIncludingStash(Material), 0);
	TestEqual(TEXT("Reward granted once"), Inventory->CountIncludingStash(Product), 2);
	TestTrue(TEXT("Completion and unlocks committed together"), Service->RuntimeState.CompletedQuests.Contains(FName(TEXT("Q_A"))) && !Service->RuntimeState.AcceptedQuests.Contains(FName(TEXT("Q_A")))
		&& Service->RuntimeState.UnlockedItems.HasTagExact(Product) && Service->RuntimeState.UnlockedServices.Contains(FName(TEXT("Research"))) && Service->RuntimeState.UnlockedRegions.Contains(FName(TEXT("Region_Next"))));
	TestTrue(TEXT("Completed quest unlocks the region for this player"), Service->HasUnlockedRegion(NextRegion));
	TestEqual(TEXT("Region unlock notifies once"), RegionNotices, 1);
	TestTrue(TEXT("Completed quest cannot grant again"), Send().Code == EPDServiceResultCode::AlreadyCompleted);
	TestEqual(TEXT("No duplicate reward"), Inventory->CountIncludingStash(Product), 2);
	Request.Service = EPDServiceType::QuestAccept;
	Request.DefinitionId = TEXT("Q_OR");
	TestTrue(TEXT("One OR prerequisite suffices"), Send().IsSuccess());
	TestEqual(TEXT("Accepting without a new region does not notify"), RegionNotices, 1);
	Request.DefinitionId = TEXT("Q_Boss");
	TestTrue(TEXT("Boss quest cannot be manually accepted"), Send().Code == EPDServiceResultCode::InvalidRequest);
	Request.DefinitionId = TEXT("Q_B");
	TestTrue(TEXT("Next quest accepts"), Send().IsSuccess());
	FPDInventoryReplicatedState* State = FindFProperty<FStructProperty>(UPDInventoryComponent::StaticClass(), TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);
	State->Container = FPDItemContainer(1, 2.f);
	State->Stash = FPDItemContainer(1, 0.f);
	State->Container.TryAddAll(FPDItemInstance::MakeNew(Material, 2), *Catalog);
	State->Stash.TryAddAll(FPDItemInstance::MakeNew(Material, 2), *Catalog);
	Request.Service = EPDServiceType::QuestSubmit;
	const int64 RevisionBeforeSpaceFailure = Service->RuntimeState.Revision;
	TestTrue(TEXT("No room for full reward rejects"), Send().Code == EPDServiceResultCode::NoSpace);
	TestEqual(TEXT("Materials preserved on failed delivery"), Inventory->CountIncludingStash(Material), 4);
	TestEqual(TEXT("Progress not advanced on failed delivery"), Service->RuntimeState.Revision, RevisionBeforeSpaceFailure);
	TestTrue(TEXT("Failed delivery preserves accepted state"), Service->RuntimeState.AcceptedQuests.Contains(FName(TEXT("Q_B"))) && !Service->RuntimeState.CompletedQuests.Contains(FName(TEXT("Q_B"))));
	State->Container = FPDItemContainer(8, 20.f);
	State->Stash = FPDItemContainer();
	Request.Service = EPDServiceType::ResearchUpgrade;
	Request.DefinitionId = TEXT("R");
	TestTrue(TEXT("Research requires cores"), Send().Code == EPDServiceResultCode::NotEnoughItems);
	Inventory->ServerCreateItem(Core, 4);
	Inventory->ServerCreateInStash(Core, 5);
	const int32 BaseSlots = Inventory->GetBaseSlotCapacity();
	for (int32 Level = 1; Level <= 5; ++Level)
	{
		TestTrue(FString::Printf(TEXT("Research level %d succeeds"), Level), Send().IsSuccess());
		TestEqual(TEXT("One level per request"), Service->RuntimeState.GetResearchLevel(TEXT("R")), Level);
	}
	TestEqual(TEXT("Research consumes exactly nine cores"), Inventory->CountIncludingStash(Core), 0);
	TestEqual(TEXT("NPC progress does not apply combat/capacity effects"), Inventory->GetBaseSlotCapacity(), BaseSlots);
	TestTrue(TEXT("Maximum level rejects"), Send().Code == EPDServiceResultCode::MaxLevel);
	StationState->Participants[0].bReady = true;
	Request.Service = EPDServiceType::QuestAccept;
	Request.DefinitionId = TEXT("Q_A");
	TestTrue(TEXT("Ready NPC actions reject through the shared exchange rule"), Send().Code == EPDServiceResultCode::ReadyLocked);
	StationState->Participants[0].bReady = false;
	StationState->Participants[0].bLeaving = true;
	TestTrue(TEXT("Leaving NPC actions reject"), Send().Code == EPDServiceResultCode::NotInCamp);
	APDPlayerController* Other = World->SpawnActor<APDPlayerController>();
	TestTrue(TEXT("Other player's progress remains private and empty"), Other->FindComponentByClass<UPDServiceComponent>()->RuntimeState.CompletedQuests.IsEmpty());
	TestFalse(TEXT("Region unlock is per player, not shared"), Other->FindComponentByClass<UPDServiceComponent>()->HasUnlockedRegion(NextRegion));
	UPDInventoryCommandComponent* Commands = Controller->GetInventoryCommandComponent();
	APDServiceNPC* NewNPC = World->SpawnActor<APDServiceNPC>(FVector(0, 100, 0), FRotator::ZeroRotator);
	TestTrue(TEXT("Another NPC session opens"), Commands->ServerOpenService(NewNPC));
	Commands->CloseService(NPC);
	TestTrue(TEXT("Late close for previous NPC preserves the new session"), Commands->GetOpenedService() == NewNPC);
	Commands->CloseService(NewNPC);
	TestNull(TEXT("Current NPC close ends only its own session"), Commands->GetOpenedService());
	// Event goals reuse this authority/NPC/inventory fixture; no test definitions enter game assets.
	StationState->Participants[0].bLeaving=false;
	auto* Targets=NewObject<UDataTable>();Targets->RowStruct=FPDQuestTargetData::StaticStruct();
	FPDQuestTargetData Target;Target.Type=EPDQuestObjectiveType::Visit;
	Targets->AddRow(TEXT("GateA"),Target);Targets->AddRow(TEXT("GateB"),Target);
	Target.Type=EPDQuestObjectiveType::Kill;Target.ActorClass=APDRangedEnemy::StaticClass();Targets->AddRow(TEXT("Vigilante"),Target);
	Target.Type=EPDQuestObjectiveType::Extract;Target.ActorClass=nullptr;Targets->AddRow(TEXT("Home"),Target);Service->QuestTargets=Targets;
	FPDQuestObjective Visit;Visit.Id=TEXT("TwoGates");Visit.Targets={TEXT("GateA"),TEXT("GateB")};Visit.Count=2;
	FPDServiceQuestData EventQuest;EventQuest.NpcId=TEXT("NPC_Test");EventQuest.Objectives={Visit};Quests->AddRow(TEXT("Q_Visit"),EventQuest);
	FPDQuestObjective Kill;Kill.Id=TEXT("PersonalKills");Kill.Type=EPDQuestObjectiveType::Kill;Kill.Targets={TEXT("Vigilante")};Kill.Count=2;
	EventQuest.Objectives={Kill};EventQuest.bAutoAccept=true;EventQuest.RewardMoney=17;EventQuest.GoalUnlockRegions={TEXT("Region_Objective")};
	EventQuest.Prerequisites={Group({Requirement(TEXT("Q_Visit"),EPDServiceQuestState::GoalCompleted)})};Quests->AddRow(TEXT("Q_KillFollow"),EventQuest);
	NPCData.Quests.Append({FName(TEXT("Q_Visit")),FName(TEXT("Q_KillFollow"))});NPCs->AddRow(TEXT("NPC_Test"),NPCData);
	TestTrue(TEXT("Event quests use the existing NPC request session"),Commands->ServerOpenService(NPC));
	const FGuid FirstRaid=FGuid::NewGuid();Service->BeginQuestRaid(FirstRaid);Service->RecordQuestVisit(TEXT("GateA"),FirstRaid);
	TestEqual(TEXT("Default policy does not credit an unaccepted visit"),Service->GetObjectiveCount(TEXT("Q_Visit"),Visit.Id),0);
	Request.Service=EPDServiceType::QuestAccept;Request.DefinitionId=TEXT("Q_Visit");TestTrue(TEXT("Visit quest accepts normally"),Send().IsSuccess());
	Service->RecordQuestVisit(TEXT("GateA"),FirstRaid);Service->RecordQuestVisit(TEXT("GateA"),FirstRaid);
	TestEqual(TEXT("Repeated entry is one distinct target"),Service->GetObjectiveCount(TEXT("Q_Visit"),Visit.Id),1);
	Service->RecordQuestVisit(TEXT("GateB"),FirstRaid);
	TestTrue(TEXT("Goal achievement unlocks automatic follower without reward claim"),Service->AreQuestGoalsMet(TEXT("Q_Visit")) && Service->RuntimeState.AcceptedQuests.Contains(TEXT("Q_KillFollow")));
	TestFalse(TEXT("Field achievement is not completed reward history"),Service->RuntimeState.CompletedQuests.Contains(TEXT("Q_Visit")));
	FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Enemy=World->SpawnActor<APDRangedEnemy>(Spawn);if(!TestNotNull(TEXT("Actual enemy type fixture"),Enemy))return false;
	const FGuid DeathEvent=FGuid::NewGuid();Service->RecordQuestKill(*Enemy,FirstRaid,DeathEvent);Service->RecordQuestKill(*Enemy,FirstRaid,DeathEvent);
	TestEqual(TEXT("One server death event advances once"),Service->GetObjectiveCount(TEXT("Q_KillFollow"),Kill.Id),1);
	TestEqual(TEXT("Another player's objective stays unchanged"),Other->FindComponentByClass<UPDServiceComponent>()->GetObjectiveCount(TEXT("Q_KillFollow"),Kill.Id),0);
	const int64 MoneyBeforeGoal=Service->RuntimeState.Money;
	Service->RecordQuestKill(*Enemy,FirstRaid,FGuid::NewGuid());
	TestTrue(TEXT("Specified kills achieve the goal"),Service->AreQuestGoalsMet(TEXT("Q_KillFollow")));
	TestEqual(TEXT("Achievement does not pay a reward"),Service->RuntimeState.Money,MoneyBeforeGoal);
	TestTrue(TEXT("Goal unlock uses the existing personal region permission"),Service->HasUnlockedRegion(TEXT("Region_Objective")));
	Request.Service=EPDServiceType::QuestSubmit;Request.DefinitionId=TEXT("Q_KillFollow");
	TestTrue(TEXT("Automatic event quest claims through the normal NPC transaction"),Send().IsSuccess());
	TestEqual(TEXT("Money reward is granted once"),Service->RuntimeState.Money,MoneyBeforeGoal+17);
	Service->HandleRequest(Request);TestEqual(TEXT("Replayed reward request cannot pay twice"),Service->RuntimeState.Money,MoneyBeforeGoal+17);
	TestTrue(TEXT("New request cannot claim a completed event quest"),Send().Code==EPDServiceResultCode::AlreadyCompleted);
	// All ordered goals in one raid; a failed or interrupted raid cannot be merged into the next one.
	Visit.bSameRaid=true;Visit.bPersistOnFailure=false;
	FPDQuestObjective Extract;Extract.Id=TEXT("ReturnAfterVisits");Extract.Type=EPDQuestObjectiveType::Extract;Extract.Targets={TEXT("Home")};Extract.RequiresObjectives={Visit.Id};Extract.bSameRaid=true;Extract.bPersistOnFailure=false;
	EventQuest=FPDServiceQuestData();EventQuest.NpcId=TEXT("NPC_Test");EventQuest.Objectives={Visit,Extract};Quests->AddRow(TEXT("Q_Combo"),EventQuest);Service->RuntimeState.AcceptedQuests.Add(TEXT("Q_Combo"));
	Service->RecordQuestEvent(EPDQuestObjectiveType::Extract,TEXT("Home"),FirstRaid,FGuid::NewGuid());
	TestEqual(TEXT("Extraction before prerequisites does not advance"),Service->GetObjectiveCount(TEXT("Q_Combo"),Extract.Id),0);
	Service->RecordQuestVisit(TEXT("GateA"),FirstRaid);Service->ResolveQuestRaid(FirstRaid,false,NAME_None);
	TestEqual(TEXT("Failure resets the authored failure policy"),Service->GetObjectiveCount(TEXT("Q_Combo"),Visit.Id),0);
	TestEqual(TEXT("Cumulative persistent goal survives failure"),Service->GetObjectiveCount(TEXT("Q_Visit"),Visit.Id),2);
	const FGuid SecondRaid=FGuid::NewGuid();Service->BeginQuestRaid(SecondRaid);Service->RecordQuestVisit(TEXT("GateB"),SecondRaid);
	TestEqual(TEXT("A visit from another raid does not complete the pair"),Service->GetObjectiveCount(TEXT("Q_Combo"),Visit.Id),1);
	const FGuid ThirdRaid=FGuid::NewGuid();Service->BeginQuestRaid(ThirdRaid);
	TestEqual(TEXT("Interrupted same-raid progress resets on a new raid"),Service->GetObjectiveCount(TEXT("Q_Combo"),Visit.Id),0);
	Service->RecordQuestVisit(TEXT("GateA"),ThirdRaid);Service->RecordQuestVisit(TEXT("GateB"),ThirdRaid);Service->ResolveQuestRaid(ThirdRaid,true,NAME_None);
	TestTrue(TEXT("Distinct visits followed by personal extraction achieve the compound goal"),Service->AreQuestGoalsMet(TEXT("Q_Combo")));
	const int64 ResolvedRevision=Service->RuntimeState.Revision;Service->ResolveQuestRaid(ThirdRaid,true,NAME_None);
	TestEqual(TEXT("Duplicate personal extraction does not change progress"),Service->RuntimeState.Revision,ResolvedRevision);
	EventQuest.Objectives.Swap(0,1);Quests->AddRow(TEXT("Q_Combo"),EventQuest);
	TestEqual(TEXT("Reordering definitions preserves stable objective IDs"),Service->GetObjectiveCount(TEXT("Q_Combo"),Visit.Id),2);
	EventQuest.Objectives={Kill};EventQuest.Objectives[0].bAllowPriorCompletion=true;Quests->AddRow(TEXT("Q_Prior"),EventQuest);Service->RuntimeState.AcceptedQuests.Add(TEXT("Q_Prior"));
	EventQuest.Objectives[0].bAllowPriorCompletion=false;Quests->AddRow(TEXT("Q_Fresh"),EventQuest);Service->RuntimeState.AcceptedQuests.Add(TEXT("Q_Fresh"));Service->RefreshQuestGoals();
	TestEqual(TEXT("Opt-in prior completion reads actual server history"),Service->GetObjectiveCount(TEXT("Q_Prior"),Kill.Id),2);
	TestEqual(TEXT("Default acceptance does not replay prior kills"),Service->GetObjectiveCount(TEXT("Q_Fresh"),Kill.Id),0);
	auto Progress=Service->MakeProgressData();
	// This fixture deliberately uses Test.* item permissions, which real profiles reject.
	// Isolate the new objective snapshot from those non-game item IDs.
	Progress.UnlockedItems.Reset();
	const auto RestoreCode=Service->ValidateProgress(Progress,Error);
	TestEqual(*FString::Printf(TEXT("New progress validates without changing schema-1 saves: %s"),*Error),RestoreCode,EPDServiceRestoreCode::Success);
	auto* Save=NewObject<UPDProfileSaveGame>();Save->Profile.NPCProgress=Progress;TArray<uint8> Bytes;
	TestTrue(TEXT("Actual Unreal save serialization accepts objective progress"),UGameplayStatics::SaveGameToMemory(Save,Bytes));
	auto* Loaded=Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if(TestNotNull(TEXT("Serialized profile loads"),Loaded))
	{
		TestTrue(TEXT("Objective IDs/counts/raid identity survive save loading"),Loaded->Profile.NPCProgress.QuestObjectives==Progress.QuestObjectives);
		TestTrue(TEXT("Prior event history survives save loading"),Loaded->Profile.NPCProgress.QuestHistory==Progress.QuestHistory);
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
