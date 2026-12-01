#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDQuestEvaluation.h"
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
#include "Engine/AssetManager.h"
#include "GameFramework/WorldSettings.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/GameFlow/PDGameFlowSettings.h"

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
	TestTrue(TEXT("Name tag shows ! while a quest can be accepted"), PDServiceNPCUI::GetQuestMarker(NPC->GetData(), *Service) == EPDQuestMarker::Available);
	const int32 BeforeAccept = Inventory->GetRevision();
	TestTrue(TEXT("Accept succeeds without material possession"), Send().IsSuccess());
	TestEqual(TEXT("Accept does not consume/grant inventory"), Inventory->GetRevision(), BeforeAccept);
	const int64 AcceptedRevision = Service->RuntimeState.Revision;
	TestTrue(TEXT("Same ID replays accept"), Service->HandleRequest(Request).IsSuccess());
	TestEqual(TEXT("Accept replay does not advance"), Service->RuntimeState.Revision, AcceptedRevision);
	TestTrue(TEXT("Different ID cannot accept twice"), Send().Code == EPDServiceResultCode::InvalidRequest);
	TestTrue(TEXT("No marker while the accepted quest lacks materials and nothing else is open"), PDServiceNPCUI::GetQuestMarker(NPC->GetData(), *Service) == EPDQuestMarker::None);
	Request.Service = EPDServiceType::QuestSubmit;
	// A content rollout may add a prerequisite after this profile accepted the quest.
	Quests->FindRow<FPDServiceQuestData>(TEXT("Q_A"),TEXT("Accepted migration"))->Prerequisites = {Group({Requirement(TEXT("Q_AddedLater"))})};
	TestFalse(TEXT("Edited prerequisite is still unmet for new acceptance"),Service->HasQuestPrerequisite(*Quests->FindRow<FPDServiceQuestData>(TEXT("Q_A"),TEXT("Accepted migration"))));
	const FPDServiceResult Missing = Send();
	const auto MissingEvaluation=Service->EvaluateQuest(TEXT("Q_A"));
	TestEqual(TEXT("Server rejection uses the shared evaluation code"),Missing.Code,MissingEvaluation.ResultCode);
	TestEqual(TEXT("Shared evaluation explains material shortage"),MissingEvaluation.Reason,EPDQuestBlockReason::MissingMaterials);
	TestEqual(TEXT("Owner response carries authoritative reason for remote UI"),Missing.QuestBlockReason,MissingEvaluation.Reason);
	TestTrue(TEXT("Submission reports missing materials"), Missing.Code == EPDServiceResultCode::NotEnoughItems && Missing.Missing.Num() == 1 && Missing.Missing[0].Count == 3);
	Inventory->ServerCreateItem(Material, 1);
	Inventory->ServerCreateInStash(Material, 1);
	auto WithPocket = Inventory->MakeSnapshot();
	FPDItemContainerEntry ProtectedMaterial; ProtectedMaterial.SlotIndex = 0; ProtectedMaterial.Item = FPDItemInstance::MakeNew(Material, 1);
	WithPocket.SafePocket = {ProtectedMaterial};
	TestTrue(TEXT("Protected material applied"), Inventory->ServerApplySnapshot(WithPocket, Error));
	TestTrue(TEXT("Quest goal evaluation includes protected materials"), Service->AreQuestGoalsMet(TEXT("Q_A")));
	TestTrue(TEXT("Name tag includes protected quest materials"), PDServiceNPCUI::GetQuestMarker(NPC->GetData(), *Service) == EPDQuestMarker::Ready);
	{
		auto* InventoryState=FindFProperty<FStructProperty>(Inventory->GetClass(),TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);
		const auto Saved=*InventoryState;
		InventoryState->Container=FPDItemContainer(1,20.f);InventoryState->Stash=FPDItemContainer(1,0.f);InventoryState->SafePocket=FPDItemContainer(1,0.f);
		InventoryState->Container.TryAddAll(FPDItemInstance::MakeNew(Product,20),*Catalog);
		InventoryState->Stash.TryAddAll(FPDItemInstance::MakeNew(Product,20),*Catalog);
		InventoryState->SafePocket.TryAddAll(FPDItemInstance::MakeNew(Material,3),*Catalog);
		const auto NoSpace=Service->EvaluateQuest(TEXT("Q_A"));
		TestEqual(TEXT("Shared evaluator reports exact reward-space rejection"),NoSpace.Reason,EPDQuestBlockReason::RewardSpace);
		const auto Rejected=Send();
		TestEqual(TEXT("Actual server submission uses the same no-space reason"),Rejected.QuestBlockReason,NoSpace.Reason);
		TestEqual(TEXT("Actual server no-space code matches preview"),Rejected.Code,NoSpace.ResultCode);
		TestEqual(TEXT("Failed actual submission preserves protected materials"),Inventory->GetSafePocket().CountByItemId(Material),3);
		TestEqual(TEXT("Failed actual submission does not commit inventory"),Inventory->GetRevision(),Saved.Revision);
		*InventoryState=Saved;
	}
	const int32 BeforeSubmit = Inventory->GetRevision();
	TestTrue(TEXT("Shared submission decision enables the actual request"),Service->EvaluateQuest(TEXT("Q_A")).bCanSubmit);
	const FPDServiceResult Submitted = Send();
	TestTrue(TEXT("Submit commits materials and reward"), Submitted.IsSuccess());
	TestTrue(TEXT("Actual quest submission consumes the protected remainder"), Inventory->GetSafePocket().IsEmpty());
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
	// Exercise the imported rollout through the same real server request/event/save paths.
	{
		auto* LiveQuests=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests"));
		auto* LiveTargets=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_QuestTargets.DT_QuestTargets"));
		auto* LiveNPCs=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_NPCs.DT_NPCs"));
		if(!TestTrue(TEXT("Imported Bastatia and Carcass rollout has 25 rows"),LiveQuests && LiveQuests->GetRowNames().Num()==25) || !LiveTargets || !LiveNPCs) return false;
		TArray<FPrimaryAssetId> AssetIds;UAssetManager::Get().GetPrimaryAssetIdList(UPDItemDefinition::PrimaryAssetType,AssetIds);
		TArray<UPDItemDefinition*> LiveDefinitions;
		for(const auto& Id:AssetIds) if(auto* Definition=Cast<UPDItemDefinition>(UAssetManager::Get().GetPrimaryAssetPath(Id).TryLoad())) LiveDefinitions.Add(Definition);
		auto* LiveCatalog=NewObject<UPDItemCatalog>();
		if(!TestTrue(TEXT("Production item catalog loads"),LiveCatalog->Initialize(LiveDefinitions,Error)))return false;
		Inventory->SetCatalogOverride(LiveCatalog);State->Container=FPDItemContainer(64,0.f);State->Stash=FPDItemContainer(128,0.f);
		Service->ServiceQuests=LiveQuests;Service->QuestTargets=LiveTargets;Service->ServiceResearch=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_ServiceResearch.DT_ServiceResearch"));
		Service->RuntimeState=FPDServiceRuntimeState();
		auto* RaidMode=World->SpawnActor<APDRaidGameMode>();
		FindFProperty<FObjectProperty>(UWorld::StaticClass(),TEXT("AuthorityGameMode"))->SetObjectPropertyValue_InContainer(World,RaidMode);
		if(!TestNotNull(TEXT("Quest events use the real raid region authority"),RaidMode))return false;
		RaidMode->RaidRegionId=TEXT("RuinedCity");
		World->SetGameState(Station);
		const auto* NextDefinition=GetDefault<UPDGameFlowSettings>()->FindRegion(TEXT("Region_Next"));
		TestTrue(TEXT("Actual settings keep Carcass locked for a new profile"),NextDefinition && !NextDefinition->bDefaultUnlocked);
		const auto LiveSend=[&](FName Id,EPDServiceType Type)
		{
			const auto* Definition=LiveQuests->FindRow<FPDServiceQuestData>(Id,TEXT("Rollout request"));
			NPC->SetData(LiveNPCs,Definition->NpcId);Commands->ServerOpenService(NPC);
			Request.NpcId=Definition->NpcId;Request.DefinitionId=Id;Request.Service=Type;return Send();
		};
		const auto Supply=[&](FName Id)
		{
			for(const auto& Item:LiveQuests->FindRow<FPDServiceQuestData>(Id,TEXT("Rollout materials"))->Materials)
				TestTrue(TEXT("Actual rollout material supplied"),Inventory->ServerCreateInStash(FGameplayTag::RequestGameplayTag(Item.ItemId),Item.Count)==EPDItemContainerResult::Success);
		};
		Service->RefreshQuestGoals();
		for (FName Id : LiveQuests->GetRowNames())
		{
			const auto* Definition = LiveQuests->FindRow<FPDServiceQuestData>(Id, TEXT("Manual quest rollout"));
			TestFalse(*FString::Printf(TEXT("Production quest %s is manual"), *Id.ToString()), Definition->bAutoAccept);
			TestEqual(*FString::Printf(TEXT("Initial offer eligibility for %s"), *Id.ToString()),
				Service->HasQuestPrerequisite(*Definition), Id == TEXT("Quest_FirstReturn"));
		}
		TestTrue(TEXT("New profile has no accepted quests"), Service->RuntimeState.AcceptedQuests.IsEmpty());
		TestFalse(TEXT("New profile has no Carcass permission"),Service->HasUnlockedRegion(TEXT("Region_Next")));
		TestTrue(TEXT("First return can be accepted from Elio"), LiveSend(TEXT("Quest_FirstReturn"), EPDServiceType::QuestAccept).IsSuccess());
		const FGuid FailedRaid = FGuid::NewGuid();
		Service->BeginQuestRaid(FailedRaid);
		Service->ResolveQuestRaid(FailedRaid, false, TEXT("RuinedCity"));
		TestEqual(TEXT("A failed raid does not offer the park survey"),
			LiveSend(TEXT("Quest_ParkSurvey"), EPDServiceType::QuestAccept).Code, EPDServiceResultCode::PrerequisiteMissing);
		const FGuid ReturnRaid=FGuid::NewGuid();Service->BeginQuestRaid(ReturnRaid);Service->ResolveQuestRaid(ReturnRaid,true,TEXT("RuinedCity"));
		TestTrue(TEXT("Personal return achieves the imported first-return objective"),Service->AreQuestGoalsMet(TEXT("Quest_FirstReturn")));
		for (const FName FollowUp : {FName(TEXT("Quest_ParkSurvey")), FName(TEXT("Quest_FirstAmmo")), FName(TEXT("Quest_PrivacyCurtain"))})
		{
			TestEqual(*FString::Printf(TEXT("%s stays locked until the First Return report"), *FollowUp.ToString()),
				LiveSend(FollowUp, EPDServiceType::QuestAccept).Code, EPDServiceResultCode::PrerequisiteMissing);
		}
		TestTrue(TEXT("Elio accepts the First Return report"), LiveSend(TEXT("Quest_FirstReturn"), EPDServiceType::QuestSubmit).IsSuccess());
		TestTrue(TEXT("Park survey can be accepted after the First Return report without crafting a firearm"),
			LiveSend(TEXT("Quest_ParkSurvey"), EPDServiceType::QuestAccept).IsSuccess());
		TestTrue(TEXT("Bruno's first request can be accepted"), LiveSend(TEXT("Quest_FirstAmmo"), EPDServiceType::QuestAccept).IsSuccess());
		TestTrue(TEXT("Rivia's first request can be accepted"), LiveSend(TEXT("Quest_PrivacyCurtain"), EPDServiceType::QuestAccept).IsSuccess());
		TestEqual(TEXT("All three follow-up requests can be active together"), Service->RuntimeState.AcceptedQuests.Num(), 3);
		const FGuid ParkRaid=FGuid::NewGuid();Service->BeginQuestRaid(ParkRaid);
		Service->RecordQuestVisit(TEXT("Vastatia_ParkOuterLookout"),ParkRaid);
		TestTrue(TEXT("Park visit reaches the survey goal"), Service->AreQuestGoalsMet(TEXT("Quest_ParkSurvey")));
		TestEqual(TEXT("Hunter stays locked until the park report"),
			LiveSend(TEXT("Quest_Boss_CityHall"), EPDServiceType::QuestAccept).Code, EPDServiceResultCode::PrerequisiteMissing);
		TestTrue(TEXT("Survey report is accepted by Elio"), LiveSend(TEXT("Quest_ParkSurvey"), EPDServiceType::QuestSubmit).IsSuccess());
		TestFalse(TEXT("Reporting the park survey does not automatically accept Hunter"), Service->RuntimeState.AcceptedQuests.Contains(TEXT("Quest_Boss_CityHall")));
		TestTrue(TEXT("Hunter is manually accepted after the park report without completing equipment requests"),
			LiveSend(TEXT("Quest_Boss_CityHall"), EPDServiceType::QuestAccept).IsSuccess());
		const FGuid HunterEvent=FGuid::NewGuid();Service->RecordQuestEvent(EPDQuestObjectiveType::Kill,TEXT("Hunter"),ParkRaid,HunterEvent);Service->RecordQuestEvent(EPDQuestObjectiveType::Kill,TEXT("Hunter"),ParkRaid,HunterEvent);
		TestTrue(TEXT("Hunter goal grants Carcass before NPC reward claim"),Service->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")) && Service->HasUnlockedRegion(TEXT("Region_Next")));
		TestEqual(TEXT("Repeated hunter event does not increase the objective"),Service->GetObjectiveCount(TEXT("Quest_Boss_CityHall"),TEXT("BossKill")),1);
		const int64 BeforeHunterReward=Service->RuntimeState.Money;
		TestTrue(TEXT("Hunter reward claimed normally"),LiveSend(TEXT("Quest_Boss_CityHall"),EPDServiceType::QuestSubmit).IsSuccess());
		TestEqual(TEXT("Hunter reward paid once"),Service->RuntimeState.Money,BeforeHunterReward+400);
		TestTrue(TEXT("Repeated hunter claim rejected"),LiveSend(TEXT("Quest_Boss_CityHall"),EPDServiceType::QuestSubmit).Code==EPDServiceResultCode::AlreadyCompleted);
		Supply(TEXT("Quest_FirstAmmo"));
		TestTrue(TEXT("Gunpowder submits through the real transaction"),LiveSend(TEXT("Quest_FirstAmmo"),EPDServiceType::QuestSubmit).IsSuccess());
		const FName ShotgunId(TEXT("Quest_Shotgun")), RifleId(TEXT("Quest_Rifle"));
		const FName ToolboxId(TEXT("Quest_OldToolbox")), SniperId(TEXT("Quest_Sniper"));
		const auto CheckBrunoOffers = [&](const TArray<FName>& Expected)
		{
			const auto* Bruno = LiveNPCs->FindRow<FPDNPCData>(TEXT("NPC_Blacksmith"), TEXT("Bruno offer pacing"));
			TArray<FName> Offers;
			for (const FName Id : Bruno->Quests)
			{
				const auto* Quest = LiveQuests->FindRow<FPDServiceQuestData>(Id, TEXT("Bruno offer pacing"));
				if (!Service->RuntimeState.CompletedQuests.Contains(Id) && !Service->RuntimeState.AcceptedQuests.Contains(Id)
					&& Service->HasQuestPrerequisite(*Quest))
				{
					Offers.Add(Id);
				}
			}
			TestTrue(TEXT("Bruno has exactly the expected fresh offers"), Offers == Expected);
		};
		CheckBrunoOffers({ShotgunId});
		TestTrue(TEXT("Only the shotgun can be accepted after the gunpowder report"), LiveSend(ShotgunId, EPDServiceType::QuestAccept).IsSuccess());
		Supply(ShotgunId);
		TestEqual(TEXT("Materials ready but rifle awaits the shotgun report"), LiveSend(RifleId, EPDServiceType::QuestAccept).Code,
			EPDServiceResultCode::PrerequisiteMissing);
		TestEqual(TEXT("Materials ready but toolbox awaits the shotgun report"), LiveSend(ToolboxId, EPDServiceType::QuestAccept).Code,
			EPDServiceResultCode::PrerequisiteMissing);
		TestTrue(TEXT("Firearm and its ammunition are awarded"), LiveSend(ShotgunId, EPDServiceType::QuestSubmit).IsSuccess());
		CheckBrunoOffers({RifleId, ToolboxId});
		TestTrue(TEXT("Rifle can be accepted after the shotgun report"), LiveSend(RifleId, EPDServiceType::QuestAccept).IsSuccess());
		TestTrue(TEXT("Toolbox can also be accepted while rifle is active"), LiveSend(ToolboxId, EPDServiceType::QuestAccept).IsSuccess());
		TestEqual(TEXT("Hunter report alone does not offer the sniper after shotgun"), LiveSend(SniperId, EPDServiceType::QuestAccept).Code,
			EPDServiceResultCode::PrerequisiteMissing);
		Supply(RifleId);
		TestTrue(TEXT("Rifle report succeeds"), LiveSend(RifleId, EPDServiceType::QuestSubmit).IsSuccess());
		// 2026-12-01: the sniper waits for the first Carcass report instead of the Hunter report.
		CheckBrunoOffers({});
		TestTrue(TEXT("Park follow-up is offered after claiming Hunter"), LiveSend(TEXT("Quest_ParkRoundTrip"), EPDServiceType::QuestAccept).IsSuccess());
		Service->RecordQuestVisit(TEXT("Vastatia_ParkOuterLookout"),ParkRaid);Service->ResolveQuestRaid(ParkRaid,false,TEXT("RuinedCity"));
		TestEqual(TEXT("Imported round-trip resets after failure"),Service->GetObjectiveCount(TEXT("Quest_ParkRoundTrip"),TEXT("VisitParkWays")),0);
		const FGuid SurveyRaid=FGuid::NewGuid();Service->BeginQuestRaid(SurveyRaid);
		Service->RecordQuestVisit(TEXT("Vastatia_ParkOuterLookout"),SurveyRaid);Service->RecordQuestVisit(TEXT("Vastatia_ParkOuterLookout"),SurveyRaid);
		TestEqual(TEXT("A single park approach is sufficient; repeated entries stay at one"),Service->GetObjectiveCount(TEXT("Quest_ParkRoundTrip"),TEXT("VisitParkWays")),1);
		Service->ResolveQuestRaid(SurveyRaid,true,TEXT("RuinedCity"));
		TestTrue(TEXT("One park approach followed by personal extraction completes the imported round-trip"),Service->AreQuestGoalsMet(TEXT("Quest_ParkRoundTrip")));
		Service->RuntimeState.AcceptedQuests.AddUnique(TEXT("Quest_AlternateWayHome"));
		const FGuid ExitRaidA=FGuid::NewGuid();Service->BeginQuestRaid(ExitRaidA);Service->RecordQuestVisit(TEXT("Vastatia_Exit_01"),ExitRaidA);Service->RecordQuestVisit(TEXT("Vastatia_Exit_01"),ExitRaidA);Service->ResolveQuestRaid(ExitRaidA,false,TEXT("RuinedCity"));
		const FGuid ExitRaidB=FGuid::NewGuid();Service->BeginQuestRaid(ExitRaidB);Service->RecordQuestVisit(TEXT("Vastatia_Exit_02"),ExitRaidB);
		TestTrue(TEXT("Imported distinct-exit objective accumulates across raids and failure"),Service->AreQuestGoalsMet(TEXT("Quest_AlternateWayHome")));
		const auto LiveProgress=Service->MakeProgressData();
		TestTrue(*FString::Printf(TEXT("Imported progress validates for save: %s"),*Error),Service->ValidateProgress(LiveProgress,Error)==EPDServiceRestoreCode::Success);
		auto* LiveSave=NewObject<UPDProfileSaveGame>();LiveSave->Profile.NPCProgress=LiveProgress;Bytes.Reset();
		TestTrue(TEXT("Imported progression serializes"),UGameplayStatics::SaveGameToMemory(LiveSave,Bytes));
		auto* LiveLoaded=Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
		TestTrue(TEXT("Money, completion and region permissions survive reload"),LiveLoaded && LiveLoaded->Profile.NPCProgress.Money==LiveProgress.Money && LiveLoaded->Profile.NPCProgress.CompletedQuests==LiveProgress.CompletedQuests && LiveLoaded->Profile.NPCProgress.UnlockedRegions==LiveProgress.UnlockedRegions);
		Service->RuntimeState=FPDServiceRuntimeState();Service->RuntimeState.QuestHistory=LiveProgress.QuestHistory;
		Service->RuntimeState.CompletedQuests={TEXT("Quest_ParkSurvey")};
		Service->RefreshQuestGoals();
		TestTrue(TEXT("Prior successful return can be reported after manually accepting it"),
			LiveSend(TEXT("Quest_FirstReturn"), EPDServiceType::QuestAccept).IsSuccess() && Service->AreQuestGoalsMet(TEXT("Quest_FirstReturn")));
		TestTrue(TEXT("Hunter can be accepted by a returning player"), LiveSend(TEXT("Quest_Boss_CityHall"), EPDServiceType::QuestAccept).IsSuccess());
		TestEqual(TEXT("A recorded kill before acceptance gives no Hunter objective progress"),
			Service->GetObjectiveCount(TEXT("Quest_Boss_CityHall"), TEXT("BossKill")), 0);
		TestFalse(TEXT("Prior Hunter history cannot complete the newly accepted quest"), Service->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")));
		TestFalse(TEXT("Prior Hunter history cannot unlock Carcass"), Service->HasUnlockedRegion(TEXT("Region_Next")));
		const FGuid HunterRetryRaid = FGuid::NewGuid();
		Service->BeginQuestRaid(HunterRetryRaid);
		Service->RecordQuestEvent(EPDQuestObjectiveType::Kill, TEXT("Hunter"), HunterRetryRaid, FGuid::NewGuid());
		TestTrue(TEXT("A new Hunter kill after acceptance completes the goal and unlocks Carcass"),
			Service->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")) && Service->HasUnlockedRegion(TEXT("Region_Next")));

		const FName EliteZombieQuest(TEXT("Quest_CarcassEliteZombie"));
		const FName EliteRaiderQuest(TEXT("Quest_CarcassEliteRaider"));
		const FName CaveQuest(TEXT("Quest_CarcassCaveEntry"));
		const FName OctoQuest(TEXT("Quest_CarcassOcto"));
		const auto TNT = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Quest.TNT"));
		const auto* LiveItems = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_ServiceItems.DT_ServiceItems"));
		const auto* TNTRow = LiveItems ? LiveItems->FindRow<FPDServiceItemData>(TEXT("Quest_TNT"), TEXT("Carcass supplies")) : nullptr;
		if (!TestNotNull(TEXT("TNT is a production shop row"), TNTRow)) return false;
		TestTrue(TEXT("TNT buys and sells for one"), TNTRow->bBuyable && TNTRow->BuyPrice == 1 && TNTRow->SellPrice == 1);
		TestFalse(TEXT("TNT purchase blocked before cave quest acceptance"), Service->IsServiceItemUnlocked(*TNTRow));
		TestEqual(TEXT("Cave requires the elite raider report"), LiveSend(CaveQuest, EPDServiceType::QuestAccept).Code,
			EPDServiceResultCode::PrerequisiteMissing);
		TestEqual(TEXT("The first Carcass hunt stays locked until the Hunter report"),
			LiveSend(EliteZombieQuest, EPDServiceType::QuestAccept).Code, EPDServiceResultCode::PrerequisiteMissing);
		TestTrue(TEXT("Elio accepts the Hunter report"), LiveSend(TEXT("Quest_Boss_CityHall"), EPDServiceType::QuestSubmit).IsSuccess());
		TestTrue(TEXT("The Hunter report offers the first Carcass hunt"), LiveSend(EliteZombieQuest, EPDServiceType::QuestAccept).IsSuccess());
		RaidMode->RaidRegionId = TEXT("Region_Next");
		const FGuid Hunts = FGuid::NewGuid();
		Service->BeginQuestRaid(Hunts);
		Service->RecordQuestEvent(EPDQuestObjectiveType::Kill, TEXT("Carcass_EliteZombie"), Hunts, FGuid::NewGuid());
		TestTrue(TEXT("Elite zombie report succeeds"), LiveSend(EliteZombieQuest, EPDServiceType::QuestSubmit).IsSuccess());
		Service->RuntimeState.CompletedQuests.AddUnique(TEXT("Quest_Rifle"));
		TestTrue(TEXT("The first Carcass report (with the rifle report) unlocks the sniper offer"), Service->HasQuestPrerequisite(*LiveQuests->FindRow<FPDServiceQuestData>(SniperId, TEXT("Sniper offer"))));
		TestTrue(TEXT("Elite raider follows the elite zombie"), LiveSend(EliteRaiderQuest, EPDServiceType::QuestAccept).IsSuccess());
		Service->RecordQuestEvent(EPDQuestObjectiveType::Kill, TEXT("Carcass_EliteRaider"), Hunts, FGuid::NewGuid());
		TestTrue(TEXT("Elite raider report succeeds"), LiveSend(EliteRaiderQuest, EPDServiceType::QuestSubmit).IsSuccess());
		// Livia sells AP ammo only after her own Carcass report; the elite zombie report offers it.
		const FName ArmoredQuest(TEXT("Quest_CarcassArmoredRaider"));
		const auto* SniperAP = LiveItems->FindRow<FPDServiceItemData>(TEXT("Ammo_Sniper_ArmorPiercing"), TEXT("AP unlock"));
		if (!TestNotNull(TEXT("Sniper AP is a production shop row"), SniperAP)) return false;
		TestTrue(TEXT("Sniper AP costs 48 and resells for 19"), SniperAP->BuyPrice == 48 && SniperAP->SellPrice == 19);
		TestFalse(TEXT("Advanced ammo entitlements do not open AP"), Service->IsServiceItemUnlocked(*SniperAP));
		TestTrue(TEXT("Livia offers the armored raider after the first Carcass report"), LiveSend(ArmoredQuest, EPDServiceType::QuestAccept).IsSuccess());
		TestFalse(TEXT("Accepting alone does not open AP"), Service->IsServiceItemUnlocked(*SniperAP));
		Service->RecordQuestEvent(EPDQuestObjectiveType::Kill, TEXT("Carcass_ArmoredRaider"), Hunts, FGuid::NewGuid());
		TestTrue(TEXT("Armored raider report succeeds"), LiveSend(ArmoredQuest, EPDServiceType::QuestSubmit).IsSuccess());
		for (const TCHAR* Caliber : {TEXT("Pistol"), TEXT("Shotgun"), TEXT("Rifle"), TEXT("Sniper")})
		{
			const auto* APRow = LiveItems->FindRow<FPDServiceItemData>(*FString::Printf(TEXT("Ammo_%s_ArmorPiercing"), Caliber), TEXT("AP unlock"));
			if (!TestNotNull(TEXT("AP production row"), APRow)) continue;
			// The report grants AP, but a caliber the player has not opened yet keeps its AP closed.
			const FGameplayTag Basic = FGameplayTag::RequestGameplayTag(*FString::Printf(TEXT("Item.Id.Ammo.%s.Basic"), Caliber));
			const bool bCaliberOpen = Service->RuntimeState.UnlockedItems.HasTagExact(Basic);
			TestEqual(*FString::Printf(TEXT("%s AP follows its caliber unlock after the report"), Caliber), Service->IsServiceItemUnlocked(*APRow), bCaliberOpen);
			Service->RuntimeState.UnlockedItems.AddTag(Basic);
			TestTrue(*FString::Printf(TEXT("%s AP opens once the report and caliber are both done"), Caliber), Service->IsServiceItemUnlocked(*APRow));
			if (!bCaliberOpen) Service->RuntimeState.UnlockedItems.RemoveTag(Basic);
		}
		TestTrue(TEXT("Cave acceptance succeeds"), LiveSend(CaveQuest, EPDServiceType::QuestAccept).IsSuccess());
		TestEqual(TEXT("Two TNT go to the station stash"), Inventory->CountInStash(TNT), 2);
		TestEqual(TEXT("TNT isn't delivered to the bag"), Inventory->CountByItemId(TNT), 0);
		TestFalse(TEXT("Repeated cave acceptance is rejected"), LiveSend(CaveQuest, EPDServiceType::QuestAccept).IsSuccess());
		TestEqual(TEXT("No duplicate TNT grant"), Inventory->CountInStash(TNT), 2);
		TestTrue(TEXT("TNT becomes purchasable"), Service->IsServiceItemUnlocked(*TNTRow));
		const FName FirstCharge(TEXT("Carcass_CaveCharge_A"));
		const FName SecondCharge(TEXT("Carcass_CaveCharge_B"));
		const FName InstallCharges(TEXT("InstallCharges"));
		const FGuid FailedCaveRaid = FGuid::NewGuid();
		Service->BeginQuestRaid(FailedCaveRaid);
		Service->RecordQuestInteraction(FirstCharge, FailedCaveRaid);
		Service->RecordQuestInteraction(FirstCharge, FailedCaveRaid);
		TestEqual(TEXT("Repeated installation at one entrance counts once"), Service->GetObjectiveCount(CaveQuest, InstallCharges), 1);
		Service->ResolveQuestRaid(FailedCaveRaid, false, TEXT("Region_Next"));
		TestEqual(TEXT("Failed raid clears cave installation"), Service->GetObjectiveCount(CaveQuest, InstallCharges), 0);
		TestTrue(TEXT("TNT replacement stays available on failure"), Service->IsServiceItemUnlocked(*TNTRow));
		const FGuid OneChargeRaid = FGuid::NewGuid();
		Service->BeginQuestRaid(OneChargeRaid);
		Service->RecordQuestInteraction(SecondCharge, OneChargeRaid);
		Service->ResolveQuestRaid(OneChargeRaid, true, TEXT("Region_Next"));
		TestFalse(TEXT("Extracting with just one entrance installed does not finish the quest"), Service->AreQuestGoalsMet(CaveQuest));
		const FGuid CompleteCaveRaid = FGuid::NewGuid();
		Service->BeginQuestRaid(CompleteCaveRaid);
		TestEqual(TEXT("A new raid starts with no partial charges"), Service->GetObjectiveCount(CaveQuest, InstallCharges), 0);
		Service->RecordQuestInteraction(FirstCharge, CompleteCaveRaid);
		Service->RecordQuestInteraction(SecondCharge, CompleteCaveRaid);
		TestFalse(TEXT("Both charges alone don't finish the quest"), Service->AreQuestGoalsMet(CaveQuest));
		Service->ResolveQuestRaid(CompleteCaveRaid, true, TEXT("Region_Next"));
		TestTrue(TEXT("Personal extraction from the raid with both charges completes the goal"), Service->AreQuestGoalsMet(CaveQuest));
		TestFalse(TEXT("TNT purchase closes after successful completion"), Service->IsServiceItemUnlocked(*TNTRow));
		TestEqual(TEXT("Octo stays locked until the cave entry report"),
			LiveSend(OctoQuest, EPDServiceType::QuestAccept).Code, EPDServiceResultCode::PrerequisiteMissing);
		TestTrue(TEXT("Elio accepts the cave entry report"), LiveSend(CaveQuest, EPDServiceType::QuestSubmit).IsSuccess());
		TestTrue(TEXT("The cave entry report offers Octo"), LiveSend(OctoQuest, EPDServiceType::QuestAccept).IsSuccess());
		const FGuid OctoRaid = FGuid::NewGuid();
		Service->BeginQuestRaid(OctoRaid);
		Service->RecordQuestEvent(EPDQuestObjectiveType::Kill, TEXT("Carcass_Octo"), OctoRaid, FGuid::NewGuid());
		TestTrue(TEXT("Octo kill completes the main quest"), Service->AreQuestGoalsMet(OctoQuest));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
