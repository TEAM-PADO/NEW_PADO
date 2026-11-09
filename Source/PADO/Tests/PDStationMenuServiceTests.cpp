#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/PDServiceNPC.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationMenuServiceTest, "PADO.NPC.Service.StationMenuAccess",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationMenuServiceTest::RunTest(const FString&)
{
    FWorldContext* Context=nullptr;
    UWorld* World=PDTestWorldUtils::CreateInitializedTestWorld(Context);
    if (!TestNotNull(TEXT("World"),World)) return false;
    auto* Controller=World->SpawnActor<APDPlayerController>();
    auto* Body=PDCharacterTestUtils::SpawnPlayerCharacter(World);
    Controller->PlayerState=Body->GetPlayerState();
    Controller->Possess(Body);
    auto* Commands=Controller->GetInventoryCommandComponent();
    auto* NPC=World->SpawnActor<APDServiceNPC>(FVector(10000,0,0),FRotator::ZeroRotator);
    auto* Table=NewObject<UDataTable>();
    Table->RowStruct=FPDNPCData::StaticStruct();
    Table->AddRow(TEXT("NPC_Supplier"),FPDNPCData());
    NPC->SetData(Table,TEXT("NPC_Supplier"));
    NPC->Tags.Add(TEXT("PD.Station.MenuService"));
    TestFalse(TEXT("Tag cannot grant access outside a station"),Commands->CanAccessService(*NPC));
    auto* Station=World->SpawnActor<APDStationGameState>();
    World->SetGameState(Station);
    auto* Property=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"));
    auto* Snapshot=Property->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
    Snapshot->Phase=EPDStationPhase::StationOpen;
    TestFalse(TEXT("Non-member rejected"),Commands->CanAccessService(*NPC));
    FPDStationParticipant Member;
    Member.PlayerState=Controller->PlayerState;
    Snapshot->Participants={Member};
    TestTrue(TEXT("Placed menu NPC can be used while pawn stays in the bay"),Commands->CanAccessService(*NPC));
    auto* Duplicate=World->SpawnActor<APDServiceNPC>();
    Duplicate->SetData(Table,TEXT("NPC_Supplier"));
    Duplicate->Tags.Add(TEXT("PD.Station.MenuService"));
    Commands->RequestOpenStationService(TEXT("NPC_Supplier"));
    TestNull(TEXT("Ambiguous NPC authoring fails closed"),Commands->GetOpenedService());
    Duplicate->Destroy();
    Commands->RequestOpenStationService(TEXT("Unknown"));
    TestNull(TEXT("Unknown ID cannot open an arbitrary actor"),Commands->GetOpenedService());
    Commands->RequestOpenStationService(TEXT("NPC_Supplier"));
    TestEqual(TEXT("Server resolves the real supplier"),Commands->GetOpenedService(),static_cast<AActor*>(NPC));
    Snapshot->Participants[0].bLeaving=true;
    TestFalse(TEXT("Leaving member loses access"),Commands->CanAccessService(*NPC));
    Snapshot->Participants[0].bLeaving=false;
    Snapshot->Phase=EPDStationPhase::Starting;
    TestFalse(TEXT("Closing station loses access"),Commands->CanAccessService(*NPC));
    Snapshot->Phase=EPDStationPhase::StationOpen;
    NPC->Tags.Reset();
    TestFalse(TEXT("Ordinary NPC retains distance validation"),Commands->CanAccessService(*NPC));
    PDTestWorldUtils::DestroyTestWorld(World);
    return true;
}
#endif
