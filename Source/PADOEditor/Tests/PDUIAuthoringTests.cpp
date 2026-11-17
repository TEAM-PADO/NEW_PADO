// Copyright PADO. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/PDUIAuthoringLibrary.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/UserWidget.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIAuthoringGuidTest,"PADO.UI.Authoring.SourceIdentities",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDUIAuthoringGuidTest::RunTest(const FString&)
{
	auto* Blueprint=NewObject<UWidgetBlueprint>();Blueprint->WidgetTree=NewObject<UWidgetTree>(Blueprint);
	auto* Root=Blueprint->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),TEXT("Root"));Blueprint->WidgetTree->RootWidget=Root;
	auto* Animation=NewObject<UWidgetAnimation>(Blueprint,TEXT("ScreenEnter"));Blueprint->Animations.Add(Animation);
	const FGuid Identity=FGuid::NewGuid();Blueprint->WidgetVariableNameToGuidMap.Add(Root->GetFName(),Identity);
	auto* Detached=Blueprint->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),TEXT("Detached"));
	auto* SlotContent=Blueprint->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),TEXT("SlotContent"));
	Blueprint->WidgetTree->SetContentForSlot(TEXT("Content"),SlotContent);
	const FGuid SlotIdentity=FGuid::NewGuid();Blueprint->WidgetVariableNameToGuidMap.Add(SlotContent->GetFName(),SlotIdentity);
	Blueprint->WidgetVariableNameToGuidMap.Add(TEXT("RemovedScaleBox"),FGuid::NewGuid());
	TestEqual(TEXT("Read-only validation detects missing animation, stale GUID and detached source"),UPDUIAuthoringLibrary::ValidateSourceGuids(Blueprint),3);
	TestTrue(TEXT("Read-only validation keeps existing source identities"),Blueprint->WidgetVariableNameToGuidMap.FindChecked(Root->GetFName())==Identity);
	UPDUIAuthoringLibrary::ValidateSourceGuids(Blueprint,true);
	TestEqual(TEXT("Repaired source has no metadata errors"),UPDUIAuthoringLibrary::ValidateSourceGuids(Blueprint),0);
	TestTrue(TEXT("Repair preserves the original widget rename identity"),Blueprint->WidgetVariableNameToGuidMap.FindChecked(Root->GetFName())==Identity);
	TestTrue(TEXT("Animations remain available to generated bindings"),Blueprint->WidgetVariableNameToGuidMap.Contains(Animation->GetFName()));
	TestTrue(TEXT("Named-slot content retains its identity"),Blueprint->WidgetVariableNameToGuidMap.FindChecked(SlotContent->GetFName())==SlotIdentity);
	TestTrue(TEXT("Detached source cannot leave a ghost entry after reloading"),Detached->GetOuter()!=Blueprint->WidgetTree);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIAuthoringCoordinatesTest,"PADO.UI.Authoring.ScreenCoordinates",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDUIAuthoringCoordinatesTest::RunTest(const FString&)
{
	for (const TCHAR* Relative : {TEXT("FrontEnd/WBP_FrontEnd"),TEXT("Settings/WBP_Settings"),TEXT("Station/WBP_StationHub"),
		TEXT("Station/WBP_StationPreparationView"),TEXT("Station/WBP_StationDepartureView"),TEXT("Map/WBP_MapScreen"),
		TEXT("NPC/WBP_NPCShell"),TEXT("NPC/WBP_NPCShell_Station"),TEXT("Inventory/WBP_InventoryScreen"),
		TEXT("Raid/WBP_RaidHUD"),TEXT("Raid/WBP_RaidResult"),TEXT("Journal/WBP_JournalLayout"),
		TEXT("Loading/WBP_LoadingScreen"),TEXT("Raid/WBP_RaidLoading")})
	{
		const FString Path=FString(TEXT("/Game/PADO/UI/"))+Relative;
		auto* Blueprint=LoadObject<UWidgetBlueprint>(nullptr,*(Path+TEXT(".")+FPaths::GetCleanFilename(Path)));
		if (!TestNotNull(Path,Blueprint) || !TestNotNull(TEXT("Compiled screen class"),Blueprint->GeneratedClass.Get())) continue;
		const auto* Defaults=Blueprint->GeneratedClass->GetDefaultObject<UUserWidget>();
		TestTrue(Path+TEXT(" previews in 1920x1080 local units"),Defaults->DesignTimeSize.Equals(FVector2D(1920,1080)));
		TestEqual(Path+TEXT(" has an explicit designer size"),int32(Defaults->DesignSizeMode),int32(EDesignPreviewSizeMode::Custom));
		TestNotNull(Path+TEXT(" places screen edges under a root Canvas"),Cast<UCanvasPanel>(Blueprint->WidgetTree->RootWidget));
		TestEqual(Path+TEXT(" has valid source widget and animation identities"),UPDUIAuthoringLibrary::ValidateSourceGuids(Blueprint),0);
	}
	return true;
}
#endif
