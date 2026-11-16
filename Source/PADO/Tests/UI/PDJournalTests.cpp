#if WITH_DEV_AUTOMATION_TESTS
#include "UI/Journal/PDJournalWidget.h"
#include "UI/Common/PDButtonBase.h"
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
	UClass* Class = UPDJournalWidget::GetPresentationClass();
	if (!TestNotNull(TEXT("Existing journal WBP is the presentation class"), Class)) return false;
	auto* Journal = CreateWidget<UPDJournalWidget>(Controller, Class);
	Journal->AddToRoot();
	ON_SCOPE_EXIT { Journal->RemoveFromRoot(); };
	const auto Slate = Journal->TakeWidget();
	auto* Image = Cast<UImage>(Journal->GetWidgetFromName(TEXT("JournalStoryImage")));
	auto* Title = Cast<UCommonTextBlock>(Journal->GetWidgetFromName(TEXT("CompletionTitle")));
	auto* Pages = Journal->GetWidgetFromName(TEXT("JournalPages"));
	if (!TestNotNull(TEXT("Authored story image"), Image)
		|| !TestNotNull(TEXT("Completion title"), Title)
		|| !TestNotNull(TEXT("Authored pages"), Pages)) return false;
	FSlateBrush EditedBrush = Image->GetBrush();
	TestNotNull(TEXT("Artwork is saved in the WBP"), EditedBrush.GetResourceObject());
	EditedBrush.TintColor = FSlateColor(FLinearColor(.23f, .61f, .41f));
	Image->SetBrush(EditedBrush);
	FPDJournalEntry Entry;
	Entry.Title = FText::FromString(TEXT("의뢰 완료"));
	Journal->PresentCompletion(Entry, nullptr);
	TestTrue(TEXT("Record refresh preserves an edited artwork brush"), Image->GetBrush() == EditedBrush);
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
			const auto* Picture=Card?Card->GetWidgetFromName(TEXT("RecordImageSize")):nullptr;
			TestTrue(TEXT("Record cards leave no representative-picture area"),Picture && Picture->GetVisibility()==ESlateVisibility::Collapsed);
		}
		PDInventoryControlsTests::Capture(Slate,TEXT("Journal-Cards-NoArtwork.png"),FVector2D(1920,1080));
	}
	for(const auto& Record:UPDJournalViewModel::BuildCompleted(Completed,Quests,nullptr))
	{
		Journal->OpenRecord(Record.Id);
		TestTrue(TEXT("Story artwork stays collapsed when switching records"),Image->GetVisibility()==ESlateVisibility::Collapsed);
		const auto* ImageBounds=Journal->GetWidgetFromName(TEXT("JournalStoryImageSize"));
		TestTrue(TEXT("Story image leaves no layout gap"),ImageBounds && ImageBounds->GetVisibility()==ESlateVisibility::Collapsed);
		TestTrue(TEXT("Artwork switches preserve edited tint and dimensions"),Image->GetBrush().TintColor==EditedBrush.TintColor && Image->GetBrush().ImageSize==EditedBrush.ImageSize);
		PDInventoryControlsTests::Capture(Slate,*FString::Printf(TEXT("Journal-%s.png"),*Record.Id.ToString()),FVector2D(1920,1080));
	}
	PDQuestPresentation::SetArtwork(*Image,nullptr,EditedBrush);
	TestTrue(TEXT("A record without artwork restores the saved atlas UV"),Image->GetBrush().GetResourceObject()==EditedBrush.GetResourceObject() && FBox2f(Image->GetBrush().GetUVRegion())==FBox2f(EditedBrush.GetUVRegion()));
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
