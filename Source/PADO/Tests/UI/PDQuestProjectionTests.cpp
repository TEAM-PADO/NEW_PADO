#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalogSubsystem.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/PDUISubsystem.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/Map/PDMapQuestPage.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "CommonTextBlock.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"

struct FQuestFeedbackNativeAccess : UPDQuestFeedbackWidget { using UPDQuestFeedbackWidget::NativeTick; };

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestProjectionParityTest,"PADO.UI.Quest.SharedEvaluationAndNotifications",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDQuestProjectionParityTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance=NewObject<UGameInstance>(GEngine);Instance->AddToRoot();Instance->InitializeStandalone();
	auto* World=Instance->GetWorld();
	ON_SCOPE_EXIT {Instance->Shutdown();GEngine->DestroyWorldContext(World);World->DestroyWorld(false);Instance->RemoveFromRoot();};
	auto* Viewport=NewObject<UGameViewportClient>(GEngine);Instance->GetWorldContext()->GameViewport=Viewport;
	Viewport->Init(*Instance->GetWorldContext(),Instance,false);
	FString Error;auto* Player=Instance->CreateLocalPlayer(0,Error,false);if(!TestNotNull(TEXT("Local player"),Player))return false;
	Player->ViewportClient=nullptr;
	auto* Controller=World->SpawnActor<APDPlayerController>();Controller->Player=Player;Player->PlayerController=Controller;Controller->SetAsLocalPlayerController();
	bool bRegistered=false;for(auto It=World->GetPlayerControllerIterator();It;++It)bRegistered|=It->Get()==Controller;
	if(!bRegistered)World->AddController(Controller);
	auto* State=PDCharacterTestUtils::SpawnPlayerState(World);Controller->PlayerState=State;State->SetOwner(Controller);
	auto* Inventory=State->GetInventoryComponent();Inventory->SetCatalogOverride(UPDItemCatalogSubsystem::GetCatalog(Instance));
	const auto ItemId=FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Material.Gunpowder"));
	FPDPersonalItemSnapshot Seed;TestTrue(TEXT("Empty ready inventory"),Inventory->ServerApplySnapshot(Seed,Error));
	TStrongObjectPtr<UDataTable> Table(NewObject<UDataTable>());Table->RowStruct=FPDServiceQuestData::StaticStruct();
	FPDServiceQuestData Quest;Quest.NpcId=TEXT("NPC_Test");Quest.TitleKey=TEXT("Quest.Quest_FirstAmmo.Title");Quest.Materials.Add({ItemId.GetTagName(),3});
	FPDQuestObjective Visit;Visit.Id=TEXT("Visit");Visit.Count=2;Visit.Description=FText::FromString(TEXT("Visit two places"));Quest.Objectives.Add(Visit);
	Table->AddRow(TEXT("Shared"),Quest);
	auto* Service=Controller->FindComponentByClass<UPDServiceComponent>();
	*FindFProperty<FSoftObjectProperty>(Service->GetClass(),TEXT("ServiceQuests"))->ContainerPtrToValuePtr<TSoftObjectPtr<UDataTable>>(Service)=Table.Get();
	auto* Runtime=FindFProperty<FStructProperty>(Service->GetClass(),TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service);
	Runtime->AcceptedQuests={TEXT("Shared")};Runtime->Revision=1;
	auto* Model=Player->GetSubsystem<UPDUISubsystem>()->FindOrCreateViewModel<UPDJournalViewModel>();Model->Refresh();
	TArray<FPDQuestFeedback> Notifications;
	const auto Subscription=Model->OnFeedback.AddLambda([&](const auto& Feedback){if(Feedback.Kind==EPDQuestFeedbackKind::Progress)Notifications.Add(Feedback);});
	ON_SCOPE_EXIT {Model->OnFeedback.Remove(Subscription);};
	TStrongObjectPtr<UPDQuestFeedbackWidget> Toast(CreateWidget<UPDQuestFeedbackWidget>(Controller));const auto ToastSlate=Toast->TakeWidget();
	const auto CheckParity=[&]
	{
		const auto Authority=Service->EvaluateQuest(TEXT("Shared"));
		FPDJournalEntry Journal;TestTrue(TEXT("Journal reads the active shared quest"),Model->GetEntry(TEXT("Shared"),Journal));
		const auto Map=UPDMapQuestPage::BuildQuestEntries(*Runtime,Table.Get(),Inventory,Service);
		if(!TestEqual(TEXT("Map contains the same active quest"),Map.Num(),1))return;
		TestEqual(TEXT("Map includes material and event objectives"),Map[0].Details.Num(),Authority.Goals.Num());
		TestEqual(TEXT("Journal uses the same current-goal decision"),Journal.bGoalsMet,Authority.bGoalsMet);
		TestEqual(TEXT("Map uses the same submission decision"),Map[0].Evaluation.bCanSubmit,Authority.bCanSubmit);
		TestEqual(TEXT("Journal uses the same block reason"),Journal.Evaluation.Reason,Authority.Reason);
		TestTrue(TEXT("All surfaces share the same reason text"),PDQuestPresentation::SubmissionReason(Map[0].Evaluation).EqualTo(PDQuestPresentation::SubmissionReason(Journal.Evaluation)));
		for(int32 Index=0;Index<Authority.Goals.Num();++Index)
		{
			TestEqual(TEXT("Map current count matches shared evaluator"),Map[0].Details[Index].BagCount,Authority.Goals[Index].Current);
			TestEqual(TEXT("Journal current count matches shared evaluator"),Journal.Counts[Index],Authority.Goals[Index].Current);
			TestEqual(TEXT("Unknown quantity stays unknown on map"),Map[0].Details[Index].bHasBagCount,Authority.Goals[Index].bKnown);
		}
	};
	CheckParity();
	FPDServiceResult Rejected;Rejected.Service=EPDServiceType::QuestSubmit;Rejected.Code=EPDServiceResultCode::NotEnoughItems;Rejected.QuestBlockReason=EPDQuestBlockReason::ObjectivesIncomplete;
	FPDQuestEvaluation Reason;Reason.Reason=Rejected.QuestBlockReason;
	TestTrue(TEXT("Result notification uses the authoritative reason even when local state differs"),UPDServiceViewModel::DescribeResult(Rejected,Player).EqualTo(PDQuestPresentation::SubmissionReason(Reason)));
	const auto Add=[&](TArray<FPDItemContainerEntry>& Store,int32 Quantity){FPDItemContainerEntry Entry;Entry.SlotIndex=0;Entry.Item=FPDItemInstance::MakeNew(ItemId,Quantity);Store={Entry};};
	Add(Seed.Inventory,3);Add(Seed.Stash,1);Add(Seed.SafePocket,1);
	TestTrue(TEXT("All three material stores replicate"),Inventory->ServerApplySnapshot(Seed,Error));
	CheckParity();
	if(!TestEqual(TEXT("One material progress notification"),Notifications.Num(),1))return false;
	TestEqual(TEXT("Notification uses the same aggregate amount even above the required count"),Notifications.Last().Count,5);
	TestEqual(TEXT("Notification carries the same submission block"),Notifications.Last().Entry.Evaluation.Reason,Service->EvaluateQuest(TEXT("Shared")).Reason);
	FPDQuestObjectiveProgress Progress;Progress.QuestId=TEXT("Shared");Progress.ObjectiveId=TEXT("Visit");Progress.Count=1;Runtime->QuestObjectives={Progress};++Runtime->Revision;Service->OnRuntimeChanged.Broadcast();
	CheckParity();
	if(!TestEqual(TEXT("Event progress also produces a shared notification"),Notifications.Num(),2))return false;
	TestFalse(TEXT("Event notification is not mislabeled as an item"),Notifications.Last().bMaterialObjective);
	const auto* Count=PDUIAuthored::Find<UCommonTextBlock>(*Toast.Get(),TEXT("ProgressCount"));
	TestTrue(TEXT("The actual progress widget renders the same surplus count as the other surfaces"),Count && Count->GetText().ToString()==TEXT("5/3"));
	Runtime->QuestObjectives[0].Count=2;++Runtime->Revision;Service->OnRuntimeChanged.Broadcast();
	(Toast.Get()->* &FQuestFeedbackNativeAccess::NativeTick)(FGeometry(),100.f);
	TestTrue(TEXT("Actual queued event notification renders the shared event count"),Count && Count->GetText().ToString()==TEXT("2/2"));
	CheckParity();TestTrue(TEXT("Completed goals are ready even away from a vendor"),Service->EvaluateQuest(TEXT("Shared")).bReadyToSubmit);
	const int32 BeforeTransfer=Notifications.Num();Seed.Inventory.Reset();Add(Seed.Stash,4);
	TestTrue(TEXT("Move materials between personal stores"),Inventory->ServerApplySnapshot(Seed,Error));
	TestEqual(TEXT("Internal storage transfer does not fabricate progress"),Notifications.Num(),BeforeTransfer);
	Runtime->GoalCompletedQuests.Add(TEXT("Shared"));Add(Seed.Stash,1);
	TestTrue(TEXT("Spend one secured material"),Inventory->ServerApplySnapshot(Seed,Error));
	CheckParity();TestFalse(TEXT("Latched achievement does not keep journal objectives complete"),Model->GetActiveEntries()[0].bGoalsMet);
	TestEqual(TEXT("Dropping or spending materials creates no increase notification"),Notifications.Num(),BeforeTransfer);
	// Accepted quests can arrive before saved inventory on login. Restoration must seed a baseline.
	Seed.SafePocket.Reset();Add(Seed.Stash,3);
	TestTrue(TEXT("Delayed login restoration arrives after quest state"),Inventory->ServerApplySnapshot(Seed,Error,true));
	TestEqual(TEXT("Saved stash contents never produce acquisition toasts"),Notifications.Num(),BeforeTransfer);
	Seed.Stash.Reset();TestTrue(TEXT("Reconnect starts from an empty transient inventory"),Inventory->ServerApplySnapshot(Seed,Error));
	Add(Seed.Stash,2);TestTrue(TEXT("A second login restores the same saved items"),Inventory->ServerApplySnapshot(Seed,Error,true));
	TestEqual(TEXT("Repeated login restoration is also silent"),Notifications.Num(),BeforeTransfer);
	TestTrue(TEXT("A real pickup after restoration succeeds"),Inventory->ServerCreateItem(ItemId,1)==EPDItemContainerResult::Success);
	TestEqual(TEXT("Actual post-login acquisition still notifies"),Notifications.Num(),BeforeTransfer+1);
	return true;
}
#endif
