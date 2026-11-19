#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDItemIconImage.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Misc/ScopeExit.h"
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
 {
  auto* Shared=const_cast<UPDUITheme*>(UPDUITheme::Get());
  const auto Original=Shared->InputKeyIcons;
  ON_SCOPE_EXIT {Shared->InputKeyIcons=Original;};
  FSlateBrush Brush;Brush.SetResourceObject(LoadObject<UObject>(nullptr,TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture")));Brush.ImageSize=FVector2D(96,32);
  if (TestNotNull(TEXT("Shared key artwork fixture"),Brush.GetResourceObject()))
  {
   Shared->InputKeyIcons.Add(EKeys::Tab,Brush);
   TestTrue(TEXT("Key artwork owns its aspect ratio without a native rebuild"),PDInputKey::Measure(EKeys::Tab,32).Equals(FVector2D(96,32)));
   const auto* Alternate=LoadObject<UPDUITheme>(nullptr,TEXT("/Game/PADO/UI/Raid/DA_HUDCompactKeyTheme.DA_HUDCompactKeyTheme"));
   TestTrue(TEXT("HUD key palette inherits shared key artwork"),PDInputKey::Measure(EKeys::Tab,32,Alternate).Equals(FVector2D(96,32)));
  }
 }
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSharedItemIconRenderTest,"PADO.UI.InputIcons.SharedItemArtwork",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDSharedItemIconRenderTest::RunTest(const FString&)
{
 if (!FSlateApplication::IsInitialized() || !FApp::CanEverRender()) {AddWarning(TEXT("Shared item artwork needs Slate/RHI."));return true;}
 auto* Theme=const_cast<UPDUITheme*>(UPDUITheme::Get());const FLinearColor Original=Theme->ItemIconTint;
 ON_SCOPE_EXIT {Theme->ItemIconTint=Original;};
 TStrongObjectPtr<UPDItemIconImage> Image(NewObject<UPDItemIconImage>());
 auto* Texture=LoadObject<UTexture2D>(nullptr,TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
 if (!TestNotNull(TEXT("Real item artwork texture"),Texture)) return false;
 Image->SetBrushFromTexture(Texture);Theme->ItemIconTint=FLinearColor::White;
 FWidgetRenderer Renderer(true,false);
 const auto RenderAlpha=[&](UPDItemIconImage& Icon)
 {
  TStrongObjectPtr<UTextureRenderTarget2D> Target(Renderer.DrawWidget(Icon.TakeWidget(),FVector2D(32,32)));
  FlushRenderingCommands();TArray<FColor> Pixels;
  if (!Target.IsValid() || !Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) || Pixels.Num()!=1024) return -1;
  return int32(Pixels[16*32+16].A);
 };
 const int32 Before=RenderAlpha(*Image);
 Theme->ItemIconTint=FLinearColor(1,1,1,.4f);
 Image->SetColorAndOpacity(FLinearColor::White);Image->SetBrushFromTexture(Texture);
 Image->ReleaseSlateResources(true);
 const int32 AfterRefresh=RenderAlpha(*Image);
 TStrongObjectPtr<UPDItemIconImage> Reopened(NewObject<UPDItemIconImage>());Reopened->SetBrushFromTexture(Texture);
 const int32 AfterReopen=RenderAlpha(*Reopened);
 TestTrue(TEXT("Shared artwork style reaches rendered pixels after data refresh"),Before>0 && AfterRefresh>0 && AfterRefresh<Before);
 TestTrue(TEXT("Shared artwork style survives recreation"),AfterReopen>0 && FMath::Abs(AfterReopen-AfterRefresh)<=1);
 return true;
}
#endif
