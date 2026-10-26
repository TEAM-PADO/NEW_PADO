#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Misc/AutomationTest.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "NPC/PDMultiplayerNPC.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCampStashConnectionTest, "PADO.Core.Camp.StashWithoutNPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCampStashConnectionTest::RunTest(const FString&)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	APDStationGameState* Camp = World->SpawnActor<APDStationGameState>();
	World->SetGameState(Camp);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->Possess(Body);
	UPDInventoryCommandComponent* Commands = Controller->GetInventoryCommandComponent();
	FPDStationSnapshot* Snapshot = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))
		->ContainerPtrToValuePtr<FPDStationSnapshot>(Camp);
	FPDStationParticipant& Participant = Snapshot->Participants.AddDefaulted_GetRef();
	Participant.PlayerState = Controller->PlayerState;
	UPDStashAccessComponent* Access = UPDStashAccessComponent::FindInventoryStash(World);
	if (TestNotNull(TEXT("Camp supplies a stash without a keeper or placed actor"), Access))
	{
		TestTrue(TEXT("The shared access point belongs to the camp"), Access->GetOwner() == Camp && Access->IsOpenWithInventory());
		Commands->RequestOpenInventoryStash();
		TestTrue(TEXT("Inventory opens the local player's stash"), Commands->GetOpenedStashAccess() == Access);
		Participant.bReady = true;
		TestFalse(TEXT("Ready locks stash"), Commands->CanAccessStash(*Access));
		Participant.bReady = false;
		Participant.bLeaving = true;
		TestFalse(TEXT("Leaving locks stash"), Commands->CanAccessStash(*Access));
		Participant.bLeaving = false;
		Snapshot->Phase = EPDStationPhase::Closing;
		TestFalse(TEXT("Session closing locks stash"), Commands->CanAccessStash(*Access));
		Snapshot->Phase = EPDStationPhase::StationOpen;
		TestTrue(TEXT("Open camp restores access"), Commands->CanAccessStash(*Access));
		Commands->CloseContainer();
		World->SetGameState(World->SpawnActor<APDRaidGameState>());
		TestNull(TEXT("Raid cannot discover a camp stash left in the world"), UPDStashAccessComponent::FindInventoryStash(World));
		TestFalse(TEXT("Raid rejects direct access to an old camp component"), Commands->ServerOpenStash(Access));
	}
	APDMultiplayerNPC* Legacy = World->SpawnActor<APDMultiplayerNPC>();
	FPDInteractionContextStruct Interaction;
	Interaction.Instigator = Body;
	TestFalse(TEXT("Legacy base NPC cannot offer room entry"), Legacy->CanInteract_Implementation(Interaction));
	TestFalse(TEXT("Legacy base NPC cannot open room UI directly"), Legacy->Interact_Implementation(Interaction));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
