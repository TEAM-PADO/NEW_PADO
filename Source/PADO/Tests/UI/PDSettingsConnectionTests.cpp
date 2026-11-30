#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Settings/PDDisplayResolution.h"
#include "Settings/PDGameUserSettings.h"
#include "UI/Settings/ViewModel/PDSettingsViewModel.h"
#include "UI/Settings/ViewModel/PDSettingChoiceViewModel.h"
#include "UI/Settings/ViewModel/PDSettingItemViewModel.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSettingsAvailabilityTest, "PADO.UI.Settings.Connection.Availability",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSettingsAvailabilityTest::RunTest(const FString&)
{
 auto* Settings = NewObject<UPDGameUserSettings>(); Settings->SetToDefaults();
 auto* VM = NewObject<UPDSettingsViewModel>(); VM->InitializeWithKeyBindings(Settings, {});
 auto* Method = Cast<UPDSettingChoiceViewModel>(VM->FindItem(TEXT("Graphics.AntiAliasingMethod")));
 if (!TestNotNull(TEXT("AA method option exists"), Method)) return false;
 TestEqual(TEXT("Default method is TSR"), Method->GetSelectedIndex(), 3);
 Method->SelectOption(0);
 TestFalse(TEXT("Disabled AA locks quality"), VM->FindItem(TEXT("Graphics.AntiAliasing"))->IsEditable());
 TestFalse(TEXT("Disabled AA explains why"), VM->FindItem(TEXT("Graphics.AntiAliasing"))->GetDisabledReason().IsEmpty());
 Method->SelectOption(1);
 TestTrue(TEXT("FXAA allows quality"), VM->FindItem(TEXT("Graphics.AntiAliasing"))->IsEditable());
 VM->Revert();
 TestEqual(TEXT("Cancel restores method"), VM->GetPendingValues().AntiAliasingMethod, EPDAntiAliasingMethod::TSR);
 // 플레이어 담당이 실제 시점 입력·카메라에 연결한 항목은 바로 조정할 수 있다.
 for (const TCHAR* Key : {TEXT("Graphics.FieldOfView"), TEXT("Controls.MouseSensitivity"), TEXT("Controls.AimSensitivity"), TEXT("Controls.InvertMouseY")})
 {
  TestTrue(FString(Key) + TEXT(" is connected"), VM->FindItem(Key)->IsEditable());
 }
 for (const TCHAR* Key : {TEXT("Accessibility.CameraShake"), TEXT("General.SubtitleSize"), TEXT("General.SubtitleBackground"), TEXT("General.Language")})
 {
  TestFalse(FString(Key), VM->FindItem(Key)->IsEditable());
  TestFalse(TEXT("Unavailable feature has reason"), VM->FindItem(Key)->GetDisabledReason().IsEmpty());
 }
 auto* Post = Cast<UPDSettingChoiceViewModel>(VM->FindItem(TEXT("Graphics.PostProcess")));
 Post->SelectOption(0);
 TestFalse(TEXT("Low post-process disables motion blur"), VM->FindItem(TEXT("Graphics.MotionBlur"))->IsEditable());
 Post->SelectOption(2);
 TestTrue(TEXT("Higher post-process enables motion blur toggle"), VM->FindItem(TEXT("Graphics.MotionBlur"))->IsEditable());
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSettingsEngineConnectionTest, "PADO.UI.Settings.Connection.EngineCVars",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSettingsEngineConnectionTest::RunTest(const FString&)
{
 auto* Settings = UPDGameUserSettings::Get();
 if (!TestNotNull(TEXT("Active custom settings"), Settings)) return false;
 const auto OldMethod = Settings->GetAntiAliasingMethod();
 const int32 OldQuality = Settings->GetAntiAliasingQuality();
 const bool OldBlur = Settings->IsMotionBlurEnabled();
 Settings->SetAntiAliasingMethod(EPDAntiAliasingMethod::FXAA); Settings->SetAntiAliasingQuality(2);
 Settings->SetMotionBlurEnabled(true); Settings->ApplyNonResolutionSettings();
 TestEqual(TEXT("Method actually overrides project default"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"))->GetInt(), 1);
 TestEqual(TEXT("Quality independently applied"), IConsoleManager::Get().FindConsoleVariable(TEXT("sg.AntiAliasingQuality"))->GetInt(), 2);
 TestEqual(TEXT("Motion blur default feature really enabled"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.DefaultFeature.MotionBlur"))->GetInt(), 1);
 Settings->SetAntiAliasingMethod(EPDAntiAliasingMethod::None); Settings->SetMotionBlurEnabled(false); Settings->ApplyNonResolutionSettings();
 TestEqual(TEXT("AA turns off"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"))->GetInt(), 0);
 TestEqual(TEXT("Blur amount forced off"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount"))->GetFloat(), 0.f);
 Settings->SetAntiAliasingMethod(OldMethod); Settings->SetAntiAliasingQuality(OldQuality); Settings->SetMotionBlurEnabled(OldBlur); Settings->ApplyNonResolutionSettings();
 return true;
}

struct FPDVideoTimeoutContext
{
 TStrongObjectPtr<UPDSettingsViewModel> VM;
 TStrongObjectPtr<UPDGameUserSettings> Settings;
 FIntPoint OldResolution;
 EWindowMode::Type OldMode;
 double Started;
 FAutomationTestBase* Test;
};
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FPDWaitVideoRollback, TSharedPtr<FPDVideoTimeoutContext>, State);
bool FPDWaitVideoRollback::Update()
{
 if (State->VM->IsVideoConfirmationPending() && FPlatformTime::Seconds() - State->Started < 18.) return false;
 State->Test->TestFalse(TEXT("Timeout ends unconfirmed preview"), State->VM->IsVideoConfirmationPending());
 State->Test->TestEqual(TEXT("Timeout restores old mode"), State->Settings->GetFullscreenMode(), State->OldMode);
 State->Test->TestEqual(TEXT("Timeout restores old resolution"), State->Settings->GetScreenResolution(), State->OldResolution);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSettingsVideoRollbackTest, "PADO.UI.Settings.Connection.VideoRollback",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSettingsVideoRollbackTest::RunTest(const FString&)
{
 auto State = MakeShared<FPDVideoTimeoutContext>(); State->Test = this;
 State->Settings.Reset(NewObject<UPDGameUserSettings>()); State->Settings->SetToDefaults();
 State->Settings->SetFullscreenMode(EWindowMode::WindowedFullscreen);
 State->Settings->SetScreenResolution(PDDisplayResolution::Resolve(EWindowMode::WindowedFullscreen, FIntPoint::ZeroValue, State->Settings->GetDesktopResolution(), {}));
 State->OldMode = State->Settings->GetFullscreenMode(); State->OldResolution = State->Settings->GetScreenResolution();
 State->VM.Reset(NewObject<UPDSettingsViewModel>()); State->VM->InitializeWithKeyBindings(State->Settings.Get(), {});
 auto* Mode = Cast<UPDSettingChoiceViewModel>(State->VM->FindItem(TEXT("Display.WindowMode")));
 Mode->SelectOption(2); State->VM->Apply();
 TestTrue(TEXT("Video changes require confirmation"), State->VM->IsVideoConfirmationPending());
 State->VM->ResolveVideoConfirmation(false);
 TestEqual(TEXT("Cancel restores mode"), State->Settings->GetFullscreenMode(), State->OldMode);
 Mode->SelectOption(2); State->VM->Apply(); State->VM->ResolveVideoConfirmation(true);
 TestEqual(TEXT("Explicit confirmation keeps new mode"), State->Settings->GetFullscreenMode(), EWindowMode::Windowed);
 TestFalse(TEXT("Confirmed settings leave no draft"), State->VM->HasPendingChanges());
 State->Settings->SetFullscreenMode(State->OldMode); State->VM->ReloadValues();
 Mode->SelectOption(2); State->VM->Apply(); State->Started = FPlatformTime::Seconds();
 ADD_LATENT_AUTOMATION_COMMAND(FPDWaitVideoRollback(State));
 return true;
}
#endif
