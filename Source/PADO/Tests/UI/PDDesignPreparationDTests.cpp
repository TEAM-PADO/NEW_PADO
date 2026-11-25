// Copyright PADO. All Rights Reserved.
// These EditorContext cases include the editor-only cook collector API.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Tests/PDTestWorldUtils.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Slate/WidgetRenderer.h"
#include "Serialization/BufferArchive.h"
#include "Map/PDMapData.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Loading/PDLoadingScreenWidget.h"
#include "UI/Loading/PDPortalLoadingIndicator.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Raid/PDRaidLoadingWidget.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Save/PDSaveStatusWidget.h"
#include "UI/Station/PDStationHUDWidget.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationPreparationView.h"
#include "UI/Station/PDStationExitVoteWidget.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPDDesignDViewsTest,"PADO.UI.DesignPreparationD",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
void FPDDesignDViewsTest::GetTests(TArray<FString>& Names,TArray<FString>& Commands) const
{
	for (const TCHAR* Name : {TEXT("NativeBindings"),TEXT("SharedPreparation"),TEXT("LoadingAndStatus"),TEXT("MapViewport"),TEXT("MemberPrototype"),TEXT("CookingRoots")})
	{
		Names.Add(Name); Commands.Add(Name);
	}
}
bool FPDDesignDViewsTest::RunTest(const FString& Case)
{
	ICommonInputModule::GetSettings().LoadData();
	FWorldContext* Context=nullptr;
	UWorld* World=PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Authored UI world"),World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	const auto QuietBack=[](UCommonActivatableWidget* Widget)
	{
		FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Widget,false);
	};
	const auto Capture=[&](UUserWidget& Widget,const TCHAR* Name)
	{
		if (!FApp::CanEverRender()) return;
		FWidgetRenderer Renderer(false);
		const auto Slate=Widget.TakeWidget();
		auto* Target=Renderer.DrawWidget(Slate,FVector2D(1600,900));
		if (!TestNotNull(TEXT("Authored UI renders"),Target)) return;
		Renderer.DrawWidget(Target,Slate,FVector2D(1600,900),0.f);
		FBufferArchive Bytes;
		const FString Folder=FPaths::ProjectSavedDir()/TEXT("Automation/DesignPreparationD");
		IFileManager::Get().MakeDirectory(*Folder,true);
		TestTrue(TEXT("Authored UI capture saved"),FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes)&&FFileHelper::SaveArrayToFile(Bytes,*(Folder/Name)));
	};
	if (Case==TEXT("NativeBindings"))
	{
		auto* HUD=CreateWidget<UPDStationHUDWidget>(World);
		const auto HUDSlate=HUD->TakeWidget();
		TestNotNull(TEXT("Native station HUD binds its authored status"),HUD->StatusText.Get());
		TestNotNull(TEXT("Native station HUD binds its authored members"),HUD->MemberList.Get());
		auto* CommonHUD=HUD->GetWidgetFromName(TEXT("CommonHUD"));
		TestTrue(TEXT("Station composes the existing common RaidHUD"),CommonHUD&&CommonHUD->IsA<UPDRaidHUDWidget>());
		auto* Loading=CreateWidget<UPDLoadingScreenWidget>(World); const auto LoadingSlate=Loading->TakeWidget();
		TestNotNull(TEXT("Native travel screen binds its authored title"),Loading->GetWidgetFromName(TEXT("TitleText")));
		TestNotNull(TEXT("Travel screen contains the shared portal indicator"),Cast<UPDPortalLoadingIndicator>(Loading->GetWidgetFromName(TEXT("PortalIndicator"))));
		auto* Raid=CreateWidget<UPDRaidLoadingWidget>(World); const auto RaidSlate=Raid->TakeWidget();
		TestNotNull(TEXT("Native raid wait binds its authored status"),Raid->StatusText.Get());
		TestNotNull(TEXT("Participant wait contains the same portal indicator"),Cast<UPDPortalLoadingIndicator>(Raid->GetWidgetFromName(TEXT("PortalIndicator"))));
		auto* Save=CreateWidget<UPDSaveStatusWidget>(World); const auto SaveSlate=Save->TakeWidget();
		TestTrue(TEXT("Native save status binds authored icon states"),Save->Panel&&Save->StatusIcons);
		TestEqual(TEXT("Save status remains display-only"),Save->GetVisibility(),ESlateVisibility::HitTestInvisible);
		auto* Map=CreateWidget<UPDMapScreenWidget>(World); QuietBack(Map); const auto MapSlate=Map->TakeWidget();
		TestTrue(TEXT("Native map binds simultaneous viewport and quest panel"),Map->BodySwitcher&&Map->QuestPanel&&Map->MapViewport);
		TestNotNull(TEXT("Quest heading is plain text"),Cast<UCommonTextBlock>(Map->GetWidgetFromName(TEXT("Text_QuestHeading"))));
		Capture(*HUD,TEXT("StationHUD.png")); Capture(*Loading,TEXT("Loading.png")); Capture(*Raid,TEXT("RaidLoading.png"));
	}
	else if (Case==TEXT("SharedPreparation"))
	{
		auto* Prep=CreateWidget<UPDStationPrepWidget>(World); QuietBack(Prep); const auto PrepSlate=Prep->TakeWidget();
		auto* Vote=CreateWidget<UPDStationExitVoteWidget>(World); QuietBack(Vote); const auto VoteSlate=Vote->TakeWidget();
		if (!TestTrue(TEXT("Both native hosts own actual child views"),Prep->PreparationView&&Vote->PreparationView)) return false;
		TestTrue(TEXT("Both hosts reuse the same WBP class with separate view instances"),Prep->PreparationView!=Vote->PreparationView&&Prep->PreparationView->GetClass()==Vote->PreparationView->GetClass());
		TestTrue(TEXT("Preparation view is the real child, not a copied helper tree"),Prep->WidgetTree->RootWidget==Prep->PreparationView);
		TestTrue(TEXT("Vote view is the real child"),Vote->WidgetTree->RootWidget==Vote->PreparationView);
		TestEqual(TEXT("Preparation activates its own authored state"),CastChecked<UWidgetSwitcher>(Prep->PreparationView->GetWidgetFromName(TEXT("Switcher_Pages")))->GetActiveWidgetIndex(),0);
		TestEqual(TEXT("Vote activates its own authored state"),CastChecked<UWidgetSwitcher>(Vote->PreparationView->GetWidgetFromName(TEXT("Switcher_Pages")))->GetActiveWidgetIndex(),1);
		TestTrue(TEXT("Ready and vote actions bind to the correct child view"),Prep->ReadyButton&&Prep->MapButton&&Vote->AgreeButton&&Vote->HostVoteButton&&Vote->CloseButton);
		TestNotNull(TEXT("Shared view owns its fixed picker"),Prep->PreparationView->GetWidgetFromName(TEXT("RegionPickerPanel")));
		auto* First=PDUIAuthored::Clone(*Prep->PreparationView,Prep->RegionCardTemplate.Get());
		auto* Second=PDUIAuthored::Clone(*Prep->PreparationView,Prep->RegionCardTemplate.Get());
		Prep->RegionList->AddChildToVerticalBox(First);Prep->RegionList->AddChildToVerticalBox(Second);
		auto* FirstChoice=CastChecked<UPDStationChoiceButton>(PDUIAuthored::FindDescendant(*First,TEXT("RegionChoice")));
		auto* SecondChoice=CastChecked<UPDStationChoiceButton>(PDUIAuthored::FindDescendant(*Second,TEXT("RegionChoice")));
		TestTrue(TEXT("Repeated region rows own independent child buttons"),FirstChoice!=SecondChoice&&FirstChoice!=PDUIAuthored::FindDescendant(*Prep->RegionCardTemplate,TEXT("RegionChoice")));
		FirstChoice->SetIsEnabled(false);SecondChoice->SetIsEnabled(true);
		TestFalse(TEXT("Changing one region cannot overwrite another region"),FirstChoice->GetIsEnabled());
		TStrongObjectPtr<UPDStationPrepWidget> KeepPrep(Prep);
		TStrongObjectPtr<UPDStationExitVoteWidget> KeepVote(Vote);
		CollectGarbage(RF_NoFlags);
		TestTrue(TEXT("Attached copied rows retain their view trees across garbage collection"),IsValid(FirstChoice)&&IsValid(SecondChoice)&&SecondChoice->GetIsEnabled());
		Prep->RegionList->ClearChildren();
		Capture(*Prep,TEXT("Preparation.png")); Capture(*Vote,TEXT("ExitVote.png"));
	}
	else if (Case==TEXT("LoadingAndStatus"))
	{
		auto* Loading=CreateWidget<UPDLoadingScreenWidget>(World);
		Loading->SetDestinationText(FText::FromString(TEXT("destination before construction")));
		const auto LoadingSlate=Loading->TakeWidget();
		auto* Title=CastChecked<UCommonTextBlock>(Loading->GetWidgetFromName(TEXT("TitleText")));
		TestEqual(TEXT("Destination set before construction reaches the WBP"),Title->GetText().ToString(),FString(TEXT("destination before construction")));
		auto Font=Title->GetFont();Font.Size=35;Title->SetFont(Font);
		Loading->SetDestinationText(FText::FromString(TEXT("destination after construction")));
		TestEqual(TEXT("Destination updates keep the authored title instance/font"),Title->GetFont().Size,35.f);
		auto* Raid=CreateWidget<UPDRaidLoadingWidget>(World); const auto RaidSlate=Raid->TakeWidget();
		auto* Status=Raid->StatusText.Get();
		Font=Status->GetFont();Font.Size=29;Status->SetFont(Font);
		Raid->bStartSaveFailed=true;Raid->RefreshStatus();
		TestEqual(TEXT("Raid save failure uses the existing localized message"),Status->GetText().ToString(),UPDStationViewModel::Text(TEXT("Raid.Loading.SaveFailed")).ToString());
		TestEqual(TEXT("Raid state updates preserve authored font"),Status->GetFont().Size,29.f);
		auto* Save=CreateWidget<UPDSaveStatusWidget>(World); const auto SaveSlate=Save->TakeWidget();
		Save->Panel->SetPadding(FMargin(21,13));
		auto* IconBounds=Cast<USizeBox>(Save->GetWidgetFromName(TEXT("IconBounds")));
		if (!TestNotNull(TEXT("Saved WBP owns icon sizing"),IconBounds)) return false;
		IconBounds->SetWidthOverride(54);
		Save->NativeTick(FGeometry::MakeRoot(FVector2D(1600,900),FSlateLayoutTransform()),.1f);
		TestEqual(TEXT("Save polling preserves authored icon size"),IconBounds->GetWidthOverride(),54.f);
		TestTrue(TEXT("Save polling preserves authored padding"),Save->Panel->GetPadding()==FMargin(21,13));
		for (const auto State : {EPDSaveStatus::Saving,EPDSaveStatus::Retrying,EPDSaveStatus::Failed,EPDSaveStatus::Saved})
		{
			Save->ApplyStatus(State,false);
			TestTrue(TEXT("Actual save states show an icon"),Save->Panel->GetVisibility()!=ESlateVisibility::Collapsed);
			TestEqual(TEXT("State changes preserve authored sizing"),IconBounds->GetWidthOverride(),54.f);
			const FString Name=UEnum::GetValueAsString(State).RightChop(FString(TEXT("EPDSaveStatus::")).Len());
			TestEqual(TEXT("Correct authored icon is selected"),Save->StatusIcons->GetActiveWidget()->GetName(),Name+TEXT("Icon"));
		}
		Save->ApplyStatus(EPDSaveStatus::Waiting,false);
		TestEqual(TEXT("Unscheduled save has no corner text or icon"),Save->Panel->GetVisibility(),ESlateVisibility::Collapsed);
		Save->ApplyStatus(EPDSaveStatus::Hidden,false);
		TestEqual(TEXT("Idle indicator is hidden"),Save->Panel->GetVisibility(),ESlateVisibility::Collapsed);
		TestNull(TEXT("Text panel is removed from the real authored tree"),Save->GetWidgetFromName(TEXT("Label")));
	}
	else if (Case==TEXT("MapViewport"))
	{
		auto* Map=CreateWidget<UPDMapScreenWidget>(World); QuietBack(Map); const auto MapSlate=Map->TakeWidget();
		auto* Layout=CastChecked<UCanvasPanelSlot>(Map->BodySwitcher->Slot);
		Layout->SetAnchors(FAnchors(0,0,1,1));
		Layout->SetOffsets(FMargin(70,150,110,130));
		const FGeometry Geometry=FGeometry::MakeRoot(FVector2D(1600,900),FSlateLayoutTransform());
		Map->Viewport->UpdateMapGeometry(Geometry);
		FBox2D Frame;
		TestTrue(TEXT("Common map window resolves through the authored hierarchy"),Map->ResolveCanvasArea(Map->GetWidgetFromName(TEXT("MapWindow")),Geometry,Frame));
		// The authored constrained layout preserves local-unit margins rather than scaling the whole screen.
		TestTrue(TEXT("Map origin follows designer margins inside the common window"),Map->Viewport->ViewOrigin.Equals(Frame.Min+FVector2D(70,150),.01));
		TestTrue(TEXT("Map dimensions follow designer margins inside the common window"),Map->Viewport->ViewSize.Equals(Frame.GetSize()-FVector2D(180,280),.01));
		const auto* Data=LoadObject<UPDMapData>(nullptr,TEXT("/Game/PADO/UI/Map/DA_Map_TestBlockOut.DA_Map_TestBlockOut"));
		if (!TestNotNull(TEXT("Existing map data"),Data)) return false;
		Map->Viewport->SetMap(Data);
		const auto Center=Map->Viewport->ViewOrigin+Map->Viewport->ViewSize*.5;
		TestTrue(TEXT("Map centre follows the actual authored area"),Map->ImageToLocal(FVector2D(Data->ImageSize)*.5).Equals(Center,.01));
		const FVector2D Point=Center+FVector2D(30,20);
		const auto Anchor=Map->LocalToImage(Point);Map->ZoomAt(Point,100);
		TestTrue(TEXT("Zoom anchors the same map point inside a moved viewport"),Map->LocalToImage(Point).Equals(Anchor,.01));
		Map->NativeOnMouseButtonDown(Geometry,FPointerEvent(0,FVector2D(10,40),FVector2D(10,40),{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0,FModifierKeysState()));
		TestFalse(TEXT("Clicking outside the authored area never drags the map"),Map->Viewport->bDragging);
		TestEqual(TEXT("Map remains the visible central page beside quests"),Map->BodySwitcher->GetActiveWidgetIndex(),0);
		Map->ZoomAt(Center,-1);
		const float Zoom=Map->GetZoom();
		Map->NativeOnMouseWheel(Geometry,FPointerEvent(0,Center,Center,{},EKeys::Invalid,2,FModifierKeysState()));
		TestTrue(TEXT("The central map still zooms with quests focused"),Map->GetZoom()>Zoom);
		Capture(*Map,TEXT("MovedMapViewport.png"));
	}
	else if (Case==TEXT("MemberPrototype"))
	{
		auto* HUD=CreateWidget<UPDStationHUDWidget>(World);const auto HUDSlate=HUD->TakeWidget();
		auto* Prototype=HUD->MemberTemplate.Get();
		auto Font=Prototype->GetFont();Font.Size=31;Prototype->SetFont(Font);
		auto* Layout=CastChecked<UVerticalBoxSlot>(Prototype->Slot);Layout->SetPadding(FMargin(3,5,7,11));
		FPDStationMemberView Member;Member.Name=FText::FromString(TEXT("member from existing VM data"));Member.bReady=true;
		PDStationUI::FillMembers(*HUD,*HUD->MemberList,*UPDUITheme::Resolve(HUD),{Member},Prototype,false);
		auto* Row=CastChecked<UCommonTextBlock>(HUD->MemberList->GetChildAt(0));
		TestTrue(TEXT("Member data uses a copy of the authored prototype"),Row!=Prototype&&Row->GetText().ToString().Contains(Member.Name.ToString()));
		TestEqual(TEXT("Member refresh preserves prototype font"),Row->GetFont().Size,31.f);
		TestTrue(TEXT("Member refresh preserves prototype slot"),CastChecked<UVerticalBoxSlot>(Row->Slot)->GetPadding()==Layout->GetPadding());
		PDStationUI::FillMembers(*HUD,*HUD->MemberList,*UPDUITheme::Resolve(HUD),{Member},Prototype,true);
		TestEqual(TEXT("Changing vote state replaces data rows without accumulating widgets"),HUD->MemberList->GetChildrenCount(),1);
	}
	else if (Case==TEXT("CookingRoots"))
	{
		TArray<FName> Packages;TArray<FText> Errors;
		TestTrue(TEXT("Existing cook collector accepts the approved UI registrations"),GetDefault<UPDGameFlowSettings>()->GetCookPackages(Packages,Errors));
		for (const TCHAR* Package : {TEXT("/Game/PADO/UI/Station/WBP_StationHUD"),TEXT("/Game/PADO/UI/Station/WBP_StationPreparationView"),TEXT("/Game/PADO/UI/Station/WBP_StationRegionChoice"),TEXT("/Game/PADO/UI/Loading/WBP_LoadingScreen"),TEXT("/Game/PADO/UI/Raid/WBP_RaidLoading"),TEXT("/Game/PADO/UI/Save/WBP_SaveStatus"),TEXT("/Game/PADO/UI/Map/WBP_MapScreen")})
		{
			TestTrue(FString(TEXT("New UI included in explicit cook roots: "))+Package,Packages.Contains(FName(Package)));
			TestNotNull(TEXT("Approved UI asset loads"),LoadObject<UObject>(nullptr,Package));
		}
	}
	return true;
}
#endif
