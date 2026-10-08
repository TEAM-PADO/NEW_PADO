#include "UI/Testing/PDOTYQuestTestPlayerController.h"
#include "UI/Testing/PDOTYQuestTestActor.h"
#include "UI/Testing/PDOTYQuestTestGameMode.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/Testing/PDOTYInteractionPrompt.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "InputCoreTypes.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/UnrealType.h"

void APDOTYQuestTestPlayerController::SetupInputComponent()
{
 // Reuse the production controller bindings and its configured input assets.
 // Copy input references only; production controller/Blueprint assets remain unchanged.
 if (const auto* Class = LoadClass<APDPlayerController>(nullptr, TEXT("/Game/PADO/Player/BP_PADOPlayerController.BP_PADOPlayerController_C")))
 {
  const auto* Defaults = Class->GetDefaultObject<APDPlayerController>();
  for (TFieldIterator<FObjectProperty> It(APDPlayerController::StaticClass()); It; ++It)
  {
   if (It->PropertyClass->IsChildOf(UInputAction::StaticClass()) || It->PropertyClass->IsChildOf(UInputMappingContext::StaticClass()))
    It->CopyCompleteValue_InContainer(this, Defaults);
  }
 }
 Super::SetupInputComponent();
 InputComponent->BindKey(EKeys::E, IE_Pressed, this, &ThisClass::HandleTestInteract);
}

APDOTYQuestTestActor* APDOTYQuestTestPlayerController::FindNearestTestActor() const
{
 if (!GetPawn() || GetNetMode() != NM_Standalone || !Cast<APDOTYQuestTestGameMode>(GetWorld()->GetAuthGameMode()) || IsMoveInputIgnored()) return nullptr;
 APDOTYQuestTestActor* Nearest = nullptr;
 double Distance = FMath::Square(200.);
 for (TActorIterator<APDOTYQuestTestActor> It(GetWorld()); It; ++It)
 {
  if (It->IsScreenOpen()) return nullptr;
  const double Candidate = FVector::DistSquared(It->GetActorLocation(), GetPawn()->GetActorLocation());
  if (It->IsAvailable() && Candidate <= Distance) { Nearest = *It; Distance = Candidate; }
 }
 return Nearest;
}
bool APDOTYQuestTestPlayerController::TryTestInteract()
{
 if (auto* Actor = FindNearestTestActor()) return Actor->Interact(this);
 return false;
}
void APDOTYQuestTestPlayerController::HandleTestInteract() { TryTestInteract(); }
void APDOTYQuestTestPlayerController::PlayerTick(float DeltaTime)
{
 Super::PlayerTick(DeltaTime);
 if (!IsLocalController() || !GetLocalPlayer()) return;
 auto* Actor = FindNearestTestActor();
 for (TActorIterator<APDOTYQuestTestActor> It(GetWorld()); It; ++It)
  It->SetInteractionHighlighted(*It == Actor);
}
bool APDOTYQuestTestPlayerController::IsInteractionPromptVisible() const
{
 for (TActorIterator<APDOTYQuestTestActor> It(GetWorld()); It; ++It)
  if (It->IsInteractionHighlighted()) return true;
 return false;
}
