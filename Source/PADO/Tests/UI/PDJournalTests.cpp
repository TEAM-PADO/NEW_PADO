#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "NPC/Service/Struct/PDServiceRuntimeState.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Engine/DataTable.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDJournalProjectionTest,"PADO.UI.Journal.SavedRecordProjection",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDJournalProjectionTest::RunTest(const FString&)
{
	const auto* Table=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests"));
	if(!TestNotNull(TEXT("Real quest data loads"),Table))return false;
	auto Ids=Table->GetRowNames();Ids.Sort(FNameLexicalLess());if(!TestTrue(TEXT("Quest data has enough records"),Ids.Num()>=3))return false;
	FPDServiceRuntimeState State;State.CompletedQuests={Ids[1],Ids[0],Ids[1],TEXT("UnknownJournalQuest")};State.AcceptedQuests={Ids[2]};
	const auto Original=State.CompletedQuests;const auto Records=UPDJournalViewModel::BuildCompleted(State,Table,nullptr);
	TestEqual(TEXT("Duplicates and missing definitions do not create false history"),Records.Num(),2);
	TestTrue(TEXT("Reading records never rewrites saved quest order"),State.CompletedQuests==Original);
	if(Records.Num()!=2)return false;
	TestEqual(TEXT("History has deterministic order without invented completion dates"),Records[0].Id,Ids[0]);
	TestFalse(TEXT("Accepted-only quests are not completed history"),Records.ContainsByPredicate([&](const auto& Record){return Record.Id==Ids[2];}));
	for(const auto& Record:Records)
	{
		const auto* Definition=Table->FindRow<FPDServiceQuestData>(Record.Id,TEXT("Journal test"),false);
		TestTrue(TEXT("Records carry authoritative completion state"),Record.bCompleted);
		TestFalse(TEXT("Records have an extensible section identity"),Record.Section.IsNone());
		TestEqual(TEXT("Only real item rewards are displayed"),Record.Rewards.Num(),Definition->Rewards.Num());
		for(int32 Index=0;Index<Record.Rewards.Num();++Index)
		{
			TestEqual(TEXT("Reward identity is preserved"),Record.Rewards[Index].ItemId,Definition->Rewards[Index].ItemId);
			TestEqual(TEXT("Reward quantity is preserved"),Record.Rewards[Index].Count,Definition->Rewards[Index].Count);
		}
	}
	FPDServiceRuntimeState Empty;TestTrue(TEXT("A new profile has empty history"),UPDJournalViewModel::BuildCompleted(Empty,Table,nullptr).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDJournalFeedbackGuardTest,"PADO.UI.Journal.FeedbackAuthorityAndTravel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDJournalFeedbackGuardTest::RunTest(const FString&)
{
	auto* Model=NewObject<UPDJournalViewModel>();Model->AddToRoot();int32 FeedbackCount=0;
	Model->OnFeedback.AddLambda([&](const FPDQuestFeedback&){++FeedbackCount;});
	Model->ObserveIntent(EPDServiceType::QuestAccept,TEXT("Quest_FirstAmmo"));
	FPDServiceResult Result;Result.RequestId=1;Result.Service=EPDServiceType::QuestSubmit;Result.Code=EPDServiceResultCode::Success;
	Model->RequestCompleted(Result);TestFalse(TEXT("Another service result cannot complete this UI intent"),Model->bAwaitingResult);
	Result.Service=EPDServiceType::QuestAccept;Result.Code=EPDServiceResultCode::NotEnoughItems;Model->RequestCompleted(Result);
	TestEqual(TEXT("Rejected requests never announce acceptance"),FeedbackCount,0);
	Model->ObserveIntent(EPDServiceType::QuestAccept,TEXT("Quest_FirstAmmo"));Result.Code=EPDServiceResultCode::Success;Result.NewRevision=10;Model->RequestCompleted(Result);
	TestTrue(TEXT("Success waits for matching authoritative progress and inventory"),Model->bAwaitingResult);
	TestEqual(TEXT("A result alone never grants a record or an acceptance toast"),FeedbackCount,0);
	Model->OnWorldChanged();TestFalse(TEXT("Travel cancels obsolete pending feedback"),Model->bAwaitingResult);
	TestTrue(TEXT("Travel does not replay a previous acceptance shortcut"),Model->GetShortcutQuest().IsNone());
	Model->OnFeedback.Clear();Model->RemoveFromRoot();return true;
}
#endif
