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
#include "UI/Settings/Input/PDKeyCaptureInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"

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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDKeyCaptureScopeTest,"PADO.UI.Settings.KeyCaptureScope",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDKeyCaptureScopeTest::RunTest(const FString&)
{
	FPDKeyCaptureInputProcessor Processor;
	const FKeyEvent Foreign(EKeys::F,FModifierKeysState(),99,false,0,0),Owned(EKeys::F,FModifierKeysState(),0,false,0,0);
	TestFalse(TEXT("Unscoped capture never consumes a foreign user's key"),Processor.HandleKeyDownEvent(FSlateApplication::Get(),Foreign));
	bool bFocused=true;
	const auto Scope=[&bFocused](FSlateApplication&,uint32 User,const TOptional<FVector2D>& Position){return bFocused && User==0 && (!Position.IsSet() || Position->X<100);};
	Processor.SetCaptureScope(Scope);
	TestFalse(TEXT("Different Slate user passes through"),Processor.HandleKeyDownEvent(FSlateApplication::Get(),Foreign));
	TestFalse(TEXT("Different user's release passes through"),Processor.HandleKeyUpEvent(FSlateApplication::Get(),Foreign));
	TestFalse(TEXT("Foreign input cannot assign a binding"),Processor.GetCapturedKey().IsSet());
	bFocused=false;TestFalse(TEXT("Inactive owner window passes keys through"),Processor.HandleKeyDownEvent(FSlateApplication::Get(),Owned));
	bFocused=true;Processor.HandleKeyUpEvent(FSlateApplication::Get(),Owned);TestFalse(TEXT("Press outside scope cannot commit on return"),Processor.GetCapturedKey().IsSet());
	const FPointerEvent Outside(0,FVector2D(200,200),FVector2D(200,200),TSet<FKey>{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0,FModifierKeysState());
	TestFalse(TEXT("Mouse outside owner geometry passes through"),Processor.HandleMouseButtonDownEvent(FSlateApplication::Get(),Outside));
	TestTrue(TEXT("Owner press is consumed"),Processor.HandleKeyDownEvent(FSlateApplication::Get(),Owned));Processor.HandleKeyUpEvent(FSlateApplication::Get(),Owned);
	TestTrue(TEXT("Owner release assigns the requested key"),Processor.GetCapturedKey().IsSet() && Processor.GetCapturedKey().GetValue()==EKeys::F);	return true;
}
#endif
