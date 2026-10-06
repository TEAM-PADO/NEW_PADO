#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Misc/AutomationTest.h"
#include "UI/PDActivatableWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/ViewModel/PDViewModelBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIInputConfigTest,
	"PADO.UI.Foundation.InputConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDUIInputConfigTest::RunTest(const FString& Parameters)
{
	const FUIInputConfig GameConfig = UPDActivatableWidget::MakeInputConfig(EPDUIInputMode::Game, EMouseCaptureMode::CapturePermanently);
	TestTrue(TEXT("Game mode passes input to the game only"), GameConfig.GetInputMode() == ECommonInputMode::Game);
	TestTrue(TEXT("Game mode keeps the screen's mouse capture"), GameConfig.GetMouseCaptureMode() == EMouseCaptureMode::CapturePermanently);

	const FUIInputConfig GameAndMenuConfig = UPDActivatableWidget::MakeInputConfig(EPDUIInputMode::GameAndMenu, EMouseCaptureMode::CaptureDuringMouseDown);
	TestTrue(TEXT("GameAndMenu mode passes input to both"), GameAndMenuConfig.GetInputMode() == ECommonInputMode::All);
	TestTrue(TEXT("GameAndMenu mode keeps the screen's mouse capture"), GameAndMenuConfig.GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringMouseDown);

	const FUIInputConfig MenuConfig = UPDActivatableWidget::MakeInputConfig(EPDUIInputMode::Menu, EMouseCaptureMode::CapturePermanently);
	TestTrue(TEXT("Menu mode blocks game input"), MenuConfig.GetInputMode() == ECommonInputMode::Menu);
	TestTrue(TEXT("Menu mode always frees the mouse"), MenuConfig.GetMouseCaptureMode() == EMouseCaptureMode::NoCapture);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIViewModelCacheTest,
	"PADO.UI.Foundation.ViewModelCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDUIViewModelCacheTest::RunTest(const FString& Parameters)
{
	// Local players must live inside the engine object.
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	UPDUISubsystem* UISubsystem = NewObject<UPDUISubsystem>(LocalPlayer);

	UPDViewModelBase* First = UISubsystem->FindOrCreateViewModel(UPDViewModelBase::StaticClass());
	UPDViewModelBase* Second = UISubsystem->FindOrCreateViewModel<UPDViewModelBase>();
	if (!TestNotNull(TEXT("Viewmodel is created"), First))
	{
		return false;
	}
	TestTrue(TEXT("Same class returns the same instance"), First == Second);
	TestTrue(TEXT("Viewmodel knows its local player"), First->GetOwningLocalPlayer() == LocalPlayer);

	AddExpectedMessage(TEXT("Cannot create a viewmodel"), ELogVerbosity::Warning);
	TestNull(TEXT("Null class is rejected"), UISubsystem->FindOrCreateViewModel(nullptr));

	UISubsystem->Deinitialize();
	TestNull(TEXT("Deinitialize releases the local player"), First->GetOwningLocalPlayer());
	TestTrue(TEXT("Viewmodels are recreated after deinitialize"), UISubsystem->FindOrCreateViewModel<UPDViewModelBase>() != First);
	return true;
}

#endif
