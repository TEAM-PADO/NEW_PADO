#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/PDServiceNPC.h"
#include "Character/PDPlayerController.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Core/Station/PDStationGameState.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"

namespace PDServiceServerTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Target, "Test.Service.Target");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceServerBoundaryTest, "PADO.NPC.Service.ServerBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDServiceServerBoundaryTest::RunTest(const FString&)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	if (!TestNotNull(TEXT("Controller creates NPC endpoint"), Service))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	FPDServiceRequest Request;
	Request.RequestId = 1;
	Request.Service = EPDServiceType::Buy;
	Request.NpcId = TEXT("NPC_Test");
	Request.TargetId = PDServiceServerTests::Target;
	TestTrue(TEXT("Endpoint replicates"), Service->GetIsReplicated());
	const FPDServiceResult First = Service->HandleRequest(Request);
	TestTrue(TEXT("No station rejects"), First.Code == EPDServiceResultCode::NotInCamp);
	Request.Quantity = -1;
	const FPDServiceResult Replayed = Service->HandleRequest(Request);
	TestTrue(TEXT("Duplicate replays original rejection even if payload changes"), Replayed.Code == First.Code && Replayed.Error == First.Error);
	Request.RequestId = 0;
	TestTrue(TEXT("Zero ID rejected without poisoning cache"), Service->HandleRequest(Request).Code == EPDServiceResultCode::InvalidRequest && Service->HighestRequestId == 1);
	Request.RequestId = 2;
	TestTrue(TEXT("Negative quantity rejected"), Service->HandleRequest(Request).Code == EPDServiceResultCode::InvalidRequest);
	Request.Quantity = 1;

	APDStationGameState* Station = World->SpawnActor<APDStationGameState>();
	World->SetGameState(Station);
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->Possess(Body);
	const FStructProperty* SnapshotProperty = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"));
	FPDStationSnapshot* Snapshot = SnapshotProperty->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	FPDStationParticipant Participant;
	Participant.PlayerState = Controller->PlayerState;
	Snapshot->Participants = {Participant};
	Snapshot->Phase = EPDStationPhase::StationOpen;
	Request.RequestId++;
	TestTrue(TEXT("Uninitialized profile rejected"), Service->HandleRequest(Request).Error.Contains(TEXT("profile")));
	Snapshot->Participants[0].bReady = true;
	Request.RequestId++;
	TestTrue(TEXT("Ready rejects before profile check"), Service->HandleRequest(Request).Code == EPDServiceResultCode::ReadyLocked);
	Snapshot->Participants[0].bReady = false;
	Snapshot->Participants[0].bLeaving = true;
	Request.RequestId++;
	TestTrue(TEXT("Leaving player rejects"), Service->HandleRequest(Request).Code == EPDServiceResultCode::NotInCamp);
	Snapshot->Participants[0].bLeaving = false;
	const FBoolProperty* ProfileReady = FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"));
	ProfileReady->SetPropertyValue_InContainer(Controller, true);
	Request.RequestId++;
	TestTrue(TEXT("Closed NPC session rejects"), Service->HandleRequest(Request).Error.Contains(TEXT("NPC session")));
	APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>(FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator);
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FPDNPCData::StaticStruct();
	FPDNPCData Data;
	Data.Services = {EPDNPCService::Buy};
	Table->AddRow(Request.NpcId, Data);
	NPC->SetData(Table, Request.NpcId);
	UPDInventoryCommandComponent* Inventory = Controller->GetInventoryCommandComponent();
	TestTrue(TEXT("Open nearby NPC"), Inventory->ServerOpenService(NPC));
	Request.RequestId++;
	const FPDServiceResult Planned = Service->HandleRequest(Request);
	TestTrue(TEXT("Valid entry rejects unavailable inventory/definitions"), Planned.Code == EPDServiceResultCode::InvalidRequest && Planned.Error.Contains(TEXT("unavailable")));
	TestTrue(TEXT("No grant/save/revision invented"), Planned.DeliveredTo == EPDServiceDelivery::None && Planned.SaveState == EPDServiceSaveState::None && Planned.NewRevision == 0);
	Request.Service = EPDServiceType::Craft;
	Request.RequestId++;
	TestTrue(TEXT("NPC service mismatch rejects"), Service->HandleRequest(Request).Error.Contains(TEXT("does not offer")));
	Request.Service = EPDServiceType::Buy;
	NPC->SetActorLocation(FVector(10000.f, 0.f, 0.f));
	Request.RequestId++;
	TestTrue(TEXT("Distance rechecked on execution"), Service->HandleRequest(Request).Error.Contains(TEXT("inaccessible")));
	NPC->SetActorLocation(FVector(100.f, 0.f, 0.f));
	Request.NpcId = TEXT("NPC_Other");
	Request.RequestId++;
	TestTrue(TEXT("NPC ID spoof rejects"), Service->HandleRequest(Request).Error.Contains(TEXT("mismatched")));
	Request.NpcId = TEXT("NPC_Test");
	Request.Service = static_cast<EPDServiceType>(255);
	Request.RequestId++;
	TestTrue(TEXT("Unknown enum rejects"), Service->HandleRequest(Request).Code == EPDServiceResultCode::InvalidRequest);
	Request.Service = EPDServiceType::Buy;
	for (int32 Index = 0; Index < UPDServiceComponent::ResultCacheCapacity + 1; ++Index)
	{
		Request.RequestId++;
		Service->HandleRequest(Request);
	}
	TestEqual(TEXT("Cache is bounded"), Service->RecentResults.Num(), UPDServiceComponent::ResultCacheCapacity);
	Request.RequestId = 1;
	const FPDServiceResult Expired = Service->HandleRequest(Request);
	TestTrue(TEXT("Evicted ID never re-executes or claims success"), Expired.Code == EPDServiceResultCode::InvalidRequest && Expired.Error.Contains(TEXT("expired")));
	APDPlayerController* Other = World->SpawnActor<APDPlayerController>();
	UPDServiceComponent* OtherService = Other->FindComponentByClass<UPDServiceComponent>();
	TestEqual(TEXT("Player histories are isolated"), OtherService->HighestRequestId, static_cast<int64>(0));
	TestFalse(TEXT("No local endpoint accepts an unrelated remote request"), NewObject<UPDServiceComponent>()->SendServiceRequest(Request));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
