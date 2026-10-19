#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Styling/CoreStyle.h"
#include "Misc/App.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInputKeyIconsTest,"PADO.UI.InputIcons.Render",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDInputKeyIconsTest::RunTest(const FString&)
{
 if(!FSlateApplication::IsInitialized() || !FApp::CanEverRender()) {AddWarning(TEXT("Input icon rendering requires Slate and RHI."));return true;}
 TestTrue(TEXT("Long mapped key names expand the keycap"),PDInputKey::Measure(EKeys::LeftShift,32).X>PDInputKey::Measure(EKeys::E,32).X);
 TestTrue(TEXT("Mouse abbreviation keycap is wider than a single-key cap"),PDInputKey::Measure(EKeys::LeftMouseButton,32).X>PDInputKey::Measure(EKeys::E,32).X);
 TestTrue(TEXT("LMB and RMB use matching keycap widths"),FMath::IsNearlyEqual(PDInputKey::Measure(EKeys::LeftMouseButton,32).X,PDInputKey::Measure(EKeys::RightMouseButton,32).X));
 const FKey Keys[]={EKeys::LeftMouseButton,EKeys::RightMouseButton,EKeys::E,EKeys::F,EKeys::O,EKeys::T,EKeys::Tab,EKeys::LeftShift,EKeys::Escape,EKeys::SpaceBar,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Up,EKeys::Down,EKeys::Left,EKeys::Right};
 auto Rows=SNew(SVerticalBox);
 TArray<TStrongObjectPtr<UPDInputKeyWidget>> Icons;
 for(int32 Row=0;Row<4;++Row)
 {
  auto Line=SNew(SHorizontalBox);
  Rows->AddSlot().FillHeight(1)[Line];
  for(int32 Col=0;Col<5;++Col)
  {
   auto* Icon=NewObject<UPDInputKeyWidget>();Icons.Emplace(Icon);Icon->Key=Keys[Row*5+Col];Icon->IconHeight=48;
   Line->AddSlot().FillWidth(1).HAlign(HAlign_Center).VAlign(VAlign_Center)[Icon->TakeWidget()];
  }
 }
 auto Sheet=SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.025f,.045f,.055f,1))[Rows];
 FWidgetRenderer Renderer(true,false);
 auto* Target=Renderer.DrawWidget(Sheet,FVector2D(960,400));
 if(TestNotNull(TEXT("Input icon sheet rendered"),Target))
 {
  FBufferArchive Bytes;
  const FString Dir=FPaths::ProjectSavedDir()/TEXT("Automation/InputIcons");IFileManager::Get().MakeDirectory(*Dir,true);
  TestTrue(TEXT("Icon sheet exported"),FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes)&&FFileHelper::SaveArrayToFile(Bytes,*(Dir/TEXT("InputIcons.png"))));
 }
 return true;
}
#endif
