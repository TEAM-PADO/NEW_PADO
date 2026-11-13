#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Settings/Widget/PDSettingsScreenWidget.h"
#include "UI/Common/PDTabListWidget.h"
#include "UI/Common/PDConfirmDialogWidget.h"
#include "UI/Settings/PDSettingsText.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "CommonAnimatedSwitcher.h"
#include "CommonTextBlock.h"
#include "UI/Settings/Widget/PDSettingsPanelWidget.h"
#include "Components/ScrollBox.h"
#include "ICommonInputModule.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSettingsRenderTest, "PADO.UI.Settings.Widget.Render",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSettingsRenderTest::RunTest(const FString&)
{
 ICommonInputModule::GetSettings().LoadData();
 auto* Instance = NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
 auto* Class = LoadClass<UPDSettingsScreenWidget>(nullptr, TEXT("/Game/PADO/UI/Settings/WBP_Settings.WBP_Settings_C"));
 if (!Class) { AddError(TEXT("Settings WBP missing")); return false; }
 auto* Screen = CreateWidget<UPDSettingsScreenWidget>(Instance, Class); Screen->AddToRoot();
 const auto Slate = Screen->TakeWidget();
 auto* Tabs = Cast<UPDTabListWidget>(Screen->WidgetTree->FindWidget(TEXT("TabList_Settings")));
 auto* Switcher = Cast<UCommonAnimatedSwitcher>(Screen->WidgetTree->FindWidget(TEXT("Switcher_Panels")));
 if (Switcher) Switcher->SetDisableTransitionAnimation(true);
 const auto Capture = [this](TSharedRef<SWidget> Widget, const TCHAR* Name)
 {
  FWidgetRenderer Renderer(false);
  const FVector2D Size(1600, 900);
  auto* Target = Renderer.DrawWidget(Widget, Size);
  // 그래픽 장치 없이(-NullRHI) 실행하면 렌더 대상이 없으므로 이미지 저장만 건너뛴다.
  if (!Target) { AddInfo(TEXT("Render target unavailable; screenshot skipped.")); return; }
  Renderer.DrawWidget(Target, Widget, Size, 0.f);
  FBufferArchive Bytes;
  if (TestTrue(TEXT("Settings screenshot export"), FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)))
  {
   const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/SettingsScreens");
   IFileManager::Get().MakeDirectory(*Directory, true);
   FFileHelper::SaveArrayToFile(Bytes, *(Directory / Name));
  }
 };
 if (TestNotNull(TEXT("Settings tabs"), Tabs))
 {
  Tabs->SelectTabByID(TEXT("Display"), true); Switcher->SetActiveWidgetIndex(1); Capture(Slate, TEXT("Display.png"));
  if (auto* Panel = Cast<UPDSettingsPanelWidget>(Switcher->GetActiveWidget()))
   if (auto* Scroll = Cast<UScrollBox>(Panel->WidgetTree->FindWidget(TEXT("Panel_Rows"))))
   {
    int32 LabeledRows=0;
    for (UWidget* SettingRowWidget : Scroll->GetAllChildren())
    {
     const auto* SettingRowView=Cast<UUserWidget>(SettingRowWidget); if (!SettingRowView) continue;
     const auto* ItemNameLabel=Cast<UCommonTextBlock>(SettingRowView->GetWidgetFromName(TEXT("Text_Label")));
     if (!ItemNameLabel)
      if (const auto* SettingFrameView=Cast<UUserWidget>(SettingRowView->GetWidgetFromName(TEXT("Frame_Row"))))
       ItemNameLabel=Cast<UCommonTextBlock>(SettingFrameView->GetWidgetFromName(TEXT("Text_Label")));
     if (TestNotNull(TEXT("Every displayed settings row retains its visible item name"),ItemNameLabel))
     { TestFalse(TEXT("Settings item names are populated from their view models"),ItemNameLabel->GetText().IsEmpty());++LabeledRows; }
    }
    TestTrue(TEXT("The display panel exposes multiple named controls"),LabeledRows>=4);
    Scroll->SetScrollOffset(400); Capture(Slate, TEXT("DisplayGraphics.png"));
   }
  Tabs->SelectTabByID(TEXT("Controls"), true); Switcher->SetActiveWidgetIndex(3); Capture(Slate, TEXT("Controls.png"));
 }
 auto* DialogClass = LoadClass<UPDConfirmDialogWidget>(nullptr, TEXT("/Game/PADO/UI/Common/WBP_ConfirmDialog.WBP_ConfirmDialog_C"));
 if (TestNotNull(TEXT("Confirmation dialog WBP"), DialogClass))
 {
  auto* Dialog = CreateWidget<UPDConfirmDialogWidget>(Instance, DialogClass); Dialog->AddToRoot();
  const auto DialogSlate = Dialog->TakeWidget();
  TestNotNull(TEXT("Video countdown has visible widget"), Dialog->WidgetTree->FindWidget(TEXT("Text_Countdown")));
  FPDConfirmDialogArgs Args;
  Args.Title = PDSettingsText::Get(TEXT("VideoConfirm.Title")); Args.Body = PDSettingsText::Get(TEXT("VideoConfirm.Body"));
  Args.ConfirmText = PDSettingsText::Get(TEXT("VideoConfirm.Keep")); Args.CancelText = PDSettingsText::Get(TEXT("VideoConfirm.Revert"));
  Args.TimeoutSeconds = 15; Args.TimeoutFormat = PDSettingsText::Get(TEXT("VideoConfirm.Countdown"));
  Dialog->Setup(MoveTemp(Args)); Capture(DialogSlate, TEXT("VideoConfirm.png")); Dialog->RemoveFromRoot();
 }
 Screen->RemoveFromRoot();
 UWorld* World = Instance->GetWorld(); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot();
 return true;
}
#endif
