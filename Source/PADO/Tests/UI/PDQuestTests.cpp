#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/Testing/PDOTYQuestTestActor.h"
#include "UI/Testing/PDOTYQuestTestGameMode.h"
#include "UI/Testing/PDOTYQuestTestPlayerController.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/Pawn.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestStateTest, "PADO.UI.Quest.RequestState",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDQuestStateTest::RunTest(const FString&)
{
 auto* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/UI/Testing/DT_OTY_TestQuests.DT_OTY_TestQuests"));
 if (!TestNotNull(TEXT("Test quest data table loads"), Table)) return false;
 auto* Row = Table->FindRow<FPDQuestDefinition>(TEXT("FirstRecovery"), TEXT("Automation"));
 if (!TestNotNull(TEXT("First recovery row"), Row)) return false;
 TestEqual(TEXT("Five materials"), Row->RequiredQuantity, 5);
 TestEqual(TEXT("Twelve ammo reward"), Row->RewardQuantity, 12);
 TestFalse(TEXT("Localized quest title exists"), Row->Title.IsEmpty());
 FPDQuestSnapshot State; State.Definition = *Row;
 auto* VM = NewObject<UPDQuestViewModel>(); VM->AddToRoot();
 TestTrue(TEXT("Valid authoring data accepted"), VM->SetSnapshot(State));
 TestFalse(TEXT("UI cannot accept without processor"), VM->RequestAction());
 FPDQuestRequest Pending;
 VM->OnNativeRequest.AddLambda([&Pending](const FPDQuestRequest& Request) { Pending = Request; });
 TestTrue(TEXT("Accept request dispatched"), VM->RequestAction());
 TestFalse(TEXT("Request itself does not accept"), VM->Snapshot.bAccepted);
 TestFalse(TEXT("Duplicate input refused"), VM->RequestAction());
 TestFalse(TEXT("Unmatched response ignored"), VM->CompleteRequest(FGuid::NewGuid(), true, FText(), State));
 State.bAccepted = true; ++State.Revision;
 TestTrue(TEXT("Authoritative accept response"), VM->CompleteRequest(Pending.RequestId, true, FText(), State));
 TestFalse(TEXT("Insufficient materials disable submit"), VM->RequestAction());
 State.InventoryMaterials = 3; State.WarehouseMaterials = 2; ++State.Revision;
 VM->SetSnapshot(State);
 TestTrue(TEXT("Submit now allowed"), VM->RequestAction());
 TestEqual(TEXT("Submit operation"), Pending.Operation, EPDQuestOperation::Submit);
 TestFalse(TEXT("UI did not consume materials"), VM->Snapshot.bCompleted);
 TestTrue(TEXT("Failure preserves owned resources"), VM->CompleteRequest(Pending.RequestId, false, FText(), State));
 TestEqual(TEXT("Inventory quantity unchanged"), VM->Snapshot.InventoryMaterials, 3);
 TestTrue(TEXT("Retry after explicit failure"), VM->RequestAction());
 TestFalse(TEXT("Stale success rejected"), VM->CompleteRequest(Pending.RequestId, true, FText(), State));
 TestFalse(TEXT("Invalid response requires refresh"), VM->bKnown);
 VM->DeinitializeViewModel(); VM->RemoveFromRoot();
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestFixtureTest, "PADO.UI.Quest.TestFixture",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDQuestFixtureTest::RunTest(const FString&)
{
 auto* Instance = NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
 UWorld* World = Instance->GetWorld();
 World->GetWorldSettings()->DefaultGameMode = APDOTYQuestTestGameMode::StaticClass();
 World->SetGameMode(FURL());
 auto* NPC = World->SpawnActor<APDOTYQuestTestActor>();
 NPC->QuestTable = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/UI/Testing/DT_OTY_TestQuests.DT_OTY_TestQuests"));
 auto State = NPC->GetTestSnapshot();
 TestTrue(TEXT("Fixture has valid data"), UPDQuestViewModel::IsValidSnapshot(State));
 FPDQuestRequest Request; Request.RequestId = FGuid::NewGuid(); Request.QuestId = State.Definition.QuestId;
 Request.Revision = State.Revision; Request.Operation = EPDQuestOperation::Submit;
 TestFalse(TEXT("Cannot submit before accept"), NPC->ApplyTestRequest(Request));
 Request.Operation = EPDQuestOperation::Accept;
 TestTrue(TEXT("Accept once"), NPC->ApplyTestRequest(Request));
 TestFalse(TEXT("Replayed accept refused"), NPC->ApplyTestRequest(Request));
 Request.Revision = NPC->GetTestSnapshot().Revision; Request.Operation = EPDQuestOperation::Submit;
 TestFalse(TEXT("Insufficient submit does not mutate"), NPC->ApplyTestRequest(Request));
 for (int32 I = 0; I < 3; ++I) TestTrue(TEXT("Inventory material collected"), NPC->AddTestMaterial(EPDOTYQuestTestRole::InventoryMaterial));
 for (int32 I = 0; I < 4; ++I) TestTrue(TEXT("Warehouse material collected"), NPC->AddTestMaterial(EPDOTYQuestTestRole::WarehouseMaterial));
 TestFalse(TEXT("Stale request refused"), NPC->ApplyTestRequest(Request));
 Request.Revision = NPC->GetTestSnapshot().Revision;
 TestTrue(TEXT("Complete quest"), NPC->ApplyTestRequest(Request));
 State = NPC->GetTestSnapshot();
 TestEqual(TEXT("Inventory consumed first"), State.InventoryMaterials, 0);
 TestEqual(TEXT("Only remainder from warehouse"), State.WarehouseMaterials, 2);
 TestEqual(TEXT("Reward in fixture warehouse"), State.WarehouseReward, 12);
 Request.Revision = State.Revision;
 TestFalse(TEXT("Completed quest cannot reward twice"), NPC->ApplyTestRequest(Request));
 TestEqual(TEXT("Reward remains 12"), NPC->GetTestSnapshot().WarehouseReward, 12);
 auto* Controller = World->SpawnActor<APDOTYQuestTestPlayerController>();
 Controller->SetAsLocalPlayerController();
 auto* Pawn = World->SpawnActor<APawn>(); Controller->Possess(Pawn);
 auto* Pickup = World->SpawnActor<APDOTYQuestTestActor>();
 Pickup->TestRole = EPDOTYQuestTestRole::InventoryMaterial;
 Pickup->SetActorLocation(FVector(100, 0, 0));
 NPC->SetActorLocation(FVector(500, 0, 0));
 TestTrue(TEXT("E interaction selects nearby material"), Controller->TryTestInteract());
 TestFalse(TEXT("Collected material cannot be collected twice"), Pickup->IsAvailable());
 TestFalse(TEXT("Out of range NPC cannot interact"), Controller->TryTestInteract());
 World->DestroyActor(Controller); World->DestroyActor(Pawn); World->DestroyActor(Pickup); World->DestroyActor(NPC);
 Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot();
 return true;
}
#endif
