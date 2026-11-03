#if WITH_DEV_AUTOMATION_TESTS
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "Misc/AutomationTest.h"
#include "UI/NPC/Quest/PDNPCQuestWidget.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCQuestCompositionTest, "PADO.UI.Quest.WidgetComposition",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDNPCQuestCompositionTest::RunTest(const FString&)
{
 ICommonInputModule::GetSettings().LoadData();
 auto* Instance = NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
 auto* ShellClass = LoadClass<UPDNPCTradeWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCTrade.WBP_NPCTrade_C"));
 auto* QuestClass = LoadClass<UPDNPCQuestWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCQuest.WBP_NPCQuest_C"));
 auto* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/UI/Testing/DT_OTY_TestQuests.DT_OTY_TestQuests"));
 if (!ShellClass || !QuestClass || !Table)
 {
  AddError(TEXT("Quest fixture assets missing"));
  UWorld* World = Instance->GetWorld(); Instance->Shutdown(); GEngine->DestroyWorldContext(World);
  World->DestroyWorld(false); Instance->RemoveFromRoot();
  return false;
 }
 auto* Shell = CreateWidget<UPDNPCTradeWidget>(Instance, ShellClass); Shell->AddToRoot();
 const auto Slate = Shell->TakeWidget();
 auto* Quest = CreateWidget<UPDNPCQuestWidget>(Instance, QuestClass);
 Quest->bTestMode = true;
 Shell->SetQuestWidget(Quest); Shell->ShowQuestTab();
 Quest->TakeWidget();
 auto* VM = NewObject<UPDQuestViewModel>(); VM->AddToRoot();
 Quest->ViewModel = VM;
 TestNotNull(TEXT("String table hard reference"), Quest->QuestTextTable.Get());
 FPDQuestSnapshot State; State.Definition = *Table->FindRow<FPDQuestDefinition>(TEXT("FirstRecovery"), TEXT("Automation"));
 VM->OnNativeRequest.AddLambda([](const FPDQuestRequest&) {});
 const auto Capture = [this, &Slate, Quest](const TCHAR* Name, FVector2D Size)
 {
  Quest->RefreshPresentation();
  if (!FApp::CanEverRender()) return;
  FWidgetRenderer Renderer(false);
  auto* Target = Renderer.DrawWidget(Slate, Size);
  if (!Target) { AddInfo(TEXT("Render target unavailable; screenshot skipped.")); return; }
  Renderer.DrawWidget(Target, Slate, Size, 0.f);
  FBufferArchive Bytes;
  if (TestTrue(TEXT("Quest screenshot export"), FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)))
  {
   const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/NPCQuestScreens");
   IFileManager::Get().MakeDirectory(*Directory, true);
   FFileHelper::SaveArrayToFile(Bytes, *(Directory / Name));
  }
  TArray<UWidget*> Children; PDNPCDesigner::GetLayout(Quest)->WidgetTree->GetAllWidgets(Children);
  for (auto* Child : Children) if (const auto* Button = Cast<UPDButtonBase>(Child))
  {
   const FGeometry& Geometry = Button->GetCachedGeometry();
   const FVector2D Bottom = Geometry.LocalToAbsolute(Geometry.GetLocalSize());
   TestTrue(TEXT("Quest action within viewport"), Bottom.Y <= Size.Y + 1 && Bottom.X <= Size.X + 1);
   TestTrue(TEXT("Quest action visible"), Geometry.GetLocalSize().Y > 0);
  }
 };
 VM->SetSnapshot(State); Capture(TEXT("Offered.png"), FVector2D(1600, 900));
 State.bAccepted = true; State.Revision++; State.InventoryMaterials = 3; State.WarehouseMaterials = 2;
 VM->SetSnapshot(State); Capture(TEXT("Ready-720p.png"), FVector2D(1280, 720));
 State.bCompleted = true; State.Revision++; State.InventoryMaterials = 0; State.WarehouseMaterials = 0; State.WarehouseReward = 12;
 VM->SetSnapshot(State); Capture(TEXT("Completed.png"), FVector2D(1600, 900));
 Quest->ViewModel = nullptr; Shell->RemoveFromRoot(); VM->DeinitializeViewModel(); VM->RemoveFromRoot();
 UWorld* World = Instance->GetWorld(); Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot();
 return true;
}
#endif
