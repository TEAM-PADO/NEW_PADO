#include "UI/Testing/PDOTYQuestTestActor.h"
#include "UI/Testing/PDOTYQuestTestGameMode.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/NPC/Quest/PDNPCQuestWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/PDUISubsystem.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "UI/Testing/PDOTYInteractionPrompt.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/DataTable.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "UObject/ConstructorHelpers.h"

APDOTYQuestTestActor::APDOTYQuestTestActor()
{
 RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
 Mannequin = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mannequin"));
 Mannequin->SetupAttachment(RootComponent);
 Mannequin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 static ConstructorHelpers::FObjectFinder<USkeletalMesh> Mesh(TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin"));
 if (Mesh.Succeeded()) Mannequin->SetSkeletalMesh(Mesh.Object);
 Material = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Material"));
 Material->SetupAttachment(RootComponent);
 static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
 if (Cube.Succeeded()) Material->SetStaticMesh(Cube.Object);
 Material->SetRelativeScale3D(FVector(.4));
 Material->SetRelativeLocation(FVector(0, 0, 25));
 Material->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
 Label->SetupAttachment(RootComponent);
 Label->SetHorizontalAlignment(EHTA_Center);
 Label->SetWorldSize(20);
 Label->SetTextRenderColor(FColor::Cyan);
 // Keep the legacy component for existing fixture serialization; never draw its font atlas.
 Label->SetVisibility(false);
 Label->SetHiddenInGame(true);
 WorldLabel = CreateDefaultSubobject<UWidgetComponent>(TEXT("WorldLabel"));
 WorldLabel->SetupAttachment(RootComponent);
 WorldLabel->SetWidgetSpace(EWidgetSpace::Screen);
 WorldLabel->SetWidgetClass(UPDOTYInteractionPrompt::StaticClass());
 WorldLabel->SetDrawAtDesiredSize(true);
 WorldLabel->SetDrawSize(FVector2D(400, 120));
 WorldLabel->SetPivot(FVector2D(.5, 1));
 WorldLabel->SetRelativeScale3D(FVector::OneVector);
 WorldLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 WorldLabel->SetWindowFocusable(false);
 WorldLabel->SetTwoSided(true);
 WorldInteraction = CreateDefaultSubobject<UWidgetComponent>(TEXT("WorldInteraction"));
 WorldInteraction->SetupAttachment(RootComponent);
 WorldInteraction->SetWidgetSpace(EWidgetSpace::Screen);
 WorldInteraction->SetWidgetClass(UPDOTYInteractionPrompt::StaticClass());
 WorldInteraction->SetDrawAtDesiredSize(true);
 WorldInteraction->SetDrawSize(FVector2D(600, 180));
 WorldInteraction->SetPivot(FVector2D(.5, .5));
 WorldInteraction->SetRelativeScale3D(FVector::OneVector);
 WorldInteraction->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 WorldInteraction->SetWindowFocusable(false);
 WorldInteraction->SetTwoSided(true);
 PrimaryActorTick.bCanEverTick = true;
}
void APDOTYQuestTestActor::OnConstruction(const FTransform& Transform) { Super::OnConstruction(Transform); ConfigureTestActor(); }
void APDOTYQuestTestActor::ConfigureTestActor()
{
 const bool bNPC = TestRole == EPDOTYQuestTestRole::NPC;
 // Preserve existing serialized components while switching their rendering space.
 WorldLabel->SetWidgetSpace(EWidgetSpace::Screen);
 WorldInteraction->SetWidgetSpace(EWidgetSpace::Screen);
 Mannequin->SetVisibility(bNPC);
 Material->SetVisibility(!bNPC);
 Label->SetVisibility(false);
 Label->SetHiddenInGame(true);
 WorldLabel->SetRelativeLocation(FVector(0, 0, 200));
 WorldLabel->SetRelativeScale3D(FVector::OneVector);
 WorldLabel->SetVisibility(false);
 WorldInteraction->SetRelativeLocation(FVector(0, 0, bNPC ? 115 : 65));
 WorldInteraction->SetRelativeScale3D(FVector::OneVector);
 WorldInteraction->SetVisibility(false);
 Label->SetRelativeLocation(FVector(0, 0, bNPC ? 210 : 75));
 Label->SetText(UPDQuestViewModel::Text(bNPC ? TEXT("Test.NPCLabel") :
  TestRole == EPDOTYQuestTestRole::InventoryMaterial ? TEXT("Test.InventoryMaterial") : TEXT("Test.WarehouseMaterial")));
}
void APDOTYQuestTestActor::BeginPlay()
{
 Super::BeginPlay();
 ConfigureTestActor();
 WorldLabel->InitWidget();
 if (auto* Card = Cast<UPDOTYInteractionPrompt>(WorldLabel->GetUserWidgetObject()))
 {
  Card->TakeWidget();
  Card->SetName(TestRole == EPDOTYQuestTestRole::NPC ? UPDQuestViewModel::Text(TEXT("Test.NPCLabel")) : FText());
  Card->SetPrompt(FText(), false);
 }
 WorldInteraction->InitWidget();
 if (auto* Card = Cast<UPDOTYInteractionPrompt>(WorldInteraction->GetUserWidgetObject()))
 {
  Card->TakeWidget();
  Card->SetName(FText());
  Card->SetPrompt(FText(), false);
 }
}
void APDOTYQuestTestActor::Tick(float DeltaTime)
{
 Super::Tick(DeltaTime);
 if (auto* PC = GetWorld()->GetFirstPlayerController())
  if (PC->PlayerCameraManager)
  {

   const FVector Side = PC->PlayerCameraManager->GetCameraRotation().RotateVector(FVector(0, 1, 0)).GetSafeNormal2D() * 40.f;
   WorldInteraction->SetWorldLocation(GetActorLocation() + FVector(0, 0, TestRole == EPDOTYQuestTestRole::NPC ? 115 : 65) + Side);
  }
}
void APDOTYQuestTestActor::SetInteractionHighlighted(bool bHighlighted)
{
 const bool bShow = bHighlighted && IsAvailable();
 const auto* PC = GetWorld()->GetFirstPlayerController();
 const bool bNameVisible = bShow && TestRole == EPDOTYQuestTestRole::NPC && IsAnchorVisible(PC, WorldLabel->GetComponentLocation());
 const bool bActionVisible = bShow && IsAnchorVisible(PC, WorldInteraction->GetComponentLocation());
 WorldLabel->SetVisibility(bNameVisible);
 WorldInteraction->SetVisibility(bActionVisible);
 if (auto* Card = Cast<UPDOTYInteractionPrompt>(WorldInteraction->GetUserWidgetObject()))
  Card->SetPrompt(UPDQuestViewModel::Text(TestRole == EPDOTYQuestTestRole::NPC ? TEXT("Prompt.Talk") : TEXT("Prompt.Collect")), bActionVisible);
}
bool APDOTYQuestTestActor::IsAnchorVisible(const APlayerController* Player, const FVector& Anchor) const
{
 if (!Player || !Player->PlayerCameraManager || !Player->GetPawn()) return false;
 FVector2D ScreenPosition;
 int32 Width = 0, Height = 0;
 Player->GetViewportSize(Width, Height);
 if (!Player->ProjectWorldLocationToScreen(Anchor, ScreenPosition, true) ||
  ScreenPosition.X < 0 || ScreenPosition.Y < 0 || ScreenPosition.X >= Width || ScreenPosition.Y >= Height) return false;
 FCollisionQueryParams Params(SCENE_QUERY_STAT(OTYPromptVisibility), false);
 Params.AddIgnoredActor(this);
 Params.AddIgnoredActor(Player->GetPawn());
 FHitResult Hit;
 return !GetWorld()->LineTraceSingleByChannel(Hit, Player->PlayerCameraManager->GetCameraLocation(), Anchor, ECC_Visibility, Params);
}
bool APDOTYQuestTestActor::IsInteractionHighlighted() const
{
 const auto* Card = Cast<UPDOTYInteractionPrompt>(WorldInteraction->GetUserWidgetObject());
 return Card && Card->IsPromptVisible();
}
bool APDOTYQuestTestActor::IsTestWorld() const
{
 return GetWorld() && GetNetMode() == NM_Standalone && Cast<APDOTYQuestTestGameMode>(GetWorld()->GetAuthGameMode());
}
bool APDOTYQuestTestActor::IsScreenOpen() const { return Screen.IsValid() && Screen->IsActivated(); }
FPDQuestSnapshot APDOTYQuestTestActor::GetTestSnapshot() const
{
 FPDQuestSnapshot Result;
 if (QuestTable)
  if (const auto* Row = QuestTable->FindRow<FPDQuestDefinition>(QuestRowName, TEXT("OTYTest"))) Result.Definition = *Row;
 Result.Revision = Revision; Result.bAccepted = bAccepted; Result.bCompleted = bCompleted;
 Result.InventoryMaterials = InventoryCount; Result.WarehouseMaterials = WarehouseCount; Result.WarehouseReward = RewardCount;
 return Result;
}
bool APDOTYQuestTestActor::AddTestMaterial(EPDOTYQuestTestRole Source)
{
 if (!IsTestWorld() || TestRole != EPDOTYQuestTestRole::NPC || Source == EPDOTYQuestTestRole::NPC || Revision == MAX_int64) return false;
 int32& Count = Source == EPDOTYQuestTestRole::InventoryMaterial ? InventoryCount : WarehouseCount;
 if (Count == MAX_int32) return false;
 ++Count; ++Revision;
 if (Model.IsValid()) Model->SetSnapshot(GetTestSnapshot());
 return true;
}
bool APDOTYQuestTestActor::ApplyTestRequest(const FPDQuestRequest& Request)
{
 const auto State = GetTestSnapshot();
 if (!IsTestWorld() || TestRole != EPDOTYQuestTestRole::NPC || !Request.RequestId.IsValid() ||
  !UPDQuestViewModel::IsValidSnapshot(State) || Request.QuestId != State.Definition.QuestId || Request.Revision != Revision ||
  bCompleted || Revision == MAX_int64) return false;
 if (Request.Operation == EPDQuestOperation::Accept)
 {
  if (bAccepted) return false;
  bAccepted = true;
 }
 else if (Request.Operation == EPDQuestOperation::Submit)
 {
  const int32 Required = State.Definition.RequiredQuantity;
  if (!bAccepted || static_cast<int64>(InventoryCount) + WarehouseCount < Required ||
   static_cast<int64>(RewardCount) + State.Definition.RewardQuantity > MAX_int32) return false;
  const int32 FromInventory = FMath::Min(InventoryCount, Required);
  InventoryCount -= FromInventory;
  WarehouseCount -= Required - FromInventory;
  RewardCount += State.Definition.RewardQuantity;
  bCompleted = true;
 }
 else return false;
 ++Revision;
 return true;
}
void APDOTYQuestTestActor::HandleRequest(const FPDQuestRequest& Request)
{
 if (!Model.IsValid()) return;
 const bool bNear = RequestPlayer.IsValid() && RequestPlayer->GetPawn() && IsScreenOpen() &&
  FVector::DistSquared(GetActorLocation(), RequestPlayer->GetPawn()->GetActorLocation()) <= FMath::Square(200.);
 const bool bSuccess = bNear && ApplyTestRequest(Request);
 Model->CompleteRequest(Request.RequestId, bSuccess, UPDQuestViewModel::Text(!bNear ? TEXT("Status.OutOfRange") :
  !bSuccess ? TEXT("Status.Failed") : bCompleted ? TEXT("Status.Completed") : TEXT("Status.Accepted")), GetTestSnapshot());
}
bool APDOTYQuestTestActor::Interact(APlayerController* Player)
{
 if (!IsTestWorld() || !Player || !Player->IsLocalController() || !Player->GetPawn() || bCollected ||
  FVector::DistSquared(GetActorLocation(), Player->GetPawn()->GetActorLocation()) > FMath::Square(200.)) return false;
 for (TActorIterator<APDOTYQuestTestActor> It(GetWorld()); It; ++It) if (It->IsScreenOpen()) return false;
 if (TestRole != EPDOTYQuestTestRole::NPC)
 {
  for (TActorIterator<APDOTYQuestTestActor> It(GetWorld()); It; ++It)
   if (It->TestRole == EPDOTYQuestTestRole::NPC && It->AddTestMaterial(TestRole))
   { bCollected = true; SetActorHiddenInGame(true); SetActorEnableCollision(false); return true; }
  return false;
 }
 auto* Local = Player->GetLocalPlayer();
 auto* UI = Local ? Local->GetSubsystem<UPDUISubsystem>() : nullptr;
 if (!UI || !UPDQuestViewModel::IsValidSnapshot(GetTestSnapshot())) return false;
 auto* ShellClass = LoadClass<UPDNPCTradeWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCTrade.WBP_NPCTrade_C"));
 auto* QuestClass = LoadClass<UPDNPCQuestWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCQuest.WBP_NPCQuest_C"));
 if (!ShellClass || !QuestClass) return false;
 auto* VM = UI->FindOrCreateViewModel<UPDQuestViewModel>();
 if (Model.IsValid()) Model->OnNativeRequest.RemoveAll(this);
 Model = VM; RequestPlayer = Player;
 VM->ClearContext(); VM->OnNativeRequest.RemoveAll(this);
 VM->OnNativeRequest.AddUObject(this, &ThisClass::HandleRequest);
 VM->SetSnapshot(GetTestSnapshot());
 auto* Shell = Cast<UPDNPCTradeWidget>(UI->PushWidgetToLayer(EPDUILayer::Menu, ShellClass));
 if (!Shell) { VM->OnNativeRequest.RemoveAll(this); return false; }
 Screen = Shell;
 auto* Quest = CreateWidget<UPDNPCQuestWidget>(Player, QuestClass);
 Quest->bTestMode = true;
 Shell->SetQuestWidget(Quest); Shell->ShowTradeTab();
 return true;
}
void APDOTYQuestTestActor::EndPlay(const EEndPlayReason::Type Reason)
{
 if (Model.IsValid()) { Model->OnNativeRequest.RemoveAll(this); Model->ClearContext(); }
 Super::EndPlay(Reason);
}
