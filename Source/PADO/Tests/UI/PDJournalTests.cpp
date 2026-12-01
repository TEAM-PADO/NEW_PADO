#if WITH_DEV_AUTOMATION_TESTS
#include "UI/Journal/PDJournalWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/SOverlay.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"
#include "Misc/AutomationTest.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "NPC/Service/Struct/PDServiceRuntimeState.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Engine/DataTable.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "Engine/Texture2D.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "NPC/Service/PDServiceComponent.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size); }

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
	FPDServiceRuntimeState WeaponState;WeaponState.CompletedQuests={TEXT("Quest_Shotgun"),TEXT("Quest_Rifle"),TEXT("Quest_Sniper")};
	const auto WeaponRecords=UPDJournalViewModel::BuildCompleted(WeaponState,Table,nullptr);
	TestEqual(TEXT("Three actual quest records remain available"),WeaponRecords.Num(),3);
	for(const auto& Record:WeaponRecords)
	{
		const auto* Definition=Table->FindRow<FPDServiceQuestData>(Record.Id,TEXT("Quest content"));
		TestTrue(TEXT("Optional artwork data remains compatible with the actual service definition"),Record.Artwork==Definition->Artwork);
		TestTrue(TEXT("Completed records keep the briefing instead of the NPC response"),Record.Story.EqualTo(PDQuestPresentation::Story(*Definition,true)));
	}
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
struct FJournalAppearanceAccess : UPDJournalWidget { using UPDJournalWidget::NativeTick; };
struct FJournalNPCInputAccess : UPDNPCTradeWidget { using UPDNPCTradeWidget::NativeOnPreviewMouseButtonDown; };
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDJournalAppearanceTest, "PADO.UI.Journal.AuthoredAppearance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDJournalAppearanceTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	auto* World = Instance->GetWorld();
	ON_SCOPE_EXIT
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	auto* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	Viewport->SetViewportOverlayWidget(nullptr, SNew(SOverlay));
	FString Error;
	auto* Player = Instance->CreateLocalPlayer(0, Error, false);
	if (!TestNotNull(TEXT("Journal has a real local player"), Player)) return false;
	World->InitializeActorsForPlay(FURL());
	auto* Controller = World->SpawnActor<APDPlayerController>();
	Controller->Player=Player;Player->PlayerController=Controller;Controller->SetAsLocalPlayerController();
	Controller->PlayerState=World->SpawnActor<APDPlayerState>();
	Player->GetSubsystem<UPDUISubsystem>()->PlayerControllerChanged(Controller);
	auto* UI=Player->GetSubsystem<UPDUISubsystem>();
	// The test viewport has no Slate host; construct the HUD before publishing its event.
	if (!TestNotNull(TEXT("Primary layout exists"),UI->GetPrimaryLayout())) return false;
	const auto PrimarySlate=UI->GetPrimaryLayout()->TakeWidget();
	auto* Feedback=UI->GetPrimaryLayout()?Cast<UPDQuestFeedbackWidget>(UI->GetPrimaryLayout()->GetWidgetFromName(TEXT("QuestFeedback"))):nullptr;
	if (!TestNotNull(TEXT("Real primary layout has quest feedback"),Feedback)) return false;
	auto* FeedbackModel=UI->FindOrCreateViewModel<UPDJournalViewModel>();
	FPDQuestFeedback Accepted;
	Accepted.Kind=EPDQuestFeedbackKind::Accepted;Accepted.Entry.Id=TEXT("Quest_FirstAmmo");Accepted.Entry.Title=FText::FromString(TEXT("의뢰 알림 입력 검사"));
	FeedbackModel->OnFeedback.Broadcast(Accepted);
	Feedback->NativeTick(FGeometry(),.2f);
	auto* AcceptedPanel=Feedback->GetWidgetFromName(TEXT("AcceptedToast"));
	if (!TestNotNull(TEXT("Authored acceptance panel"),AcceptedPanel)) return false;
	TestTrue(TEXT("Acceptance notice is shown"),AcceptedPanel->IsVisible());
	TestEqual(TEXT("Notice does not take the underlying hit-test path"),Feedback->GetVisibility(),ESlateVisibility::HitTestInvisible);
	TestTrue(TEXT("Enter acknowledges the visible acceptance notice"),UI->HandleJournalShortcut(EKeys::Enter));
	Feedback->NativeTick(FGeometry(),.1f);
	TestEqual(TEXT("Refreshing does not replay the dismissed notice"),AcceptedPanel->GetVisibility(),ESlateVisibility::Collapsed);
	TestFalse(TEXT("Repeated Enter has no dismissed acceptance shortcut"),UI->HandleJournalShortcut(EKeys::Enter));
	FeedbackModel->OnFeedback.Broadcast(Accepted);Feedback->NativeTick(FGeometry(),.2f);
	TestTrue(TEXT("A new acceptance can appear after dismissal"),AcceptedPanel->IsVisible());
	UClass* NPCScreenClass = UPDNPCTradeWidget::LoadStationScreenClass();
	if (!TestNotNull(TEXT("Station NPC screen class"), NPCScreenClass)) return false;
	auto* NPCScreen = CreateWidget<UPDNPCTradeWidget>(Controller, NPCScreenClass);
	const auto NPCSlate=NPCScreen->TakeWidget();
	const FPointerEvent Click(0,FVector2D::ZeroVector,FVector2D::ZeroVector,TSet<FKey>{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0,FModifierKeysState());
	const FReply MouseReply=(NPCScreen->* &FJournalNPCInputAccess::NativeOnPreviewMouseButtonDown)(FGeometry(),Click);
	TestFalse(TEXT("Acceptance dismissal leaves the same mouse click unhandled for underlying controls"),MouseReply.IsEventHandled());
	TestEqual(TEXT("NPC mouse input immediately dismisses the notice"),AcceptedPanel->GetVisibility(),ESlateVisibility::Collapsed);
	const auto* CompleteCaption=Feedback->GetWidgetFromName(TEXT("QuestToastCompletedLabel"));
	const auto* Rewards=Cast<UCommonTextBlock>(Feedback->GetWidgetFromName(TEXT("QuestToastRewards")));
	if (!TestNotNull(TEXT("Authored completion caption"),CompleteCaption) || !TestNotNull(TEXT("Authored quest reward line"),Rewards)) return false;
	FPDQuestFeedback CompletionNotice=Accepted;
	CompletionNotice.Kind=EPDQuestFeedbackKind::Completed;
	CompletionNotice.Entry.Rewards={{TEXT("Item.Id.Weapon.Shotgun"),1},{TEXT("Item.Id.Ammo.Shotgun.Basic"),12}};
	CompletionNotice.Entry.RewardMoney=200;
	FeedbackModel->OnFeedback.Broadcast(CompletionNotice);
	Feedback->NativeTick(FGeometry(),.2f);
	TestTrue(TEXT("Reporting uses the same toast with the completion caption"),AcceptedPanel->IsVisible() && CompleteCaption->IsVisible());
	TestTrue(TEXT("The toast lists each item quantity and the currency reward"),Rewards->IsVisible()
		&& Rewards->GetText().ToString().Contains(TEXT("×1"))
		&& Rewards->GetText().ToString().Contains(TEXT("×12"))
		&& Rewards->GetText().ToString().Contains(TEXT("◇ 200")));
	TestTrue(TEXT("Enter acknowledges the visible completion notice"),UI->HandleJournalShortcut(EKeys::Enter));
	TestEqual(TEXT("Enter immediately dismisses completion"),AcceptedPanel->GetVisibility(),ESlateVisibility::Collapsed);
	Feedback->NativeTick(FGeometry(),.1f);
	TestFalse(TEXT("Refreshing does not replay dismissed completion"),AcceptedPanel->IsVisible());
	TestFalse(TEXT("Repeated Enter has no dismissed completion shortcut"),UI->HandleJournalShortcut(EKeys::Enter));
	FeedbackModel->OnFeedback.Broadcast(CompletionNotice);
	Feedback->NativeTick(FGeometry(),.2f);
	TestTrue(TEXT("A new completion can appear after dismissal"),AcceptedPanel->IsVisible());
	const FReply CompletionMouseReply=(NPCScreen->* &FJournalNPCInputAccess::NativeOnPreviewMouseButtonDown)(FGeometry(),Click);
	TestFalse(TEXT("Completion dismissal leaves the mouse click unhandled for underlying controls"),CompletionMouseReply.IsEventHandled());
	TestEqual(TEXT("NPC mouse input immediately dismisses completion"),AcceptedPanel->GetVisibility(),ESlateVisibility::Collapsed);
	FeedbackModel->OnFeedback.Broadcast(CompletionNotice);
	Feedback->NativeTick(FGeometry(),.2f);
	Feedback->NativeTick(FGeometry(),UPDUITheme::Get()->AcceptedNoticeSeconds+.1f);
	TestFalse(TEXT("Completion disappears on the shared notice timer"),AcceptedPanel->IsVisible());
	CompletionNotice.Entry.Rewards.Reset();
	CompletionNotice.Entry.RewardMoney=0;
	FeedbackModel->OnFeedback.Broadcast(CompletionNotice);
	Feedback->NativeTick(FGeometry(),.2f);
	TestTrue(TEXT("A quest without rewards still shows completion"),AcceptedPanel->IsVisible() && CompleteCaption->IsVisible());
	TestFalse(TEXT("A quest without rewards hides the reward line"),Rewards->IsVisible());
	FeedbackModel->OnFeedback.Broadcast(Accepted);
	Feedback->NativeTick(FGeometry(),.2f);
	TestFalse(TEXT("Acceptance hides completion-only elements"),CompleteCaption->IsVisible() || Rewards->IsVisible());
	Feedback->DismissQuestNotice();
	{
		// Edit the shared preset, not the native presenter. Existing and newly created hosts must agree.
		auto* Theme = const_cast<UPDUITheme*>(UPDUITheme::Get());
		const float OldIn=Theme->NoticeFadeInSeconds, OldOut=Theme->NoticeFadeOutSeconds;
		const FVector2D OldOffset=Theme->NoticeEntranceOffset;
		ON_SCOPE_EXIT {Theme->NoticeFadeInSeconds=OldIn;Theme->NoticeFadeOutSeconds=OldOut;Theme->NoticeEntranceOffset=OldOffset;};
		Theme->NoticeFadeInSeconds=.8f;Theme->NoticeFadeOutSeconds=.6f;Theme->NoticeEntranceOffset=FVector2D(12,-28);
		const auto* Authored = Feedback->AuthoredToastAppearance.Find(AcceptedPanel);
		if (!TestNotNull(TEXT("Notice caches its WBP baseline"), Authored)) return false;
		Feedback->PaintToast(TEXT("AcceptedToast"),.4f,4.f);
		TestTrue(TEXT("Shared preset drives notice fade without rebuilding"), FMath::IsNearlyEqual(AcceptedPanel->GetRenderOpacity(),Authored->Opacity*.5f));
		TestTrue(TEXT("Shared preset adds motion to the authored placement"), AcceptedPanel->GetRenderTransform().Translation.Equals(Authored->Translation+Theme->NoticeEntranceOffset*.5f,.001));
		Feedback->PaintToast(TEXT("AcceptedToast"),3.7f,4.f);
		TestTrue(TEXT("Edited exit timing remains independent of entry timing"), FMath::IsNearlyEqual(AcceptedPanel->GetRenderOpacity(),Authored->Opacity*.5f,.001f));
		auto* Reopened=CreateWidget<UPDQuestFeedbackWidget>(Controller);
		const auto ReopenedSlate=Reopened->TakeWidget();
		Reopened->PaintToast(TEXT("AcceptedToast"),.4f,4.f);
		auto* ReopenedPanel=Reopened->GetWidgetFromName(TEXT("AcceptedToast"));
		TestTrue(TEXT("A recreated feedback view uses the same shared motion"),ReopenedPanel && ReopenedPanel->GetRenderTransform().Translation.Equals(AcceptedPanel->GetRenderTransform().Translation+Theme->NoticeEntranceOffset*.5f,.001));
		Reopened->PaintToast(TEXT("AcceptedToast"),MAX_flt,4.f);
		Feedback->PaintToast(TEXT("AcceptedToast"),MAX_flt,4.f);
	}
	UClass* Class = UPDJournalWidget::GetPresentationClass();
	if (!TestNotNull(TEXT("Existing journal WBP is the presentation class"), Class)) return false;
	auto* Journal = CreateWidget<UPDJournalWidget>(Controller, Class);
	Journal->AddToRoot();
	ON_SCOPE_EXIT { Journal->RemoveFromRoot(); };
	const auto Slate = Journal->TakeWidget();
	auto* Title = Cast<UCommonTextBlock>(Journal->GetWidgetFromName(TEXT("CompletionTitle")));
	auto* Pages = Journal->GetWidgetFromName(TEXT("JournalPages"));
	if (!TestNotNull(TEXT("Completion title"), Title)
		|| !TestNotNull(TEXT("Authored pages"), Pages)) return false;
	FPDJournalEntry Entry;
	Entry.Title = FText::FromString(TEXT("의뢰 완료"));
	Journal->PresentCompletion(Entry, nullptr);
	TestEqual(TEXT("Completion still receives actual entry data"), Title->GetText().ToString(), Entry.Title.ToString());
	const auto* Quests=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests"));
	FPDServiceRuntimeState Completed;Completed.Revision=1;Completed.CompletedQuests={TEXT("Quest_Shotgun"),TEXT("Quest_Rifle"),TEXT("Quest_Sniper")};
	auto* Service=Controller->FindComponentByClass<UPDServiceComponent>();
	*FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(),TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service)=Completed;
	Service->OnRuntimeChanged.Broadcast();
	Journal->SetReturnContext(NAME_None,{});
	if(auto* Filter=Cast<UPDButtonBase>(Journal->GetWidgetFromName(TEXT("JournalCompleted")))) Filter->OnClicked().Broadcast();
	(Journal->* &FJournalAppearanceAccess::NativeTick)(FGeometry(),1.f);
	if(const auto* Grid=Cast<UPanelWidget>(Journal->GetWidgetFromName(TEXT("JournalOverviewGrid"))))
	{
		TestEqual(TEXT("Completed records still create three cards"),Grid->GetChildrenCount(),3);
		for(int32 Index=0;Index<Grid->GetChildrenCount();++Index)
		{
			const auto* Card=Cast<UUserWidget>(Grid->GetChildAt(Index));
			if (TestNotNull(TEXT("A completed record has its authored card"), Card))
				TestNull(TEXT("The record card has no retired artwork region"), Card->GetWidgetFromName(TEXT("RecordImageSize")));
		}
		PDInventoryControlsTests::Capture(Slate,TEXT("Journal-Cards-NoArtwork.png"),FVector2D(1920,1080));
	}
	for(const auto& Record:UPDJournalViewModel::BuildCompleted(Completed,Quests,nullptr))
	{
		Journal->OpenRecord(Record.Id);
		TestNull(TEXT("The journal story has no retired artwork region"), Journal->GetWidgetFromName(TEXT("JournalStoryImageSize")));
		PDInventoryControlsTests::Capture(Slate,*FString::Printf(TEXT("Journal-%s.png"),*Record.Id.ToString()),FVector2D(1920,1080));
	}
	Journal->ActivateWidget();

	auto* Duration = FindFProperty<FFloatProperty>(Class, TEXT("EntranceSeconds"));
	auto* Offset = FindFProperty<FStructProperty>(Class, TEXT("EntranceOffset"));
	if (!TestNotNull(TEXT("Editable entrance duration"), Duration)
		|| !TestNotNull(TEXT("Editable entrance offset"), Offset)) return false;
	const float AuthoredOpacity = Pages->GetRenderOpacity();
	const FVector2D AuthoredTranslation = Pages->GetRenderTransform().Translation;
	const FVector2D EditedOffset(3, 20);
	Duration->SetPropertyValue_InContainer(Journal, .4f);
	*Offset->ContainerPtrToValuePtr<FVector2D>(Journal) = EditedOffset;
	(Journal->* &FJournalAppearanceAccess::NativeTick)(FGeometry(), .2f);
	TestTrue(TEXT("Edited timing controls the entrance fade"), FMath::IsNearlyEqual(Pages->GetRenderOpacity(), AuthoredOpacity * .5f));
	TestTrue(TEXT("Edited offset retains the authored position"), Pages->GetRenderTransform().Translation.Equals(AuthoredTranslation + EditedOffset * .25, .001));
	return true;
}
#endif
