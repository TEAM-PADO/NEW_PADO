#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceRuntimeState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/StructuredArchiveAdapters.h"

namespace PDQuestEvaluationTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MaterialId,"Test.Quest.Evaluation.Material");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(RewardId,"Test.Quest.Evaluation.Reward");
	struct FFixture
	{
		FWorldContext* Context=nullptr;
		UWorld* World=PDTestWorldUtils::CreateInitializedTestWorld(Context);
		ATPSCharacterBase* Body=PDCharacterTestUtils::SpawnPlayerCharacter(World);
		UPDInventoryComponent* Inventory=UPDInventoryComponent::FindForPawn(Body);
		UPDItemCatalog* Catalog=NewObject<UPDItemCatalog>();
		FPDServiceQuestData Quest;
		FPDServiceRuntimeState Progress;
		FString Error;
		FFixture()
		{
			auto* Material=NewObject<UPDItemDefinition>(Catalog);Material->ItemId=MaterialId;Material->MaxStackSize=10;
			auto* Reward=NewObject<UPDItemDefinition>(Catalog);Reward->ItemId=RewardId;
			check(Catalog->Initialize({Material,Reward},Error));Inventory->SetCatalogOverride(Catalog);
			Quest.NpcId=TEXT("Supplier");Quest.Materials.Add({MaterialId.GetTag().GetTagName(),3});
			Quest.Rewards.Add({RewardId.GetTag().GetTagName(),1});
			FPDQuestObjective Visit;Visit.Id=TEXT("Visit");Visit.Count=2;Visit.Description=FText::FromString(TEXT("Visit two places"));Quest.Objectives.Add(Visit);
			Progress.AcceptedQuests.Add(TEXT("Shared"));Progress.Revision=1;
		}
		~FFixture(){PDTestWorldUtils::DestroyTestWorld(World);}
		FPDInventoryReplicatedState& State(){return *FindFProperty<FStructProperty>(Inventory->GetClass(),TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);}
		void Seed(int32 Bag,int32 Stash,int32 Pocket)
		{
			FPDPersonalItemSnapshot Snapshot;
			const auto Add=[](TArray<FPDItemContainerEntry>& Store,int32 Count){if(Count>0){FPDItemContainerEntry Item;Item.SlotIndex=0;Item.Item=FPDItemInstance::MakeNew(MaterialId,Count);Store.Add(Item);}};
			Add(Snapshot.Inventory,Bag);Add(Snapshot.Stash,Stash);Add(Snapshot.SafePocket,Pocket);
			check(Inventory->ServerApplySnapshot(Snapshot,Error));
		}
		FPDQuestEvaluation Evaluate(){return PDQuestEvaluation::Evaluate(TEXT("Shared"),&Quest,Progress,Inventory);}
		void CompleteEvent(){FPDQuestObjectiveProgress Event;Event.QuestId=TEXT("Shared");Event.ObjectiveId=TEXT("Visit");Event.Count=2;Progress.QuestObjectives={Event};}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestEvaluationRulesTest,"PADO.NPC.QuestEvaluation.CurrentConditions",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDQuestEvaluationRulesTest::RunTest(const FString&)
{
	using namespace PDQuestEvaluationTests;
	FFixture F;F.Seed(1,1,0);
	auto Missing=F.Evaluate();
	TestEqual(TEXT("All material stores share a progress value"),Missing.Goals[0].Current,2);
	TestEqual(TEXT("Missing materials have an explicit reason"),Missing.Reason,EPDQuestBlockReason::MissingMaterials);
	TestEqual(TEXT("Server and presentation use one rejection code"),Missing.ResultCode,EPDServiceResultCode::NotEnoughItems);
	TestEqual(TEXT("Missing quantity is part of evaluation"),Missing.Missing[0].Count,1);
	F.Seed(1,1,1);
	auto Events=F.Evaluate();
	TestEqual(TEXT("Pocket completes the material requirement"),Events.Goals[0].Current,3);
	TestEqual(TEXT("Incomplete event blocks submission"),Events.Reason,EPDQuestBlockReason::ObjectivesIncomplete);
	F.CompleteEvent();
	const int32 Before=F.Inventory->GetRevision();
	auto Ready=F.Evaluate();
	TestTrue(TEXT("Material and event goals jointly permit submission"),Ready.bGoalsMet && Ready.bCanSubmit && Ready.bReadyToSubmit);
	TestEqual(TEXT("Read-only evaluation never commits inventory"),F.Inventory->GetRevision(),Before);
	TestEqual(TEXT("Read-only evaluation keeps safe pocket intact"),F.Inventory->GetSafePocket().CountByItemId(MaterialId),1);
	F.Progress.GoalCompletedQuests.Add(TEXT("Shared"));F.Seed(0,1,1);
	auto Spent=F.Evaluate();
	TestTrue(TEXT("Permanent prerequisite achievement is retained"),Spent.bGoalReached);
	TestFalse(TEXT("Historic goal achievement cannot replace current submission materials"),Spent.bGoalsMet || Spent.bCanSubmit);
	F.Progress.QuestObjectives[0].Count=0;F.Seed(1,1,1);
	TestFalse(TEXT("Historic achievement cannot bypass reset same-raid objectives"),F.Evaluate().bCanSubmit);
	F.CompleteEvent();
	const auto Duplicate=F.Quest.Materials[0];F.Quest.Materials.Add(Duplicate);
	TestEqual(TEXT("Duplicate requirements fail without hiding overconsumption"),F.Evaluate().Reason,EPDQuestBlockReason::InvalidDefinition);
	F.Quest.Materials.Pop();F.Quest.RewardMoney=MAX_int64;F.Progress.Money=1;
	TestEqual(TEXT("Reward money overflow is blocked before enabling UI"),F.Evaluate().Reason,EPDQuestBlockReason::InvalidDefinition);
	F.Quest.RewardMoney=0;F.Progress.CompletedQuests.Add(TEXT("Shared"));
	auto Completed=F.Evaluate();
	TestEqual(TEXT("Completed quest cannot pay twice"),Completed.Reason,EPDQuestBlockReason::AlreadyCompleted);
	TestEqual(TEXT("Completed records preserve target counts"),Completed.Goals[0].Current,3);
	F.Quest.Materials[0].Count=0;
	TestTrue(TEXT("A definition edit cannot undo an authoritative completed record"),F.Evaluate().bGoalsMet);
	F.Quest.Materials[0].Count=3;
	F.Progress.CompletedQuests.Reset();F.Progress.AcceptedQuests.Reset();
	TestEqual(TEXT("Unaccepted quest does not offer submission"),F.Evaluate().Reason,EPDQuestBlockReason::NotAccepted);
	F.Progress.AcceptedQuests.Add(TEXT("Shared"));
	auto Loading=PDQuestEvaluation::Evaluate(TEXT("Shared"),&F.Quest,F.Progress,nullptr);
	TestEqual(TEXT("Unreplicated inventory is loading"),Loading.Reason,EPDQuestBlockReason::InventoryLoading);
	TestFalse(TEXT("Loading inventory is not a known zero"),Loading.Goals[0].bKnown);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestRewardPlanningTest,"PADO.NPC.QuestEvaluation.RewardPlanning",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDQuestRewardPlanningTest::RunTest(const FString&)
{
	using namespace PDQuestEvaluationTests;
	FFixture F;F.CompleteEvent();F.Seed(3,0,0);
	auto& State=F.State();State.Container=FPDItemContainer(1,0.f);State.Stash=FPDItemContainer(1,0.f);
	State.Container.TryAddAll(FPDItemInstance::MakeNew(MaterialId,3),*F.Catalog);
	State.Stash.TryAddAll(FPDItemInstance::MakeNew(RewardId,1),*F.Catalog);
	auto FitsAfterConsumption=F.Evaluate();
	TestTrue(TEXT("Reward fits into space freed by actual submission"),FitsAfterConsumption.bCanSubmit);
	F.Quest.Rewards[0].Count=2;
	auto Full=F.Evaluate();
	TestEqual(TEXT("Insufficient combined reward space has a precise reason"),Full.Reason,EPDQuestBlockReason::RewardSpace);
	TestEqual(TEXT("No-space preview leaves submission materials intact"),F.Inventory->CountForQuestSubmission(MaterialId),3);
	F.Quest.Rewards[0].Count=1;
	auto Final=F.Evaluate();bool ToStash=false;
	TestEqual(TEXT("The evaluated transaction commits through the same planner"),F.Inventory->ServerApplyServiceTransaction(Final.Submission,ToStash),EPDItemContainerResult::Success);
	TestEqual(TEXT("Successful plan consumes once"),F.Inventory->CountForQuestSubmission(MaterialId),0);
	TestEqual(TEXT("Successful plan grants once"),F.Inventory->CountIncludingStash(RewardId),2);
	TestEqual(TEXT("Stale evaluation cannot be submitted twice"),F.Inventory->ServerApplyServiceTransaction(Final.Submission,ToStash),EPDItemContainerResult::InvalidRequest);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestReasonTransportTest,"PADO.NPC.QuestEvaluation.AuthoritativeReasonTransport",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDQuestReasonTransportTest::RunTest(const FString&)
{
	TestNotNull(TEXT("Quest reason participates in reflected RPC serialization"),FindFProperty<FEnumProperty>(FPDServiceResult::StaticStruct(),TEXT("QuestBlockReason")));
	FPDServiceResult Sent;Sent.Service=EPDServiceType::QuestSubmit;Sent.RequestId=19;Sent.Code=EPDServiceResultCode::NotEnoughItems;Sent.QuestBlockReason=EPDQuestBlockReason::ObjectivesIncomplete;
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);FObjectAndNameAsStringProxyArchive Out(Writer,false);
	FPDServiceResult::StaticStruct()->SerializeItem(FStructuredArchiveFromArchive(Out).GetSlot(),&Sent,nullptr);
	FPDServiceResult Received;
	FMemoryReader Reader(Bytes);FObjectAndNameAsStringProxyArchive In(Reader,true);
	FPDServiceResult::StaticStruct()->SerializeItem(FStructuredArchiveFromArchive(In).GetSlot(),&Received,nullptr);
	TestEqual(TEXT("Authoritative reason survives a serialized owner response"),Received.QuestBlockReason,Sent.QuestBlockReason);
	TestEqual(TEXT("Typed reason preserves the existing request identity"),Received.RequestId,Sent.RequestId);
	return true;
}
#endif
