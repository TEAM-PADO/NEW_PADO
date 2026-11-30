#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/Raid/PDRaidResultWidget.h"
#include "UI/Raid/PDRaidEndWidget.h"
#include "UI/PDUISettings.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "Components/CanvasPanel.h"
#include "Components/ScrollBox.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidResultSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "CommonTextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/Border.h"
#include "Animation/WidgetAnimation.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UObject/UnrealType.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size); }
struct FResultMotionAccess : UPDRaidResultWidget { using UUserWidget::TickActionsAndAnimation; };

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidEndWidgetTest, "PADO.UI.RaidResult.EndScreens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidEndWidgetTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	ON_SCOPE_EXIT
	{
		UWorld* World = Instance->GetWorld();
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	const auto* Settings = GetDefault<UPDUISettings>();
	const auto Instantiate = [&](const TSoftClassPtr<UPDRaidEndWidget>& Ref)
	{
		const auto Class = Ref.LoadSynchronous();
		return Class ? CreateWidget<UPDRaidEndWidget>(Instance, Class) : nullptr;
	};
	auto* Outcome = Instantiate(Settings->RaidOutcomeClass);
	auto* Spectator = Instantiate(Settings->RaidSpectatorClass);
	auto* Debrief = Instantiate(Settings->RaidDebriefClass);
	if (!TestNotNull(TEXT("Authored outcome"), Outcome) || !TestNotNull(TEXT("Authored spectator"), Spectator)
		|| !TestNotNull(TEXT("Authored debrief"), Debrief)) return false;
	const auto SeekEntrance = [this](UPDRaidEndWidget* Widget, float Time)
	{
		const auto* Property = FindFProperty<FObjectPropertyBase>(Widget->GetClass(), TEXT("ScreenEnter"));
		auto* Animation = Property ? Cast<UWidgetAnimation>(Property->GetObjectPropertyValue_InContainer(Widget)) : nullptr;
		if (!TestNotNull(TEXT("Saved entrance timeline"), Animation)) return false;
		Widget->FlushAnimations();
		Widget->SetAnimationCurrentTime(Animation, Time);
		(Widget->* &FResultMotionAccess::TickActionsAndAnimation)(0.f);
		Widget->FlushAnimations();
		return true;
	};

	FPDRaidResultPresentation Result;
	Result.RaidId = FGuid::NewGuid();
	Result.SurvivalSeconds = 462.f;
	Result.KillCount = 3;
	Result.bHasKillCount = true;
	Result.RegionId = TEXT("Region_Next");
	const auto MakeItem = [](const TCHAR* Id, int32 Quantity)
	{
		FPDRaidResultItem Item;
		Item.InstanceId = FGuid::NewGuid();
		Item.ItemId = FGameplayTag::RequestGameplayTag(FName(Id));
		Item.Quantity = Quantity;
		return Item;
	};
	Result.ReturnedItems = { MakeItem(TEXT("Item.Id.Material.CoreFragment"), 1) };
	Result.ReturnedItemCount = 1;
	Result.LostItems = { MakeItem(TEXT("Item.Id.Consumable.Heal"), 2), MakeItem(TEXT("Item.Id.Ammo.Rifle.Basic"), 15) };
	Result.LostItemCount = 17;
	Outcome->Setup(EPDRaidEndScreen::Outcome, Result.RaidId, false);
	const auto OutcomeSlate = Outcome->TakeWidget();
	Outcome->ActivateWidget();
	Outcome->HandleResultChanged(Result);
	TestNotNull(TEXT("Outcome binds its action"), Outcome->ActionButton.Get());
	TestNotNull(TEXT("Outcome binds its stats"), Outcome->StatsText.Get());
	if (Outcome->StatsText) TestTrue(TEXT("Outcome displays survival time at death"), Outcome->StatsText->GetText().ToString().Contains(TEXT("07:42")));
	TestNull(TEXT("Outcome has no debrief grid"), Outcome->ReturnedGrid.Get());
	TestNull(TEXT("Outcome has no old transition"), Outcome->GetWidgetFromName(TEXT("OutcomeTransition")));
	SeekEntrance(Outcome, .43f);
	PDInventoryControlsTests::Capture(OutcomeSlate, TEXT("RaidEnd-Outcome.png"), FVector2D(1920, 1080));
	Outcome->DeactivateWidget();

	Spectator->Setup(EPDRaidEndScreen::Spectator, Result.RaidId, false);
	const auto SpectatorSlate = Spectator->TakeWidget();
	Spectator->ActivateWidget();
	TestNotNull(TEXT("Spectator has a target label"), Spectator->SpectatorName.Get());
	TestNotNull(TEXT("Spectator has a status label"), Spectator->SpectatorStatus.Get());
	TestNull(TEXT("Spectator has no modal action"), Spectator->ActionButton.Get());
	Spectator->bWaitingForFinisher = true;
	Spectator->RefreshSpectator();
	if (Spectator->SpectatorStatus)
	{
		TestEqual(TEXT("No target does not clear the waiting view"), Spectator->SpectatorStatus->GetText().ToString(),
			FString(TEXT("마지막 대원의 결과 확인 대기")));
	}
	SeekEntrance(Spectator, .28f);
	PDInventoryControlsTests::Capture(SpectatorSlate, TEXT("RaidEnd-Spectator.png"), FVector2D(1920, 1080));
	Spectator->DeactivateWidget();

	Debrief->Setup(EPDRaidEndScreen::Debrief, Result.RaidId, false);
	const auto DebriefSlate = Debrief->TakeWidget();
	Debrief->ActivateWidget();
	TestNotNull(TEXT("Debrief has a completion action"), Debrief->ActionButton.Get());
	TestNotNull(TEXT("Debrief has a party record"), Debrief->PartyText.Get());
	auto* Returned = Debrief->ReturnedGrid.Get();
	auto* Lost = Cast<UUniformGridPanel>(Debrief->GetWidgetFromName(TEXT("LostGrid")));
	auto* ReturnedSection = Debrief->GetWidgetFromName(TEXT("ReturnedSection"));
	auto* LostSection = Debrief->GetWidgetFromName(TEXT("LostSection"));
	auto* Empty = Cast<UCommonTextBlock>(Debrief->GetWidgetFromName(TEXT("EmptyItemsText")));
	auto* HeadingText = Cast<UCommonTextBlock>(Debrief->GetWidgetFromName(TEXT("ReturnedHeading")));
	auto* PartyRecords = Debrief->GetWidgetFromName(TEXT("PartyRecords"));
	if (!TestNotNull(TEXT("Returned grid"), Returned) || !TestNotNull(TEXT("Lost grid"), Lost)
		|| !TestNotNull(TEXT("Returned section"), ReturnedSection) || !TestNotNull(TEXT("Lost section"), LostSection)
		|| !TestNotNull(TEXT("Empty status"), Empty) || !TestNotNull(TEXT("Returned heading"), HeadingText)
		|| !TestNotNull(TEXT("Party records"), PartyRecords)) return false;
	TestNull(TEXT("The debrief has no separate item totals"), Debrief->GetWidgetFromName(TEXT("CargoText")));
	TestNull(TEXT("The outcome replaces the generic end title"), Debrief->GetWidgetFromName(TEXT("DebriefTitle")));
	TestNull(TEXT("The local outcome has no duplicate qualifier"), Debrief->GetWidgetFromName(TEXT("PersonalLabel")));
	TestFalse(TEXT("Receiving an unknown result does not report an empty inventory"), Empty->IsVisible());
	TestFalse(TEXT("Cargo sections wait for the confirmed result"), ReturnedSection->IsVisible() || LostSection->IsVisible());
	TestTrue(TEXT("Unreceived statistics use a dash"), Debrief->StatsText && Debrief->StatsText->GetText().ToString().Contains(TEXT("—")));
	auto* Results = Instance->GetSubsystem<UPDRaidResultSubsystem>();
	if (!TestNotNull(TEXT("Client result subscription"), Results)) return false;
	Results->PublishConfirmedResult(Result);
	TestTrue(TEXT("Both item categories appear when present"), ReturnedSection->IsVisible() && LostSection->IsVisible());
	TestFalse(TEXT("A populated debrief hides the empty message"), Empty->IsVisible());
	TestEqual(TEXT("Death labels the items kept"), HeadingText->GetText().ToString(), FString(TEXT("보존한 물품")));
	TestEqual(TEXT("Returned records populate one slot per stack"), Returned->GetChildrenCount(), Result.ReturnedItems.Num());
	TestEqual(TEXT("Loss records populate one slot per stack"), Lost->GetChildrenCount(), Result.LostItems.Num());
	const auto GetTile = [](const UUniformGridPanel& Grid, int32 Index)
	{
		auto* Cell = Grid.GetChildAt(Index);
		return Cell ? Cast<UPDInventoryItemWidget>(PDUIAuthored::FindDescendant(*Cell, TEXT("Item_Returned"))) : nullptr;
	};
	const auto CheckStack = [&](const UUniformGridPanel& Grid, int32 Index, const FPDRaidResultItem& Expected)
	{
		auto* Tile = GetTile(Grid, Index);
		if (!TestNotNull(TEXT("Shared inventory result slot"), Tile)) return;
		TestEqual(TEXT("The tile uses the authored inventory class"), Tile->GetClass()->GetFName(), FName(TEXT("WBP_InventoryItem_C")));
		TestEqual(TEXT("Each slot keeps the original result instance"), Tile->GetItem().InstanceId, Expected.InstanceId);
		TestEqual(TEXT("Each slot keeps the original item type"), Tile->GetItem().ItemId, Expected.ItemId);
		if (auto* Count = Cast<UTextBlock>(Tile->GetWidgetFromName(TEXT("Text_Count"))))
		{
			TestEqual(TEXT("Only stacked cargo shows a quantity"), Count->IsVisible(), Expected.Quantity > 1);
			if (Expected.Quantity > 1) TestEqual(TEXT("Stack size is displayed within its tile"), Count->GetText().ToString(), FText::AsNumber(Expected.Quantity).ToString());
		}
		else AddError(TEXT("The inventory slot is missing its stack label"));
	};
	CheckStack(*Returned, 0, Result.ReturnedItems[0]);
	CheckStack(*Lost, 0, Result.LostItems[0]);
	CheckStack(*Lost, 1, Result.LostItems[1]);
	TestNull(TEXT("Debrief has no item name label"), Debrief->GetWidgetFromName(TEXT("Text_ReturnedName")));
	TestNull(TEXT("Debrief uses a standalone designer layout"), Debrief->GetWidgetFromName(TEXT("LoadingSurface")));
	auto* Shade = Debrief->GetWidgetFromName(TEXT("BackdropFade"));
	auto* Heading = Debrief->GetWidgetFromName(TEXT("DebriefHeading"));
	auto* Records = Debrief->GetWidgetFromName(TEXT("PersonalRecords"));
	if (TestNotNull(TEXT("Authored backdrop fade"), Shade) && Heading && Records && SeekEntrance(Debrief, .04f))
	{
		const float EarlyShade = Shade->GetRenderOpacity();
		TestTrue(FString::Printf(TEXT("The raid scene remains visible at the start, opacity %.2f"), EarlyShade), EarlyShade < .25f);
		TestTrue(FString::Printf(TEXT("The heading starts after the scene begins to darken, opacity %.3f"), Heading->GetRenderOpacity()), Heading->GetRenderOpacity() < .05f);
		SeekEntrance(Debrief, .24f);
		const float MidShade = Shade->GetRenderOpacity();
		TestTrue(FString::Printf(TEXT("The scene darkens progressively, opacity %.2f"), MidShade), MidShade > EarlyShade + .2f);
		const float HeadingOpacity = Heading->GetRenderOpacity();
		const float RecordsOpacity = Records->GetRenderOpacity();
		TestTrue(FString::Printf(TEXT("The heading arrives before the stats, opacity %.2f versus %.2f"), HeadingOpacity, RecordsOpacity),
			HeadingOpacity > RecordsOpacity + .2f);
		SeekEntrance(Debrief, .57f);
		TestTrue(TEXT("The panel, heading and stats finish the reveal"),
			Shade->GetRenderOpacity() > .99f && Heading->GetRenderOpacity() > .99f && Records->GetRenderOpacity() > .99f);
	}
	TestFalse(TEXT("The solo result omits party records"), PartyRecords->IsVisible());
	TestTrue(TEXT("The solo debrief renders"), PDInventoryControlsTests::Capture(DebriefSlate, TEXT("RaidEnd-Debrief.png"), FVector2D(1920, 1080)));

	const auto* ButtonText = FindFProperty<FTextProperty>(UPDButtonBase::StaticClass(), TEXT("ButtonText"));
	if (ButtonText && Debrief->ActionButton)
	{
		const auto GetActionLabel = [&] { return ButtonText->GetPropertyValue_InContainer(Debrief->ActionButton).ToString(); };
		TestEqual(TEXT("Solo debrief names the destination"), GetActionLabel(), FString(TEXT("정거장으로 복귀")));
		UWorld* World = Instance->GetWorld();
		auto* RaidState = World->SpawnActor<APDRaidGameState>();
		World->SetGameState(RaidState);
		auto* Controller = World->SpawnActor<APlayerController>();
		auto* Local = NewObject<ULocalPlayer>(GEngine);
		Local->PlayerController = Controller;
		Controller->Player = Local;
		Controller->SetAsLocalPlayerController();
		if (!Local->GetPlayerController(World)) World->AddController(Controller);
		Debrief->SetOwningPlayer(Controller);
		if (!TestTrue(TEXT("The debrief resolves the local controller in this world"), Debrief->GetOwningPlayer() == Controller)) return false;
		const auto* ParticipantsProperty = FindFProperty<FArrayProperty>(APDRaidGameState::StaticClass(), TEXT("RaidParticipants"));
		auto& Participants = *ParticipantsProperty->ContainerPtrToValuePtr<TArray<FPDRaidParticipant>>(RaidState);
		auto* Self = World->SpawnActor<APlayerState>();
		Self->SetPlayerName(TEXT("LocalTester"));
		Controller->PlayerState = Self;
		auto* Peer = World->SpawnActor<APlayerState>();
		Peer->SetPlayerName(TEXT("PeerTester"));
		for (auto* Member : { Self, Peer })
		{
			auto& Participant = Participants.AddDefaulted_GetRef();
			Participant.PlayerState = Member;
			Participant.State = EPDRaidParticipantState::Extracted;
		}
		Debrief->RefreshParty();
		TestEqual(TEXT("Party debrief confirms readiness"), GetActionLabel(), FString(TEXT("복귀 준비 완료")));
		TestTrue(TEXT("Multiplayer shows party records"), PartyRecords->IsVisible());
		const FString Party = Debrief->PartyText->GetText().ToString();
		TestTrue(TEXT("Party records include the other player's result"), Party.Contains(TEXT("PeerTester")) && Party.Contains(TEXT("탈출")));
		TestFalse(TEXT("The local result has no duplicate party row"), Party.Contains(TEXT("LocalTester")) || Party.Contains(TEXT("나")) || Party.Contains(TEXT("\n")));
		Debrief->bConfirmed = true;
		Debrief->RefreshParty();
		TestEqual(TEXT("A ready party member sees the waiting state"), GetActionLabel(), FString(TEXT("파티원 대기 중")));
		TestFalse(TEXT("Party confirmation remains disabled after it is sent"), Debrief->ActionButton->GetIsEnabled());
		Debrief->bConfirmed = false;
		Participants.SetNum(1);
		Debrief->RefreshParty();
		TestFalse(TEXT("A one-person roster hides the party panel"), PartyRecords->IsVisible());
	}
	const auto ShowNewResult = [&](FPDRaidResultPresentation& Next)
	{
		Next.RaidId = FGuid::NewGuid();
		Debrief->DeactivateWidget();
		Debrief->Setup(EPDRaidEndScreen::Debrief, Next.RaidId, Next.bExtracted);
		Debrief->ActivateWidget();
		Results->PublishConfirmedResult(Next);
		SeekEntrance(Debrief, .57f);
	};
	FPDRaidResultPresentation Next;
	Next.bExtracted = true;
	Next.ReturnedItems = Result.ReturnedItems;
	Next.ReturnedItemCount = 1;
	ShowNewResult(Next);
	TestTrue(TEXT("Extraction displays just the returned category"), ReturnedSection->IsVisible() && !LostSection->IsVisible() && !Empty->IsVisible());
	TestEqual(TEXT("Extraction names the recovered items"), HeadingText->GetText().ToString(), FString(TEXT("가져온 물품")));
	Next.bExtracted = false;
	Next.ReturnedItems.Reset();
	Next.ReturnedItemCount = 0;
	Next.LostItems = Result.LostItems;
	Next.LostItemCount = Result.LostItemCount;
	ShowNewResult(Next);
	TestTrue(TEXT("Loss-only results use one category"), LostSection->IsVisible() && !ReturnedSection->IsVisible() && !Empty->IsVisible());
	Next.LostItems.Reset();
	Next.LostItemCount = 0;
	ShowNewResult(Next);
	TestTrue(TEXT("Confirmed empty cargo produces one empty state"), Empty->IsVisible() && !ReturnedSection->IsVisible() && !LostSection->IsVisible());
	TestEqual(TEXT("Empty cargo clears both previous grids"), Returned->GetChildrenCount() + Lost->GetChildrenCount(), 0);

	if (FApp::CanEverRender())
	{
		const auto* Bag = GetDefault<UPDInventoryUISettings>()->MainPresentation.LoadSynchronous();
		if (!TestNotNull(TEXT("Main inventory slot design"), Bag)) return false;
		const float PaintSize = Bag->GetItemPaintSize(Bag->CellSize);
		for (int32 Index = 0; Index < 45; ++Index)
		{
			Next.ReturnedItems.Add(MakeItem(TEXT("Item.Id.Material.CoreFragment"), 1));
			Next.LostItems.Add(MakeItem(TEXT("Item.Id.Consumable.Heal"), 2));
		}
		Next.ReturnedItemCount = 45;
		Next.LostItemCount = 90;
		ShowNewResult(Next);
		for (const FIntPoint Size : {FIntPoint(1920,1080), FIntPoint(1280,720)})
		{
			const FString Name = FString::Printf(TEXT("RaidEnd-Debrief-Overflow-%dx%d.png"), Size.X, Size.Y);
			if (!TestTrue(TEXT("The large debrief renders"), PDInventoryControlsTests::Capture(DebriefSlate, *Name, FVector2D(Size)))) return false;
			for (auto* Grid : {Returned, Lost})
			{
				TestEqual(TEXT("Overflow keeps every stack"), Grid->GetChildrenCount(), 45);
				const auto* First = GetTile(*Grid, 0);
				const auto* Second = GetTile(*Grid, 1);
				if (!TestNotNull(TEXT("First painted tile"), First) || !TestNotNull(TEXT("Second painted tile"), Second)) return false;
				const FGeometry& FirstGeo = First->GetCachedGeometry();
				const FVector2D TileSize = FirstGeo.GetLocalSize();
				TestTrue(FString::Printf(TEXT("%s at %d: tile %.1fx%.1f matches inventory %.1f"), *Grid->GetName(), Size.X,
					TileSize.X, TileSize.Y, PaintSize), TileSize.Equals(FVector2D(PaintSize), .5f));
				const FVector2D NextOrigin = FirstGeo.AbsoluteToLocal(Second->GetCachedGeometry().GetAbsolutePosition());
				TestTrue(FString::Printf(TEXT("%s at %d: neighboring slots are one bag pitch %.1f apart (%.1f, %.1f)"),
					*Grid->GetName(), Size.X, Bag->CellSize, NextOrigin.X, NextOrigin.Y),
					NextOrigin.Equals(FVector2D(Bag->CellSize, 0.f), .5f));
				const auto* Scroll = Cast<UScrollBox>(Debrief->GetWidgetFromName(Grid == Returned ? TEXT("ReturnedItemsScroll") : TEXT("LostItemsScroll")));
				if (!TestNotNull(TEXT("The item group has an independent scroll area"), Scroll)) return false;
				TestTrue(TEXT("Overflow can be scrolled"), Scroll->GetScrollOffsetOfEnd() > 0.f);
			}
		}
	}
	Debrief->DeactivateWidget();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidResultPresentationTimingTest, "PADO.UI.RaidResult.PresentationTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidResultPresentationTimingTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	ON_SCOPE_EXIT
	{
		UWorld* World = Instance->GetWorld();
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	auto Class = UPDRaidResultWidget::GetPresentationClass();
	if (TestNotNull(TEXT("Authored result class"), Class.Get()))
	{
		auto* Widget = CreateWidget<UPDRaidResultWidget>(Instance, Class);
		Widget->AddToRoot();
		ON_SCOPE_EXIT { Widget->RemoveFromRoot(); };
		const auto Slate = Widget->TakeWidget();
		if (!TestNotNull(TEXT("Saved outcome timeline"), Widget->OutcomeSweep.Get()) ||
			!TestNotNull(TEXT("Saved details entrance timeline"), Widget->ResultReveal.Get()) ||
			!TestNotNull(TEXT("Saved details exit timeline"), Widget->ResultDismiss.Get())) return false;
		const auto Seek = [&](UWidgetAnimation* Animation, float Time)
		{
			Widget->FlushAnimations();
			Widget->SetAnimationCurrentTime(Animation, Time);
			(Widget->* &FResultMotionAccess::TickActionsAndAnimation)(0.f);
			Widget->FlushAnimations();
		};
		TestEqual(TEXT("Result uses the saved root instead of generating fixed panels"),Widget->GetRootWidget()->GetFName(),FName(TEXT("ResultHost")));
		const auto SavedFont=Widget->DetailsTitle->GetFont();
		auto EditedFont=SavedFont;EditedFont.Size=37;
		Widget->DetailsTitle->SetFont(EditedFont);
		const FSlateColor EditedColor(FLinearColor(.23f,.61f,.41f));Widget->SuccessTitleColor=EditedColor;
		Widget->DisplayedResult.RaidId=FGuid::NewGuid();Widget->DisplayedResult.bExtracted=true;
		Widget->DisplayedResult.SurvivalSeconds=125;Widget->DisplayedResult.bHasKillCount=true;Widget->DisplayedResult.KillCount=3;
		for(int32 Index=0;Index<25;++Index){auto& Item=Widget->DisplayedResult.ReturnedItems.AddDefaulted_GetRef();Item.ItemId=FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));Item.Quantity=3;}
		Widget->Setup(true,true,false);Widget->RefreshReturnedItems();
		TestEqual(TEXT("Data refresh preserves edited title font"),Widget->DetailsTitle->GetFont().Size,37.f);
		TestTrue(TEXT("Result state uses its editable success palette"),Widget->DetailsTitle->GetColorAndOpacity()==EditedColor);
		TestEqual(TEXT("All returned records are represented"),Widget->ReturnedGrid->GetChildrenCount(),25);
		TestTrue(TEXT("Actual survival and kill values reach the view"),Widget->DetailsStats->GetText().ToString().Contains(TEXT("02:05")) && Widget->DetailsStats->GetText().ToString().Contains(TEXT("3")));
		Widget->DetailsTitle->SetFont(SavedFont);Widget->SuccessTitleColor=Class->GetDefaultObject<UPDRaidResultWidget>()->SuccessTitleColor;
		for (bool bSuccess : {true, false})
		{
			Widget->Setup(bSuccess, true);
			Widget->DisplayedResult.bExtracted=bSuccess;Widget->RefreshReturnedItems();
			TestTrue(TEXT("Switching outcome refreshes the saved title palette"),Widget->DetailsTitle->GetColorAndOpacity()==(bSuccess?Widget->SuccessTitleColor:Widget->FailureTitleColor));
			TestTrue(TEXT("First response is the outcome banner"), Widget->bShowingTransition && Widget->TransitionRoot->IsVisible());
			TestFalse(TEXT("Card stays hidden during the brief transition"), Widget->DetailsRoot->IsVisible());
			Seek(Widget->OutcomeSweep,.08f);
			const float EarlyScale=Widget->TransitionBars[0]->GetRenderTransform().Scale.X;
			Seek(Widget->OutcomeSweep,.32f);
			TestTrue(TEXT("The saved timeline animates the band width"),Widget->TransitionBars[0]->GetRenderTransform().Scale.X>EarlyScale+.1f);
			PDInventoryControlsTests::Capture(Slate,bSuccess?TEXT("Result-Success-Banner.png"):TEXT("Result-Failure-Banner.png"),FVector2D(1920,1080));
			Widget->HandleContinue();
			TestFalse(TEXT("Input cannot confirm through the transition"), Widget->bResultConfirmed);
			const float Duration = Widget->OutcomeDuration();
			Widget->AdvanceOutcomeTransition(Duration * .75f);
			TestTrue(TEXT("Banner stays until its authored duration"), Widget->bShowingTransition);
			Widget->AdvanceOutcomeTransition(Duration * .25f + .01f);
			TestTrue(TEXT("The authored transition ends at the confirmation card"), !Widget->bShowingTransition && Widget->DetailsRoot->IsVisible());
			Seek(Widget->ResultReveal,.08f);
			const float EarlyOpacity=Widget->DetailsRoot->GetRenderOpacity();
			Seek(Widget->ResultReveal,.249f);
			TestTrue(TEXT("The saved timeline fades in the statistics page"),Widget->DetailsRoot->GetRenderOpacity()>EarlyOpacity+.1f);
			PDInventoryControlsTests::Capture(Slate,bSuccess?TEXT("Result-Success-Details.png"):TEXT("Result-Failure-Details.png"),FVector2D(1920,1080));
			const auto* Backdrop=CastChecked<UBorder>(Widget->GetWidgetFromName(TEXT("DetailsBackdrop")));
			TestTrue(TEXT("The result backdrop covers the full viewport"),Backdrop->GetCachedGeometry().GetLocalSize().Equals(FVector2D(1920,1080),1.f) && Backdrop->GetBrushColor().A==1.f);
			TestEqual(TEXT("The dedicated statistics column receives actual kills"),CastChecked<UCommonTextBlock>(Widget->GetWidgetFromName(TEXT("ResultKillValue")))->GetText().ToString(),FString(TEXT("3")));
			TestTrue(TEXT("Resolved party can explicitly confirm return"), Widget->DetailsContinue && Widget->DetailsContinue->GetIsEnabled());
			Widget->AdvanceOutcomeTransition(20.f);
			TestFalse(TEXT("Card never auto-confirms or auto-closes"), Widget->bResultConfirmed || Widget->bClosing);
			Widget->HandleContinue();
			TestTrue(TEXT("Confirmation remains visible while party is waiting"), Widget->bResultConfirmed && !Widget->bClosing);
			Widget->HandleContinue();
			TestFalse(TEXT("Duplicate confirm does not start a second close"), Widget->bClosing);
		}
		Widget->Setup(false, false);
		Widget->AdvanceOutcomeTransition(Widget->OutcomeDuration() + .01f);
		Widget->HandleContinue();
		TestTrue(TEXT("Failure with teammates still follows the spectating close"), Widget->bResultConfirmed && Widget->bClosing);
		Widget->SetupForStation(true);
		TestFalse(TEXT("Station fallback does not replay the transition"), Widget->bShowingTransition);
		Widget->SetupForLoading(true);
		TestTrue(TEXT("Existing loading surface remains available"),Widget->LoadingRoot && Widget->LoadingRoot->IsVisible());
		TestFalse(TEXT("Loading does not display a duplicate details surface"),Widget->DetailsRoot->IsVisible());
	}
	return true;
}
#endif
