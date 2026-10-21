#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Save/PDSaveStatusWidget.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"
#include "UI/Settings/PDSettingsText.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSaveStatusRulesTest, "PADO.UI.Save.StatusRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDSaveStatusRulesTest::RunTest(const FString&)
{
	using VM = UPDSaveStatusViewModel;
	TestEqual(TEXT("No profile shows nothing"), VM::ComputeStatus(false, true, true, true, true, 0.0), EPDSaveStatus::Hidden);
	TestEqual(TEXT("Retry wait wins over saving"), VM::ComputeStatus(true, true, true, true, true, -1.0), EPDSaveStatus::Retrying);
	TestEqual(TEXT("Queued save is shown"), VM::ComputeStatus(true, false, true, false, true, -1.0), EPDSaveStatus::Saving);
	TestEqual(TEXT("Failure stays until the next success"), VM::ComputeStatus(true, false, false, true, true, 30.0), EPDSaveStatus::Failed);
	TestEqual(TEXT("Saved is shown briefly"), VM::ComputeStatus(true, false, false, false, false, 0.5), EPDSaveStatus::Saved);
	TestEqual(TEXT("Saved hides after the display time"), VM::ComputeStatus(true, false, false, false, false, VM::SavedDisplaySeconds + 0.1), EPDSaveStatus::Hidden);
	TestEqual(TEXT("Newer unsaved data hides saved"), VM::ComputeStatus(true, false, false, false, true, 0.5), EPDSaveStatus::Hidden);

	TestEqual(TEXT("Raid and main menu failure reuse text without an unavailable Esc action"), UPDSaveStatusWidget::GetStatusText(EPDSaveStatus::Failed, true).ToString(),
		PDSettingsText::Get(TEXT("Save.Failed")).ToString());
	TestEqual(TEXT("Base failure points to the Esc retry"), UPDSaveStatusWidget::GetStatusText(EPDSaveStatus::Failed, false).ToString(),
		PDSettingsText::Get(TEXT("Save.FailedRetryHint")).ToString());
	TestTrue(TEXT("Hidden has no text"), UPDSaveStatusWidget::GetStatusText(EPDSaveStatus::Hidden, false).IsEmpty());
	return true;
}
#endif
