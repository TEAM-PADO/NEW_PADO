#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/DataTable.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Map/PDMapData.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceRuntimeState.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUISettings.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "Components/Button.h"
#include "Components/ProgressBar.h"
#include "CommonTextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealClient.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

/** Actual -game viewport/CommonUI smoke with disposable in-memory quest/bag state.
 * Launch Entry with PDFrontEndGameMode: no profile loading, raid travel or save requests. */
class FPDMapStandaloneFlow final : public IAutomationLatentCommand
{
public:
	explicit FPDMapStandaloneFlow(FAutomationTestBase& InTest) : Test(InTest) {}
	virtual bool Update() override
	{
		const double Now=FPlatformTime::Seconds();
		if (!Started) Started=Now;
		if (Now-Started>40.) { Test.AddError(FString::Printf(TEXT("Standalone map timed out at phase %d"),Phase));return true; }
		const FString Folder=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("RaidMapQuest/20261112/Standalone"));
		if (Phase==0)
		{
			auto* World=GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			auto* Controller=World ? World->GetFirstPlayerController() : nullptr;
			if (!Controller || !Controller->GetLocalPlayer()) return false;
			if (!Test.TestTrue(TEXT("Standalone fixture runs in Entry without loading a player profile"),World->GetMapName().Contains(TEXT("Entry")))) return true;
			auto* Source=LoadObject<UPDMapData>(nullptr,TEXT("/Game/PADO/UI/Map/DA_Map_RuinedCity.DA_Map_RuinedCity"));
			if (!Test.TestNotNull(TEXT("Existing city map source"),Source)) return true;
			auto* Map=DuplicateObject<UPDMapData>(Source,World);Map->Level=World;
			GetMutableDefault<UPDUISettings>()->Maps.Add(Map); // Process-local test registration only.
			auto* Raid=World->SpawnActor<APDRaidGameState>();World->SetGameState(Raid);Raid->SetMatchState(MatchState::InProgress);
			if (!Controller->PlayerState) Controller->PlayerState=World->SpawnActor<APlayerState>();
			auto* Inventory=NewObject<UPDInventoryComponent>(Controller->PlayerState);
			Controller->PlayerState->AddInstanceComponent(Inventory);Inventory->RegisterComponent();Bag=Inventory;
			auto* State=FindFProperty<FStructProperty>(UPDInventoryComponent::StaticClass(),TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);
			State->Container=FPDItemContainer(8,0.f);
			auto* Service=NewObject<UPDServiceComponent>(Controller);Controller->AddInstanceComponent(Service);Service->RegisterComponent();
			auto* Runtime=FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(),TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service);
			const auto* Table=Service->GetServiceQuests();
			if (!Test.TestNotNull(TEXT("Existing authored quest definitions"),Table)) return true;
			for (const FName Id : Table->GetRowNames())
				if (const auto* Row=Table->FindRow<FPDServiceQuestData>(Id,TEXT("Standalone map fixture")))
					if (!Row->Materials.IsEmpty()) { Runtime->AcceptedQuests.Add(Id);break; }
			++Runtime->Revision;
			UI=Controller->GetLocalPlayer()->GetSubsystem<UPDUISubsystem>();UI->PlayerControllerChanged(Controller);
			Phase=1;Changed=Now;return false;
		}
		if (Now-Changed<.8) return false;
		if (Phase==1)
		{
			if (!UI->HandleRaidHUDKey(GetDefault<UPDUISettings>()->MapKey)) return false;
			for (TObjectIterator<UPDMapScreenWidget> It;It;++It)
				if (!It->HasAnyFlags(RF_ClassDefaultObject) && It->IsActivated()) { Screen=*It;break; }
			if (!Test.TestTrue(TEXT("Existing HUD map action opens the authored screen"),Screen.IsValid())) return true;
			IFileManager::Get().MakeDirectory(*Folder,true);Phase=2;Changed=Now;return false;
		}
		if (!Screen.IsValid()) return true;
		if (Phase==2)
		{
			auto* List=Screen->GetWidgetFromName(TEXT("QuestList"));
			auto* Header=List ? Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*List,TEXT("QuestToggle"))) : nullptr;
			if (!Test.TestNotNull(TEXT("Actual quest card header"),Header)) return true;
			auto* Native=Cast<UButton>(Header->GetRootWidget());
			if (!Test.TestNotNull(TEXT("CommonUI uses native button click processing"),Native)) return true;
			const float Zoom=Screen->GetZoom();Native->OnClicked.Broadcast();Native->OnClicked.Broadcast();
			Test.TestTrue(TEXT("Repeated CommonUI clicks expand the card and preserve map zoom"),Header->GetSelected() && Screen->GetZoom()==Zoom);
			auto* Count=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*List,TEXT("ObjectiveCount")));
			Test.TestTrue(TEXT("Known empty bag is visibly counted"),Count && Count->GetText().ToString().Contains(TEXT("0")));
			FScreenshotRequest::RequestScreenshot(Folder/TEXT("MapKnownZero.png"),true,false);
			Phase=3;Changed=Now;return false;
		}
		if (Phase==3)
		{
			if (!IFileManager::Get().FileExists(*(Folder/TEXT("MapKnownZero.png")))) return false;
			auto* State=FindFProperty<FStructProperty>(UPDInventoryComponent::StaticClass(),TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Bag.Get());
			State->Container=FPDItemContainer();++State->Revision;Bag->OnInventoryChanged.Broadcast();
			auto* List=Screen->GetWidgetFromName(TEXT("QuestList"));
			auto* Progress=Cast<UProgressBar>(PDUIAuthored::FindDescendant(*List,TEXT("ObjectiveProgress")));
			Test.TestTrue(TEXT("Unready bag hides progress instead of showing zero"),Progress && Progress->GetVisibility()==ESlateVisibility::Collapsed);
			Phase=4;Changed=Now;return false;
		}
		if (Phase==4)
		{
			FScreenshotRequest::RequestScreenshot(Folder/TEXT("MapUnknownCount.png"),true,false);Phase=5;Changed=Now;return false;
		}
		if (!IFileManager::Get().FileExists(*(Folder/TEXT("MapUnknownCount.png")))) return false;
		FSlateApplication::Get().SetKeyboardFocus(Screen->TakeWidget(),EFocusCause::SetDirectly);
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Escape,FModifierKeysState(),0,false,0,0));
		Test.TestFalse(TEXT("Escape closes the actual CommonUI map screen"),Screen->IsActivated());
		return true;
	}
private:
	FAutomationTestBase& Test;
	TWeakObjectPtr<UPDMapScreenWidget> Screen;
	TWeakObjectPtr<UPDInventoryComponent> Bag;
	TWeakObjectPtr<UPDUISubsystem> UI;
	double Started=0,Changed=0;
	int32 Phase=0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapStandaloneViewTest,"PADO.UI.Map.StandaloneView",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDMapStandaloneViewTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPDMapStandaloneFlow(*this));return true;
}
#endif
