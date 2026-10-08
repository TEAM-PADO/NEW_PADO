#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Testing/PDOTYQuestTestActor.h"
#include "UI/Testing/PDOTYQuestTestPlayerController.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/PlatformTime.h"
#include "Blueprint/WidgetTree.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/BoxComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "UObject/UnrealType.h"

namespace
{
 struct FOTYMapContext
 {
  FAutomationTestBase* Test = nullptr;
  TWeakObjectPtr<UWorld> World;
  int32 Step = -2;
  FVector InputStart;
  FRotator InputRotation;
  double InputStartedAt = 0;
  double NextAt = 0;
  double Deadline = 0;
  bool bCapturedWorldLabels = false;
  int32 ItemCaptureStep = 0;
 };
}
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FOTYMapFlow, TSharedPtr<FOTYMapContext>, Context);
bool FOTYMapFlow::Update()
{
 const double Now = FPlatformTime::Seconds();
 if (Now < Context->NextAt) return false;
 if (Now > Context->Deadline) { Context->Test->AddError(TEXT("OTY map interaction timed out")); return true; }
 UWorld* World = Context->World.Get();
 auto* PC = World ? Cast<APDOTYQuestTestPlayerController>(World->GetFirstPlayerController()) : nullptr;
 if (!PC || !PC->GetPawn() || !PC->GetLocalPlayer()) return false;
 auto* UI = PC->GetLocalPlayer()->GetSubsystem<UPDUISubsystem>();
 if (!UI || !UI->GetPrimaryLayout()) return false;
 APDOTYQuestTestActor* NPC = nullptr;
 for (TActorIterator<APDOTYQuestTestActor> It(World); It; ++It)
  if (It->TestRole == EPDOTYQuestTestRole::NPC) NPC = *It;
 if (!NPC) { Context->Test->AddError(TEXT("Test map NPC missing")); return true; }
 auto* VM = UI->FindOrCreateViewModel<UPDQuestViewModel>();
 if (Context->Step == -2)
 {
  auto* Inputs = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
  Context->Test->TestTrue(TEXT("Player mapping is active"), Inputs && PC->GetDefaultMappingContext() && Inputs->HasMappingContext(PC->GetDefaultMappingContext()));
  if (Context->InputStartedAt == 0)
  {
   Context->InputStartedAt = Now;
   Context->InputStart = PC->GetPawn()->GetActorLocation();
   Context->InputRotation = PC->GetControlRotation();
  }
  if (Inputs)
  {
   const auto* MoveProperty = FindFProperty<FObjectProperty>(APDPlayerController::StaticClass(), TEXT("MoveAction"));
   const auto* LookProperty = FindFProperty<FObjectProperty>(APDPlayerController::StaticClass(), TEXT("LookAction"));
   const auto* Move = MoveProperty ? Cast<UInputAction>(MoveProperty->GetObjectPropertyValue_InContainer(PC)) : nullptr;
   const auto* Look = LookProperty ? Cast<UInputAction>(LookProperty->GetObjectPropertyValue_InContainer(PC)) : nullptr;
   Context->Test->TestNotNull(TEXT("Movement action configured"), Move);
   Context->Test->TestNotNull(TEXT("Look action configured"), Look);
   if (Move) Inputs->InjectInputForAction(Move, FInputActionValue(FVector2D(0, 1)), {}, {});
   if (Look) Inputs->InjectInputForAction(Look, FInputActionValue(FVector2D(1, 0)), {}, {});
  }
  if (Now - Context->InputStartedAt < .3) return false;
 }
 else if (Context->Step == -1)
 {
  Context->Test->TestTrue(TEXT("Mapped movement input moves pawn"), FVector::DistSquared(Context->InputStart, PC->GetPawn()->GetActorLocation()) > 1.);
  Context->Test->TestTrue(TEXT("Mapped mouse look changes yaw"), !FMath::IsNearlyEqual(Context->InputRotation.Yaw, PC->GetControlRotation().Yaw));
  PC->SetControlRotation(Context->InputRotation);
 }
 else if (Context->Step == 0)
 {
  Context->Test->TestFalse(TEXT("Distant NPC name plate hidden"), NPC->WorldLabel->IsVisible());
  Context->Test->TestTrue(TEXT("NPC stands upright"), NPC->GetActorUpVector().Z > .99);
  PC->GetPawn()->SetActorLocation(NPC->GetActorLocation() + FVector(-100, 0, 100));
 }
 else if (Context->Step == 1 || Context->Step == 4)
 {
  if (Context->Step == 1)
  {
   Context->Test->TestTrue(TEXT("Nearby NPC shows themed prompt"), PC->IsInteractionPromptVisible());
   Context->Test->TestTrue(TEXT("Prompt belongs to the NPC"), NPC->IsInteractionHighlighted());
   Context->Test->TestTrue(TEXT("Nearby NPC name plate visible"), NPC->WorldLabel->IsVisible());
   Context->Test->TestEqual(TEXT("Name is rendered in screen space"), NPC->WorldLabel->GetWidgetSpace(), EWidgetSpace::Screen);
   Context->Test->TestFalse(TEXT("Legacy font atlas name hidden"), NPC->Label->IsVisible());
   Context->Test->TestTrue(TEXT("Name card follows actor location"),
    FVector::Dist(NPC->WorldLabel->GetComponentLocation(), NPC->GetActorLocation() + FVector(0, 0, 200)) < 1.);
   Context->Test->TestTrue(TEXT("Dialogue is a separate body-level anchored widget"),
    NPC->WorldInteraction != NPC->WorldLabel &&
    FMath::IsNearlyEqual(NPC->WorldInteraction->GetComponentLocation().Z - NPC->GetActorLocation().Z, 115., 1.));
   Context->Test->TestEqual(TEXT("Action is rendered in screen space"), NPC->WorldInteraction->GetWidgetSpace(), EWidgetSpace::Screen);
   auto* Blocker = World->SpawnActor<AActor>();
   auto* Box = NewObject<UBoxComponent>(Blocker);
   Blocker->SetRootComponent(Box);
   Box->SetBoxExtent(FVector(80));
   Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
   Box->SetCollisionResponseToAllChannels(ECR_Ignore);
   Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
   Box->RegisterComponent();
   Blocker->SetActorLocation((PC->PlayerCameraManager->GetCameraLocation() + NPC->WorldInteraction->GetComponentLocation()) * .5);
   NPC->SetInteractionHighlighted(true);
   Context->Test->TestFalse(TEXT("Wall hides dialogue prompt"), NPC->IsInteractionHighlighted());
   Blocker->Destroy();
   const FVector Anchor = NPC->WorldInteraction->GetComponentLocation();
   NPC->WorldInteraction->SetWorldLocation(Anchor + FVector(0, 0, 100000));
   NPC->SetInteractionHighlighted(true);
   Context->Test->TestFalse(TEXT("Offscreen anchor hides dialogue prompt"), NPC->IsInteractionHighlighted());
   NPC->WorldInteraction->SetWorldLocation(Anchor);
   NPC->SetInteractionHighlighted(true);
   Context->Test->TestTrue(TEXT("Unobstructed dialogue returns"), NPC->IsInteractionHighlighted());
   if (!Context->bCapturedWorldLabels)
   {
    FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Automation/OTYScreenLabels.png"), true, false);
    Context->bCapturedWorldLabels = true;
    Context->NextAt = Now + .3;
    return false;
   }
  }
  PC->GetPawn()->SetActorLocation(NPC->GetActorLocation() + FVector(-100, 0, 100));
  if (!Context->Test->TestTrue(TEXT("Real E handler opens NPC menu"), PC->TryTestInteract())) return true;
  Context->Test->TestTrue(TEXT("NPC menu activated"), NPC->IsScreenOpen());
 }
 else if (Context->Step == 2 || Context->Step == 5)
 {
  Context->Test->TestFalse(TEXT("Prompt hidden while NPC menu open"), PC->IsInteractionPromptVisible());
  auto* Stack = UI->GetPrimaryLayout()->GetLayerStack(EPDUILayer::Menu);
  auto* Screen = Cast<UPDNPCTradeWidget>(Stack->GetActiveWidget());
  if (!Screen) { Context->Test->AddError(TEXT("NPC screen missing")); return true; }
  auto* Columns = Screen->WidgetTree->FindWidget(TEXT("TradeColumns"));
  const auto* Switcher = Cast<UWidgetSwitcher>(Columns->GetParent());
  Context->Test->TestTrue(TEXT("Shop is the default tab"), Switcher && Switcher->GetActiveWidget() == Columns);
  Screen->ShowQuestTab();
  Context->Test->TestTrue(TEXT("Quest snapshot supplied to local player"), VM->bKnown);
  Context->Test->TestTrue(TEXT("NPC menu blocks movement"), PC->IsMoveInputIgnored());
  Context->Test->TestTrue(TEXT("Quest action handled by fixture"), VM->RequestAction());
  const auto State = NPC->GetTestSnapshot();
  Context->Test->TestTrue(TEXT("Accepted state"), State.bAccepted);
  if (Context->Step == 5)
  {
   Context->Test->TestTrue(TEXT("Completed state"), State.bCompleted);
   Context->Test->TestEqual(TEXT("Exactly twelve reward ammo"), State.WarehouseReward, 12);
   Context->Test->TestEqual(TEXT("Collected materials consumed"), State.InventoryMaterials + State.WarehouseMaterials, 0);
   Context->Test->TestFalse(TEXT("UI prevents double reward"), VM->RequestAction());
  }
  Screen->CloseScreen();
 }
 else if (Context->Step == 3)
 {
  Context->Test->TestFalse(TEXT("Closing restores movement"), PC->IsMoveInputIgnored());
  if (Context->ItemCaptureStep < 2)
  {
   for (TActorIterator<APDOTYQuestTestActor> It(World); It; ++It)
    if (It->TestRole != EPDOTYQuestTestRole::NPC && It->IsAvailable())
    {
     PC->GetPawn()->SetActorLocation(It->GetActorLocation() + FVector(-100, 0, 100));
     if (Context->ItemCaptureStep == 1)
     {
      Context->Test->TestFalse(TEXT("Item name plate hidden"), It->WorldLabel->IsVisible());
      Context->Test->TestTrue(TEXT("Item collection prompt visible"), It->WorldInteraction->IsVisible());
      FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Automation/OTYScreenItemPrompt.png"), true, false);
     }
     ++Context->ItemCaptureStep; Context->NextAt = Now + .3; return false;
    }
  }
  for (TActorIterator<APDOTYQuestTestActor> It(World); It; ++It)
  {
   if (It->TestRole == EPDOTYQuestTestRole::NPC) continue;
   PC->GetPawn()->SetActorLocation(It->GetActorLocation() + FVector(0, 0, 100));
   Context->Test->TestTrue(TEXT("E collects persisted map material"), PC->TryTestInteract());
   Context->Test->TestFalse(TEXT("Pickup cannot be duplicated"), It->IsAvailable());
  }
  Context->Test->TestEqual(TEXT("Map has three inventory materials"), NPC->GetTestSnapshot().InventoryMaterials, 3);
  Context->Test->TestEqual(TEXT("Map has two warehouse materials"), NPC->GetTestSnapshot().WarehouseMaterials, 2);
 }
 else
 {
  Context->Test->TestFalse(TEXT("Final close restores input"), PC->IsMoveInputIgnored());
  return true;
 }
 ++Context->Step; Context->NextAt = Now + .5;
 return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOTYQuestMapFlowTest, "PADO.UI.QuestMap.StandaloneFlow",
 EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDOTYQuestMapFlowTest::RunTest(const FString&)
{
 auto Context = MakeShared<FOTYMapContext>(); Context->Test = this;
 for (const auto& WorldContext : GEngine->GetWorldContexts())
  if (WorldContext.World() && WorldContext.World()->IsGameWorld() && WorldContext.World()->GetMapName().EndsWith(TEXT("L_Test_OTY")))
   Context->World = WorldContext.World();
 if (!Context->World.IsValid()) { AddError(TEXT("Run this test in standalone L_Test_OTY")); return false; }
 Context->Deadline = FPlatformTime::Seconds() + 20;
 ADD_LATENT_AUTOMATION_COMMAND(FOTYMapFlow(Context));
 return true;
}
#endif
