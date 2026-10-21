#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Character/PDPlayerController.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/PDMultiplayerNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceRequest.h"
#include "OnlineSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace PDCampRoundTrip
{
/** Opt-in standalone NULL-OSS test. Uses a new GUID save slot, never a user's numbered slot. */
class FRun final : public IAutomationLatentCommand
{
public:
	explicit FRun(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		if (FPlatformTime::Seconds() - Started > 180.) return Fail(TEXT("Timed out"));
		UWorld* World = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
			if (Context.WorldType == EWorldType::Game && Context.World()) World = Context.World();
		if (!World || !World->GetGameInstance()) return false;
		UGameInstance* Instance = World->GetGameInstance();
		UPDProfileSubsystem* Profile = Instance->GetSubsystem<UPDProfileSubsystem>();
		UPDGameFlowSubsystem* Flow = Instance->GetSubsystem<UPDGameFlowSubsystem>();
		APDPlayerController* PC = Cast<APDPlayerController>(World->GetFirstPlayerController());
		FString Error;
		if (!Profile || !Flow) return Fail(TEXT("Missing profile/game flow"));
		if (Step == 0)
		{
			IOnlineSubsystem* Online = IOnlineSubsystem::Get();
			if (!Online || Online->GetSubsystemName() != FName(TEXT("NULL"))) return Fail(TEXT("Requires NULL OSS"));
			if (!Flow->IsInMainMenu()) return Fail(TEXT("Start in configured main menu"));
			if (Profile->GetLocalProfileOwnerId(Owner) != EPDProfileResultCode::Success) return Fail(TEXT("No local owner"));
			Slot = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			if (!Profile->CreateProfile(Owner, Slot, Error) || Profile->RequestSave(Error) <= 0) return Fail(Error);
			Next(TEXT("Created isolated profile in main menu"));
		}
		else if (Step == 1 && !Profile->IsBusy() && !Profile->IsDirty())
		{
			Test->TestTrue(TEXT("Selecting data does not enter camp"), Flow->IsInMainMenu());
			FPDSessionSettings Settings;
			Settings.RoomName = TEXT("CampConnectionAudit");
			Settings.bIsLANMatch = true;
			Settings.bUseLobbiesIfAvailable = false;
			Flow->RequestCreateStationSession(Settings, FString());
			Next(TEXT("Requested camp session"));
		}
		else if (Step == 2 && PC && PC->GetPawn() && PC->IsSessionProfileReady() && World->GetGameState<APDStationGameState>())
		{
			if (FParse::Param(FCommandLine::Get(), TEXT("CampAuditPeer")))
			{
				if (World->GetGameState<APDStationGameState>()->GetStationSnapshot().Participants.Num() < 2) return false;
				for (auto It = World->GetPlayerControllerIterator(); It; ++It)
				{
					APDPlayerController* Peer = Cast<APDPlayerController>(It->Get());
					if (!Peer || !Peer->IsSessionProfileReady() || !Peer->GetPawn()) return false;
				}
			}
			Services = PC->FindComponentByClass<UPDServiceComponent>();
			if (!Services.IsValid() || !Services->IsProgressRestored()) return false;
			int32 Count = 0;
			APDServiceNPC* Blacksmith = nullptr;
			for (TActorIterator<APDServiceNPC> It(World); It; ++It)
			{
				++Count;
				Test->TestNotNull(TEXT("Placed NPC has a valid data row"), It->GetData());
				if (It->GetDataHandle().RowName == FName(TEXT("NPC_Blacksmith"))) Blacksmith = *It;
			}
			Test->TestEqual(TEXT("Camp has exactly three service NPCs"), Count, 3);
			Test->TestFalse(TEXT("Camp has no old room NPC"), TActorIterator<APDMultiplayerNPC>(World) ? true : false);
			UPDInventoryCommandComponent* Commands = PC->GetInventoryCommandComponent();
			Commands->RequestOpenInventoryStash();
			if (!Commands->IsStashOpen()) return Fail(TEXT("Camp stash did not open"));
			Test->TestTrue(TEXT("Camp owns the stash access"), Commands->GetOpenedStashAccess()->GetOwner() == World->GetGameState());
			Commands->CloseContainer();
			UPDInventoryComponent* Inventory = PC->GetInventoryCommandComponent()->GetTargetInventory();
			Item = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Pistol.Basic"));
			Inventory->ServerCreateItem(Item, 3);
			Inventory->ServerCreateInStash(Item, 5);
			Carried = Inventory->CountByItemId(Item);
			Stored = Inventory->CountInStash(Item);
			if (FParse::Param(FCommandLine::Get(), TEXT("CampAuditPeer")))
				for (auto It = World->GetPlayerControllerIterator(); It; ++It)
					if (APDPlayerController* Peer = Cast<APDPlayerController>(It->Get()); Peer && Peer != PC)
					{
						UPDInventoryComponent* PeerInventory = Peer->GetInventoryCommandComponent()->GetTargetInventory();
						PeerInventory->ServerCreateItem(Item, 7);
						PeerInventory->ServerCreateInStash(Item, 11);
						if (!Peer->TrySaveProfileCheckpoint(Error)) return Fail(Error);
					}
			if (!Blacksmith) return Fail(TEXT("Blacksmith missing"));
			PC->GetPawn()->SetActorLocation(Blacksmith->GetActorLocation() + FVector(120, 0, 0));
			if (!Commands->ServerOpenService(Blacksmith)) return Fail(TEXT("NPC service did not open"));
			FPDServiceRequest Request;
			Request.RequestId = 1;
			Request.ViewRevision = Services->GetRuntimeState().Revision;
			Request.Service = EPDServiceType::QuestAccept;
			Request.NpcId = TEXT("NPC_Blacksmith");
			Request.DefinitionId = TEXT("Quest_FirstAmmo");
			Services->SendServiceRequest(Request);
			if (!Services->GetRuntimeState().AcceptedQuests.Contains(Request.DefinitionId)) return Fail(TEXT("Actual NPC quest accept failed"));
			Commands->CloseContainer();
			if (!PC->TrySaveProfileCheckpoint(Error)) return Fail(Error);
			Next(TEXT("Camp stash and actual NPC quest connected; checkpoint requested"));
		}
		else if (Step == 3 && !Profile->IsBusy() && !Profile->IsDirty())
		{
			APDStationGameMode* Mode = World->GetAuthGameMode<APDStationGameMode>();
			if (!Mode || !Mode->TrySetPlayerReady(PC, true, Error)) return Fail(Error);
			PC->GetInventoryCommandComponent()->RequestOpenInventoryStash();
			Test->TestFalse(TEXT("Ready blocks stash"), PC->GetInventoryCommandComponent()->IsStashOpen());
			if (!World->GetGameState<APDStationGameState>()->AreAllPlayersReady()) return false;
			if (!Mode->TryApproveRaidStart(PC, Error)) return Fail(Error);
			Next(TEXT("Ready and raid departure approved"));
		}
		else if (Step == 4 && PC && World->GetGameState<APDRaidGameState>() && World->GetGameState<APDRaidGameState>()->HasMatchStarted())
		{
			Test->TestNull(TEXT("Raid has no personal stash"), UPDStashAccessComponent::FindInventoryStash(World));
			Test->TestEqual(TEXT("Carried quantity survived departure"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountByItemId(Item), Carried);
			Test->TestEqual(TEXT("Private stash survived departure"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountInStash(Item), Stored);
			APDRaidGameMode* Mode = World->GetAuthGameMode<APDRaidGameMode>();
			const double End = World->GetGameState()->GetServerWorldTimeSeconds() + 5.;
			for (const FPDRaidParticipant& Participant : World->GetGameState<APDRaidGameState>()->GetRaidParticipants())
				if (!Mode->NotifyExtractionEntered(Participant.PlayerState, TEXT("CampAudit"), 5.f, End)) return Fail(TEXT("Extraction entry rejected"));
			ExtractionEnd = End;
			Next(TEXT("Raid active and extraction started through server rules"));
		}
		else if (Step == 5 && World->GetGameState<APDRaidGameState>() && World->GetGameState()->GetServerWorldTimeSeconds() >= ExtractionEnd)
		{
			for (const FPDRaidParticipant& Participant : World->GetGameState<APDRaidGameState>()->GetRaidParticipants())
				if (!World->GetAuthGameMode<APDRaidGameMode>()->NotifyExtractionStayCompleted(Participant.PlayerState, TEXT("CampAudit")))
					return Fail(TEXT("Extraction completion rejected"));
			Next(TEXT("Extraction completed; waiting for real camp travel"));
		}
		else if (Step == 6 && PC && PC->IsSessionProfileReady() && World->GetGameState<APDStationGameState>()
			&& World->GetGameState<APDStationGameState>()->GetStationSnapshot().Phase == EPDStationPhase::StationOpen && !Profile->IsBusy())
		{
			Test->TestEqual(TEXT("Extracted items returned to camp"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountByItemId(Item), Carried);
			Test->TestEqual(TEXT("Private stash returned to camp"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountInStash(Item), Stored);
			UPDServiceComponent* Restored = PC->FindComponentByClass<UPDServiceComponent>();
			Test->TestTrue(TEXT("NPC quest restored after real map travel"), Restored && Restored->GetRuntimeState().AcceptedQuests.Contains(TEXT("Quest_FirstAmmo")));
			PC->GetInventoryCommandComponent()->RequestOpenInventoryStash();
			Test->TestTrue(TEXT("Returned camp stash opens without keeper"), PC->GetInventoryCommandComponent()->IsStashOpen());
			PC->GetInventoryCommandComponent()->CloseContainer();
			Flow->RequestLeaveStation();
			Next(TEXT("Returned camp verified; requested session exit"));
		}
		else if (Step == 7 && Flow->IsInMainMenu() && !Profile->IsBusy() && !Profile->IsDirty())
		{
			if (!Profile->RequestLoadProfile(Owner, Slot, Error)) return Fail(Error);
			Next(TEXT("Exited to menu; reading actual saved file"));
		}
		else if (Step == 8 && !Profile->IsBusy())
		{
			const FPDProfileData Data = Profile->GetProfile();
			Test->TestFalse(TEXT("Resolved raid is not marked unfinished on disk"), Data.ActiveRaidId.IsValid());
			Test->TestTrue(TEXT("NPC quest survived file reload"), Data.NPCProgress.AcceptedQuests.Contains(TEXT("Quest_FirstAmmo")));
			int32 DiskCarry = 0, DiskStash = 0;
			for (const FPDItemContainerEntry& Entry : Data.Items.Inventory) if (Entry.Item.ItemId == Item) DiskCarry += Entry.Item.Quantity;
			for (const FPDItemContainerEntry& Entry : Data.Items.Stash) if (Entry.Item.ItemId == Item) DiskStash += Entry.Item.Quantity;
			Test->TestEqual(TEXT("Extracted quantity persisted to disk"), DiskCarry, Carried);
			Test->TestEqual(TEXT("Stash quantity persisted to disk"), DiskStash, Stored);
			Test->AddInfo(TEXT("Camp round trip and actual file reload completed. Isolated slot: ") + Profile->GetSelectedSlotName());
			return true;
		}
		return false;
	}
private:
	bool Fail(const FString& Error) { Test->AddError(FString::Printf(TEXT("Camp round trip step %d: %s"), Step, *Error)); return true; }
	void Next(const TCHAR* Message) { Test->AddInfo(Message); UE_LOG(LogTemp, Display, TEXT("CampAudit: %s"), Message); ++Step; }
	FAutomationTestBase* Test;
	int32 Step = 0, Carried = 0, Stored = 0;
	double Started = FPlatformTime::Seconds(), ExtractionEnd = 0;
	FString Owner, Slot;
	FGameplayTag Item;
	TWeakObjectPtr<UPDServiceComponent> Services;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCampRoundTripTest, "PADO.CampFlow.StandaloneRoundTrip",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDCampRoundTripTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDCampRoundTrip::FRun(this));
	return true;
}

namespace PDCampRoundTrip
{
class FGuest final : public IAutomationLatentCommand
{
public:
	explicit FGuest(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		if (FPlatformTime::Seconds() - Started > 180.) { Test->AddError(FString::Printf(TEXT("Guest timeout at %d"), Step)); return true; }
		UWorld* World = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
			if (Context.WorldType == EWorldType::Game && Context.World()) World = Context.World();
		if (!World || !World->GetGameInstance()) return false;
		UPDProfileSubsystem* Profile = World->GetGameInstance()->GetSubsystem<UPDProfileSubsystem>();
		UPDGameFlowSubsystem* Flow = World->GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>();
		APDPlayerController* PC = Cast<APDPlayerController>(World->GetFirstPlayerController());
		FString Error;
		if (!Profile || !Flow || !World->GetFirstPlayerController()) return false;
		if (Step >= 2 && Step <= 6 && !PC) return false;
		if (Step == 0)
		{
			if (!IOnlineSubsystem::Get() || IOnlineSubsystem::Get()->GetSubsystemName() != FName(TEXT("NULL")))
			{ Test->AddError(TEXT("Guest requires NULL OSS")); return true; }
			Profile->GetLocalProfileOwnerId(Owner);
			Slot = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			if (!Profile->CreateProfile(Owner, Slot, Error) || Profile->RequestSave(Error) <= 0)
			{ Test->AddError(Error); return true; }
			++Step;
		}
		else if (Step == 1 && !Profile->IsBusy() && !Profile->IsDirty())
		{
			// Direct localhost connection isolates game RPC/replication from Steam discovery.
			World->GetFirstPlayerController()->ClientTravel(TEXT("127.0.0.1:17777"), TRAVEL_Absolute);
			++Step;
		}
		else if (Step == 2 && PC && PC->IsSessionProfileReady() && World->GetGameState<APDStationGameState>())
		{
			UPDInventoryComponent* Inventory = PC->GetInventoryCommandComponent()->GetTargetInventory();
			if (Inventory->CountInStash(Item) != 11) return false;
			PC->GetInventoryCommandComponent()->RequestOpenInventoryStash();
			++Step;
		}
		else if (Step == 3 && PC->GetInventoryCommandComponent()->IsStashOpen())
		{
			Test->TestTrue(TEXT("Guest resolves replicated native camp stash access"),
				PC->GetInventoryCommandComponent()->GetOpenedStashAccess()->GetOwner() == World->GetGameState());
			Test->TestEqual(TEXT("Guest sees their own stash quantity"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountInStash(Item), 11);
			PC->GetInventoryCommandComponent()->CloseContainer();
			PC->RequestSetStationReady(true);
			++Step;
		}
		else if (Step == 4 && World->GetGameState<APDRaidGameState>())
		{
			Test->TestNull(TEXT("Guest cannot find personal stash in raid"), UPDStashAccessComponent::FindInventoryStash(World));
			++Step;
		}
		else if (Step == 5 && PC->IsSessionProfileReady() && World->GetGameState<APDStationGameState>())
		{
			PC->GetInventoryCommandComponent()->RequestOpenInventoryStash();
			++Step;
		}
		else if (Step == 6 && World->GetGameState<APDStationGameState>())
		{
			const FPDStationSnapshot Snapshot = World->GetGameState<APDStationGameState>()->GetStationSnapshot();
			if (Snapshot.ExitVoteState == EPDStationExitVoteState::Voting)
			{
				Test->TestEqual(TEXT("Guest stash restored after raid"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountInStash(Item), 11);
				PC->RequestRespondStationExitVote(Snapshot.ExitVoteId, true);
				++Step;
			}
		}
		else if (Step == 7 && Flow->IsInMainMenu() && !Profile->IsBusy() && !Profile->IsDirty())
		{
			if (!Profile->RequestLoadProfile(Owner, Slot, Error)) { Test->AddError(Error); return true; }
			++Step;
		}
		else if (Step == 8 && !Profile->IsBusy())
		{
			int32 Stored = 0, Carried = 0;
			for (const FPDItemContainerEntry& Entry : Profile->GetProfile().Items.Stash) if (Entry.Item.ItemId == Item) Stored += Entry.Item.Quantity;
			for (const FPDItemContainerEntry& Entry : Profile->GetProfile().Items.Inventory) if (Entry.Item.ItemId == Item) Carried += Entry.Item.Quantity;
			Test->TestEqual(TEXT("Guest's separate stash persists on disk"), Stored, 11);
			Test->TestEqual(TEXT("Guest's extracted items persist on disk"), Carried, 7);
			return true;
		}
		return false;
	}
private:
	FAutomationTestBase* Test;
	int32 Step = 0;
	double Started = FPlatformTime::Seconds();
	FString Owner, Slot;
	FGameplayTag Item = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Pistol.Basic"));
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCampGuestTest, "PADO.CampFlow.NetworkGuest",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDCampGuestTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDCampRoundTrip::FGuest(this));
	return true;
}
#endif
