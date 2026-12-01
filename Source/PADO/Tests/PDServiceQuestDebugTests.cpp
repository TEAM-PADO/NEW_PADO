#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Character/PDPlayerController.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

namespace PDServiceQuestDebugTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(QuestUnlock, "Test.QuestDebug.Unlock");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(OtherUnlock, "Test.QuestDebug.Other");

	FPDServiceQuestPrerequisite Requires(std::initializer_list<FName> Ids)
	{
		FPDServiceQuestPrerequisite Group;
		for (FName Id : Ids) Group.AllOf.AddDefaulted_GetRef().QuestId = Id;
		return Group;
	}
}

/** `PD.Quest.*` 개발 명령의 상태 전환: 체인 점프, 목표 달성, 초기화, 해금 재계산. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceQuestDebugTest, "PADO.NPC.Service.QuestDebug",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceQuestDebugTest::RunTest(const FString&)
{
	using namespace PDServiceQuestDebugTests;
	using EState = UPDServiceComponent::EDebugQuestState;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->Possess(Body);
	UPDServiceComponent* Service = Controller->FindComponentByClass<UPDServiceComponent>();
	if (!TestNotNull(TEXT("Service"), Service)) { PDTestWorldUtils::DestroyTestWorld(World); return false; }

	UDataTable* Quests = NewObject<UDataTable>();
	Quests->RowStruct = FPDServiceQuestData::StaticStruct();
	FPDServiceQuestData A;
	A.NpcId = TEXT("NPC_Test");
	A.UnlockItems = {QuestUnlock.GetTag().GetTagName()};
	Quests->AddRow(TEXT("Q_A"), A);
	FPDServiceQuestData B;
	B.NpcId = TEXT("NPC_Test");
	B.Prerequisites = {Requires({TEXT("Q_A")})};
	B.UnlockRegions = {FName(TEXT("Region_Next"))};
	Quests->AddRow(TEXT("Q_B"), B);
	FPDServiceQuestData Side;
	Side.NpcId = TEXT("NPC_Test");
	Quests->AddRow(TEXT("Q_Side"), Side);
	FPDServiceQuestData C;
	C.NpcId = TEXT("NPC_Test");
	// 첫 OR 조합(B)을 따라가고 Q_Side는 건드리지 않아야 합니다.
	C.Prerequisites = {Requires({TEXT("Q_B")}), Requires({TEXT("Q_Side")})};
	FPDQuestObjective& Goal = C.Objectives.AddDefaulted_GetRef();
	Goal.Id = TEXT("Visit");
	Goal.Type = EPDQuestObjectiveType::Visit;
	Goal.Targets = {TEXT("T1"), TEXT("T2")};
	Goal.Count = 2;
	Quests->AddRow(TEXT("Q_C"), C);
	Service->ServiceQuests = Quests;
	Service->RuntimeState.UnlockedItems.AddTag(OtherUnlock.GetTag());
	const auto& State = Service->GetRuntimeState();

	FString Message;
	TestTrue(TEXT("Jump to C"), Service->DebugJumpToQuest(TEXT("Q_C"), EState::Accepted, Message));
	TestTrue(TEXT("A and B completed"), State.CompletedQuests.Contains(TEXT("Q_A")) && State.CompletedQuests.Contains(TEXT("Q_B")));
	TestFalse(TEXT("Other OR branch untouched"), State.CompletedQuests.Contains(TEXT("Q_Side")) || State.AcceptedQuests.Contains(TEXT("Q_Side")));
	TestTrue(TEXT("C accepted"), State.AcceptedQuests.Contains(TEXT("Q_C")) && !State.GoalCompletedQuests.Contains(TEXT("Q_C")));
	TestTrue(TEXT("Chain unlocks applied"), State.UnlockedItems.HasTagExact(QuestUnlock.GetTag()) && State.UnlockedRegions.Contains(TEXT("Region_Next")));

	TestTrue(TEXT("Goal C"), Service->DebugSetQuestState(TEXT("Q_C"), EState::GoalCompleted, false, Message));
	TestEqual(TEXT("Visit objective filled"), Service->GetObjectiveCount(TEXT("Q_C"), TEXT("Visit")), 2);
	TestTrue(TEXT("Goal reached and still accepted"), State.GoalCompletedQuests.Contains(TEXT("Q_C")) && State.AcceptedQuests.Contains(TEXT("Q_C")));
	FPDServiceProgressData Snapshot;
	Snapshot.AcceptedQuests = State.AcceptedQuests;
	Snapshot.CompletedQuests = State.CompletedQuests;
	Snapshot.GoalCompletedQuests = State.GoalCompletedQuests;
	Snapshot.QuestObjectives = State.QuestObjectives;
	FString Invalid;
	TestTrue(TEXT("Debug goal state stays save-valid"), Snapshot.ValidateObjectiveState(Invalid));

	TestTrue(TEXT("Reset C"), Service->DebugResetQuest(TEXT("Q_C"), Message));
	TestFalse(TEXT("C cleared"), State.AcceptedQuests.Contains(TEXT("Q_C")) || State.GoalCompletedQuests.Contains(TEXT("Q_C")));
	TestEqual(TEXT("C objectives cleared"), Service->GetObjectiveCount(TEXT("Q_C"), TEXT("Visit")), 0);

	TestTrue(TEXT("Reset A"), Service->DebugResetQuest(TEXT("Q_A"), Message));
	TestTrue(TEXT("Single reset keeps unlock"), State.UnlockedItems.HasTagExact(QuestUnlock.GetTag()));
	TestTrue(TEXT("Recalc"), Service->DebugRecalcQuestUnlocks(Message));
	TestFalse(TEXT("Recalc removes unlock of reset quest"), State.UnlockedItems.HasTagExact(QuestUnlock.GetTag()));
	TestTrue(TEXT("Recalc keeps B region"), State.UnlockedRegions.Contains(TEXT("Region_Next")));
	TestTrue(TEXT("Recalc keeps non-quest unlock"), State.UnlockedItems.HasTagExact(OtherUnlock.GetTag()));

	TestTrue(TEXT("Complete A"), Service->DebugSetQuestState(TEXT("Q_A"), EState::Completed, false, Message));
	TestTrue(TEXT("Reset all"), Service->DebugResetQuest(NAME_None, Message));
	TestTrue(TEXT("All quest records cleared"), State.AcceptedQuests.IsEmpty() && State.CompletedQuests.IsEmpty() && State.GoalCompletedQuests.IsEmpty());
	TestFalse(TEXT("Reset all recalculates unlocks"), State.UnlockedItems.HasTagExact(QuestUnlock.GetTag()) || State.UnlockedRegions.Contains(TEXT("Region_Next")));
	TestTrue(TEXT("Reset all keeps non-quest unlock"), State.UnlockedItems.HasTagExact(OtherUnlock.GetTag()));

	TestFalse(TEXT("Unknown quest rejected"), Service->DebugSetQuestState(TEXT("Q_Missing"), EState::Accepted, false, Message));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
