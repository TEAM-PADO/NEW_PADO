#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "UnrealClient.h"
#include "UObject/UObjectIterator.h"
#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "Components/WidgetSwitcher.h"

/** Read-only smoke test of the actual standalone menu, not a fixture world. */
class FPDWaitForStandaloneFrontEnd final : public IAutomationLatentCommand
{
public:
	explicit FPDWaitForStandaloneFrontEnd(FAutomationTestBase& InTest) : Test(InTest),Started(FPlatformTime::Seconds()) {}
	virtual bool Update() override
	{
		if (FPlatformTime::Seconds()-Started>35.)
		{
			Test.AddError(TEXT("Standalone frontend did not complete its read-only UI smoke test"));
			return true;
		}
		const FString Folder=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("FrontEndA/20261112/Standalone"));
		if (!Screen.IsValid())
		{
			const UGameViewportClient* Viewport=GEngine ? GEngine->GameViewport.Get() : nullptr;
			if (!Viewport || !Viewport->GetWorld()) return false;
			for (TObjectIterator<UPDFrontEndWidget> It;It;++It)
				if (!It->HasAnyFlags(RF_ClassDefaultObject) && It->GetWorld()==Viewport->GetWorld() && It->IsActivated())
				{ Screen=*It; break; }
			if (!Screen.IsValid()) return false;
			Test.TestTrue(TEXT("Standalone uses the existing main-menu world"),Viewport->GetWorld()->GetMapName().Contains(TEXT("L_MainMenu")));
			IFileManager::Get().MakeDirectory(*Folder,true);
			FScreenshotRequest::RequestScreenshot(Folder/TEXT("Main.png"),true,false);
			Phase=1;
			return false;
		}
		if (Phase==1)
		{
			if (!IFileManager::Get().FileExists(*(Folder/TEXT("Main.png")))) return false;
			auto* Start=Cast<UPDButtonBase>(Screen->GetWidgetFromName(TEXT("Button_MainStart")));
			if (!Test.TestNotNull(TEXT("Actual main menu exposes start action"),Start)) return true;
			Start->OnClicked().Broadcast();
			Phase=2;
			return false;
		}
		if (Phase==2)
		{
			if (!Screen->ViewModel || Screen->ViewModel->bBusy) return false;
			auto* Pages=Cast<UWidgetSwitcher>(Screen->GetWidgetFromName(TEXT("Switcher_Pages")));
			if (!Test.TestNotNull(TEXT("Actual data page is authored in WBP"),Pages)) return true;
			Test.TestEqual(TEXT("Main start opens data selection without traveling"),Pages->GetActiveWidgetIndex(),1);
			Test.TestTrue(TEXT("Read-only query either returns slots or explains its account/backend result"),Screen->ViewModel->bSlotsKnown || !Screen->ViewModel->StatusText.IsEmpty());
			FScreenshotRequest::RequestScreenshot(Folder/TEXT("Data.png"),true,false);
			Phase=3;
			return false;
		}
		if (Phase==3)
		{
			if (!IFileManager::Get().FileExists(*(Folder/TEXT("Data.png")))) return false;
			Screen->ShowMainMenu();
			const auto* Pages=Cast<UWidgetSwitcher>(Screen->GetWidgetFromName(TEXT("Switcher_Pages")));
			Test.TestEqual(TEXT("Data page returns to main menu"),Pages->GetActiveWidgetIndex(),0);
			Test.TestTrue(TEXT("Read-only smoke test leaves the main-menu world loaded"),Screen->GetWorld()->GetMapName().Contains(TEXT("L_MainMenu")));
			return true;
		}
		return false;
	}
private:
	FAutomationTestBase& Test;
	TWeakObjectPtr<UPDFrontEndWidget> Screen;
	double Started;
	int32 Phase=0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndStandaloneViewTest,"PADO.UI.FrontEnd.StandaloneView",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDFrontEndStandaloneViewTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPDWaitForStandaloneFrontEnd(*this));
	return true;
}
#endif
