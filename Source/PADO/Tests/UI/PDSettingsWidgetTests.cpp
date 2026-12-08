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
#include "UI/Settings/Widget/PDSettingRowFrameWidget.h"
#include "UI/Settings/ViewModel/PDSettingKeyBindingViewModel.h"
#include "UI/Common/PDUITheme.h"
#include "Components/Border.h"
#include "AssetCompilingManager.h"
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
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size); }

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

 auto* Exit=Cast<UPDButtonBase>(Screen->GetWidgetFromName(TEXT("Button_MainMenu")));
 if(TestNotNull(TEXT("Existing session action is retained"),Exit))
 {
  TestNotNull(TEXT("Exit action includes an authored power icon"),Exit->GetWidgetFromName(TEXT("Image_Power")));
  Screen->GetWidgetFromName(TEXT("HBox_GameActions"))->SetVisibility(ESlateVisibility::Visible);
  Exit->SetButtonText(PDSettingsText::Get(TEXT("GameMenu.StartStationVote")));
  PDInventoryControlsTests::Capture(Slate,TEXT("Settings-SessionExit.png"),FVector2D(1600,900));
  const auto* Label=CastChecked<UCommonTextBlock>(Exit->GetWidgetFromName(TEXT("Text_Label")));
  TestTrue(TEXT("Session action fits its text and power icon"),Exit->GetCachedGeometry().GetLocalSize().X>=Label->GetCachedGeometry().GetLocalSize().X+50 && Exit->GetCachedGeometry().GetLocalSize().Y>=Label->GetCachedGeometry().GetLocalSize().Y);
 }
 auto* Tabs = Cast<UPDTabListWidget>(Screen->WidgetTree->FindWidget(TEXT("TabList_Settings")));
 auto* Switcher = Cast<UCommonAnimatedSwitcher>(Screen->WidgetTree->FindWidget(TEXT("Switcher_Panels")));
 if (Switcher) Switcher->SetDisableTransitionAnimation(true);
 const auto Capture = [this](TSharedRef<SWidget> Widget, const TCHAR* Name)
 {
  TestTrue(TEXT("Settings screenshot export"),PDInventoryControlsTests::Capture(Widget,Name,FVector2D(1600,900)));
 };
 if (TestNotNull(TEXT("Settings tabs"), Tabs))
 {
  Tabs->SelectTabByID(TEXT("General"), true); Switcher->SetActiveWidgetIndex(0); Capture(Slate, TEXT("General.png"));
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
    for (UWidget* Row : Scroll->GetAllChildren())
     if (auto* View=Cast<UUserWidget>(Row))
      if (auto* Frame=Cast<UPDSettingRowFrameWidget>(View->GetWidgetFromName(TEXT("Frame_Row"))))
      {
	   TestTrue(TEXT("Dynamically created rows inherit the screen's editable motion theme"),UPDUITheme::Resolve(Frame)==UPDUITheme::Resolve(Screen));
       auto* Border=CastChecked<UBorder>(Frame->GetWidgetFromName(TEXT("Border_Row")));
       const auto Resting=Border->Background;
       Frame->SetHighlighted(true);
       const auto Highlight=Border->Background;
       Frame->SetLabel(CastChecked<UCommonTextBlock>(Frame->GetWidgetFromName(TEXT("Text_Label")))->GetText());
       Frame->SetHighlighted(true);
       TestTrue(TEXT("Data refresh preserves the authored hover brush"),Border->Background==Highlight);
       PDUIAccent::Paint(*Frame,TEXT("FX_Interaction"),1.f,0.f,1.f);
       Capture(Slate,TEXT("DisplayHover.png"));
       Frame->SetHighlighted(false);
       PDUIAccent::Paint(*Frame,TEXT("FX_Interaction"),0.f,0.f,1.f);
       TestTrue(TEXT("Hover release restores the authored row brush"),Border->Background==Resting);
       break;
      }
    Scroll->SetScrollOffset(400); Capture(Slate, TEXT("DisplayGraphics.png"));
   }
  Tabs->SelectTabByID(TEXT("Controls"), true); Switcher->SetActiveWidgetIndex(3); Capture(Slate, TEXT("Controls.png"));
	  Tabs->SelectTabByID(TEXT("KeyBindings"), true);
	  Switcher->SetActiveWidgetIndex(4);
	  if (auto* KeyPanel = Cast<UPDSettingsPanelWidget>(Switcher->GetActiveWidget()))
	  {
	   // The offscreen game instance has no player input mappings.
	   TArray<UPDSettingItemViewModel*> Bindings;
	   for (const FKey& Sample : { EKeys::W, EKeys::LeftShift, EKeys::SpaceBar })
	   {
	    auto* Item = NewObject<UPDSettingKeyBindingViewModel>(KeyPanel);
	    Item->InitializeItem(Sample.GetFName(), EPDSettingsTab::KeyBindings, Sample.GetDisplayName());
	    Item->SetMapping(Sample.GetFName(), [Sample] { return Sample; });
	    Item->Refresh();
	    Bindings.Add(Item);
	   }
	   KeyPanel->SetItems(Bindings);
	   Capture(Slate, TEXT("KeyBindings.png"));
	   if (auto* KeyRows = Cast<UScrollBox>(KeyPanel->GetWidgetFromName(TEXT("Panel_Rows"))))
	   {
	    int32 CheckedKeys = 0;
	    for (UWidget* Child : KeyRows->GetAllChildren())
	    {
	     const auto* Row = Cast<UUserWidget>(Child);
	     if (!Row) continue;
	     const auto* Key = Cast<UPDInputKeyWidget>(Row->GetWidgetFromName(TEXT("KeyGlyph")));
	     const auto* Button = Row->GetWidgetFromName(TEXT("Button_Key"));
	     if (!Key || !Button || !Key->IsVisible()) continue;
	     const FGeometry& KeyGeometry = Key->GetCachedGeometry();
	     const FGeometry& ButtonGeometry = Button->GetCachedGeometry();
	     TestTrue(TEXT("The keycap is bound and rendered"), Key->Key.IsValid() && KeyGeometry.GetLocalSize().Y > 0.f);
	     const FVector2D Center = ButtonGeometry.AbsoluteToLocal(KeyGeometry.LocalToAbsolute(KeyGeometry.GetLocalSize() * .5f));
	     TestTrue(TEXT("The keycap is centered on its button"), Center.Equals(ButtonGeometry.GetLocalSize() * .5f, 2.f));
	     TestTrue(TEXT("The keycap fits inside the button"), KeyGeometry.GetAbsoluteSize().X <= ButtonGeometry.GetAbsoluteSize().X
	      && KeyGeometry.GetAbsoluteSize().Y <= ButtonGeometry.GetAbsoluteSize().Y);
	     ++CheckedKeys;
	    }
	    TestEqual(TEXT("Every sample keycap was checked"), CheckedKeys, Bindings.Num());
	   }
	  }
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
