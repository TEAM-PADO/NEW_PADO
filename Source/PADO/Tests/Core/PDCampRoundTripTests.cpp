#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "Character/PDPlayerController.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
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
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "CommonActivatableWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "UI/Save/PDSaveStatusWidget.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"
#include "UI/Station/PDStationHUDWidget.h"
#include "UObject/UnrealType.h"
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
		/** 두 프로세스의 최초 콘텐츠 로드는 길 수 있으므로 네트워크 시험의 전체 대기만 늘립니다. */
		const double TimeoutSeconds = FParse::Param(FCommandLine::Get(), TEXT("CampAuditPeer")) ? 420. : 180.;
		if (FPlatformTime::Seconds() - Started > TimeoutSeconds) return Fail(TEXT("Timed out"));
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
		if (Step == 3 && !Profile->IsBusy() && Profile->IsDirty() && !bRequestedManualSave)
		{
			bRequestedManualSave = true;
			UPDServiceViewModel* Model = Instance->GetFirstGamePlayer()->GetSubsystem<UPDUISubsystem>()->FindOrCreateViewModel<UPDServiceViewModel>();
			Test->TestTrue(TEXT("Real checkpoint failure offers existing file retry"), Model->bCanRetrySave);
			if (!Model->RetrySave()) return Fail(TEXT("File retry button failed"));
		}
		if (Step == 3 && Profile->IsSaveRetryPending() && !bSawSaveFailure)
		{
			bSawSaveFailure = true;
			UPDUISubsystem* UI = Instance->GetFirstGamePlayer()->GetSubsystem<UPDUISubsystem>();
			Test->TestEqual(TEXT("Real failed save uses existing retry corner"), UI->FindOrCreateViewModel<UPDSaveStatusViewModel>()->GetStatus(), EPDSaveStatus::Retrying);
			Test->TestFalse(TEXT("Save failure never offers trade replay"), UI->FindOrCreateViewModel<UPDServiceViewModel>()->bCanRetry);
			Test->TestEqual(TEXT("Failure has not granted the reward again"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountByItemId(Item), Carried);
		}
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
			Test->TestTrue(TEXT("캠프 입장 후 기존 스냅샷으로 캠프 상태 조회"), World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState));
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
			/** 기존 스냅샷 적용 API로 잔탄이 있는 안전주머니 무기를 구성합니다. 사용자 슬롯은 사용하지 않습니다. */
			FPDPersonalItemSnapshot Seed = Inventory->MakeSnapshot();
			FPDItemContainerEntry& Protected = Seed.SafePocket.AddDefaulted_GetRef();
			Protected.SlotIndex = 0;
			Protected.Item = FPDItemInstance::MakeNew(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon.Pistol")), 1);
			Protected.Item.LoadedAmmo = 9;
			Protected.Item.LoadedAmmoItemId = Item;
			ProtectedItem = Protected.Item;
			if (!Inventory->ServerApplySnapshot(Seed, Error)) return Fail(Error);
			Carried = Inventory->CountByItemId(Item);
			Stored = Inventory->CountInStash(Item);
			if (FParse::Param(FCommandLine::Get(), TEXT("CampAuditPeer")))
				for (auto It = World->GetPlayerControllerIterator(); It; ++It)
					if (APDPlayerController* Peer = Cast<APDPlayerController>(It->Get()); Peer && Peer != PC)
					{
						UPDInventoryComponent* PeerInventory = Peer->GetInventoryCommandComponent()->GetTargetInventory();
						PeerInventory->ServerCreateItem(Item, 7);
						PeerInventory->ServerCreateInStash(Item, 11);
						/** 소유자 RPC·복제를 거친 원격 프로필도 별도 개체와 잔탄으로 보존해야 합니다. */
						FPDPersonalItemSnapshot PeerSeed = PeerInventory->MakeSnapshot();
						PeerSeed.SafePocket = Seed.SafePocket;
						PeerSeed.SafePocket[0].Item.InstanceId = FGuid::NewGuid();
						PeerSeed.SafePocket[0].Item.LoadedAmmo = 4;
						if (!PeerInventory->ServerApplySnapshot(PeerSeed, Error)) return Fail(Error);
						if (!Peer->TrySaveProfileCheckpoint(Error)) return Fail(Error);
					}
			if (!Blacksmith) return Fail(TEXT("Blacksmith missing"));
			// This round trip begins after First Return so Bruno's current offer is available.
			auto* RuntimeProperty = FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(), TEXT("RuntimeState"));
			if (!RuntimeProperty) return Fail(TEXT("Cannot seed first-return progress for the isolated profile"));
			RuntimeProperty->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Services.Get())
				->CompletedQuests.AddUnique(TEXT("Quest_FirstReturn"));
			PC->GetPawn()->SetActorLocation(Blacksmith->GetActorLocation() + FVector(120, 0, 0));
			if (!Commands->ServerOpenService(Blacksmith)) return Fail(TEXT("NPC service did not open"));
			FPDServiceRequest Request;
			Request.ViewRevision = Services->GetRuntimeState().Revision;
			Request.Service = EPDServiceType::QuestAccept;
			Request.NpcId = TEXT("NPC_Blacksmith");
			Request.DefinitionId = TEXT("Quest_FirstAmmo");
			UPDUISubsystem* UI = PC->GetLocalPlayer()->GetSubsystem<UPDUISubsystem>();
			UPDServiceViewModel* Model = UI->FindOrCreateViewModel<UPDServiceViewModel>();
			const FPDServiceResult Accepted = Model->Request(Request);
			if (!Accepted.IsSuccess() || !Services->GetRuntimeState().AcceptedQuests.Contains(Request.DefinitionId))
				return Fail(FString::Printf(TEXT("Actual NPC quest accept failed (%d)"), static_cast<int32>(Accepted.Code)));
			// 시험용 테이블 사본에 보상 4개만 지정합니다. 원본 콘텐츠·사용자 슬롯은 변경하지 않습니다.
			const UDataTable* OriginalQuests = Services->GetServiceQuests();
			UDataTable* Quests = DuplicateObject<UDataTable>(OriginalQuests, Services.Get());
			FPDServiceQuestData* Quest = Quests->FindRow<FPDServiceQuestData>(Request.DefinitionId, TEXT("Camp reward retry test"));
			if (!Quest) return Fail(TEXT("Quest row missing"));
			Quest->Materials.Reset();
			Quest->Rewards = {{Item.GetTagName(), 4}};
			FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceQuests"))
				->SetPropertyValue_InContainer(Services.Get(), FSoftObjectPtr(Quests));
			Request.Service = EPDServiceType::QuestSubmit;
			Request.ViewRevision = Services->GetRuntimeState().Revision;
			if (!Model->Request(Request).IsSuccess()) return Fail(TEXT("Actual NPC reward transaction failed"));
			FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceQuests"))
				->SetPropertyValue_InContainer(Services.Get(), FSoftObjectPtr(OriginalQuests));
			Test->TestEqual(TEXT("Actual NPC reward granted exactly once"), Inventory->CountByItemId(Item), Carried + 4);
			Carried = Inventory->CountByItemId(Item);
			RewardInventoryRevision = Inventory->GetRevision();
			RewardNPCRevision = Services->GetRuntimeState().Revision;
			UPDServiceRequestSubsystem* Requests = PC->GetLocalPlayer()->GetSubsystem<UPDServiceRequestSubsystem>();
			if (!Requests->HasSaveState()) return Fail(TEXT("Local profile receipt not displayed"));
			RewardResult = Requests->GetLatestSave().Receipt.ResultId;
			Test->TestTrue(TEXT("Transaction success is still waiting for disk save"), Requests->GetLatestSave().State == EPDServiceFileSaveState::NotScheduled);
			const FString BeforeClose = Model->SaveText.ToString();
			Commands->CloseContainer();
			Model->ClearStatus();
			Test->TestEqual(TEXT("Closing actual NPC window retains save line"), Model->SaveText.ToString(), BeforeClose);
			Profile->SetDebugSaveFailures(2);
			if (!PC->TrySaveProfileCheckpoint(Error)) return Fail(Error);
			Next(TEXT("Camp stash and actual NPC quest connected; checkpoint requested"));
		}
		else if (Step == 3 && !Profile->IsBusy() && !Profile->IsDirty())
		{
			if (!bRecoveredCheckpoint)
			{
				bRecoveredCheckpoint = true;
				// 일반 체크포인트의 서버 ACK도 기존 별도 경로로 마무리합니다. 거래 재요청은 하지 않습니다.
				PC->RequestRetryProfileCheckpoint();
				return false;
			}
			Test->TestTrue(TEXT("Observed actual file failure before retry"), bSawSaveFailure);
			Test->TestEqual(TEXT("Automatic file retry does not mutate inventory"), PC->GetInventoryCommandComponent()->GetTargetInventory()->GetRevision(), RewardInventoryRevision);
			Test->TestEqual(TEXT("Automatic file retry does not replay NPC progress"), Services->GetRuntimeState().Revision, RewardNPCRevision);
			CheckSavedUI(Instance, TEXT("After actual retry"));
			APDStationGameMode* Mode = World->GetAuthGameMode<APDStationGameMode>();
			/** @brief 렌더링 UI가 이전 NPC/창고를 열었을 수 있으므로 닫힌 상태에서 새 열기 거절을 검사합니다. */
			UPDInventoryCommandComponent* Commands = PC->GetInventoryCommandComponent();
			Commands->CloseContainer();
			Test->TestFalse(TEXT("준비 검사 전 기존 창고 접근 정리"), Commands->IsStashOpen());
			if (!Mode || !Mode->TrySetPlayerReady(PC, true, Error)) return Fail(Error);
			Test->TestTrue(TEXT("준비 완료도 캠프 상태 유지"), World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState));
			Test->TestFalse(TEXT("준비 완료 시 서버가 새 창고 열기를 거절"), Commands->ServerOpenStash(World->GetGameState<APDStationGameState>()->GetInventoryStashAccess()));
			Commands->RequestOpenInventoryStash();
			Test->TestFalse(TEXT("Ready blocks stash"), Commands->IsStashOpen());
			if (!World->GetGameState<APDStationGameState>()->AreAllPlayersReady()) return false;
			// Readiness and the owning client's file-save ACK arrive separately. A cooked
			// game can reach this step before the ACK; respect the existing travel contract.
			const auto* PartyProfiles = Instance->GetSubsystem<UPDSessionProfileSubsystem>();
			if (!PartyProfiles) return Fail(TEXT("Missing party profile state before travel"));
			for (auto It = World->GetPlayerControllerIterator(); It; ++It)
			{
				auto* Participant = Cast<APDPlayerController>(It->Get());
				const auto* ParticipantProfile = Participant ? PartyProfiles->FindProfile(Participant->GetSessionProfileParticipantId()) : nullptr;
				if (!ParticipantProfile || ParticipantProfile->HasUnfinishedCheckpoint())
				{
					if (!bWaitedForPartySave) Test->AddInfo(TEXT("Waiting for existing party file-save acknowledgements before departure"));
					bWaitedForPartySave = true;
					// A fast client can receive the seeded checkpoint before its pawn is ready.
					// Once that client has readied, exercise the real retry for that failed result.
					if (ParticipantProfile && !ParticipantProfile->LastSaveError.IsEmpty()
						&& !RetriedPartySaves.Contains(Participant->GetSessionProfileParticipantId()))
					{
						RetriedPartySaves.Add(Participant->GetSessionProfileParticipantId());
						Test->AddInfo(TEXT("Retrying the same failed party checkpoint after the client is ready"));
						Participant->RequestRetryProfileCheckpoint();
					}
					return false;
				}
			}
			if (!Mode->TryApproveRaidStart(PC, Error)) return Fail(Error);
			Test->TestFalse(TEXT("출격 승인 후 이전 캠프 상태 해제"), World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState));
			Next(TEXT("Ready and raid departure approved"));
		}
		else if (Step == 4 && PC && World->GetGameState<APDRaidGameState>() && World->GetGameState<APDRaidGameState>()->HasMatchStarted())
		{
			CheckSavedUI(Instance, TEXT("After departure"));
			Test->TestNull(TEXT("Raid has no personal stash"), UPDStashAccessComponent::FindInventoryStash(World));
			Test->TestEqual(TEXT("Carried quantity survived departure"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountByItemId(Item), Carried);
			Test->TestEqual(TEXT("Private stash survived departure"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountInStash(Item), Stored);
			CheckProtected(PC->GetInventoryCommandComponent()->GetTargetInventory()->MakeSnapshot(), TEXT("레이드 진입"));
			APDRaidGameMode* Mode = World->GetAuthGameMode<APDRaidGameMode>();
			const double End = World->GetGameState()->GetServerWorldTimeSeconds() + 5.;
			for (const FPDRaidParticipant& Participant : World->GetGameState<APDRaidGameState>()->GetRaidParticipants())
				if (!Mode->NotifyExtractionEntered(Participant.PlayerState, TEXT("CampAudit"), 5.f, End)) return Fail(TEXT("Extraction entry rejected"));
			ExtractionEnd = End;
			Next(TEXT("Raid active and extraction started through server rules"));
		}
		else if (Step == 5 && World->GetGameState<APDRaidGameState>() && World->GetGameState()->GetServerWorldTimeSeconds() >= ExtractionEnd)
		{
			const auto* Raid = World->GetGameState<APDRaidGameState>();
			auto* Mode = World->GetAuthGameMode<APDRaidGameMode>();
			for (const FPDRaidParticipant& Participant : Raid->GetRaidParticipants())
				if (!Mode->NotifyExtractionStayCompleted(Participant.PlayerState, TEXT("CampAudit")))
					return Fail(TEXT("Extraction completion rejected"));
			Next(TEXT("Extraction completed; waiting for the server result"));
		}
		else if (Step == 6 && !bConfirmedRaidResult && World->GetGameState<APDRaidGameState>())
		{
			const auto* Raid = World->GetGameState<APDRaidGameState>();
			if (Raid->GetRaidParticipants().ContainsByPredicate([](const FPDRaidParticipant& Participant)
			{
				return Participant.State != EPDRaidParticipantState::Extracted;
			})) return false;
			if (!PC || !PC->GetLocalPlayer()) return Fail(TEXT("No local player to confirm the raid result"));
			auto* Mode = World->GetAuthGameMode<APDRaidGameMode>();
			const auto* Finisher = Raid->GetRaidDebriefGate().Finisher.Get();
			if (Finisher && Finisher != PC->PlayerState)
			{
				Mode->AcknowledgeRaidResult(Cast<APDPlayerController>(Finisher->GetPlayerController()), Raid->GetRaidId());
			}
			auto* UI = PC->GetLocalPlayer()->GetSubsystem<UPDUISubsystem>();
			const auto* Layout = UI->GetPrimaryLayout();
			const auto* Modal = Layout ? Layout->GetLayerStack(EPDUILayer::Modal) : nullptr;
			const UCommonActivatableWidget* Active = Modal ? Modal->GetActiveWidget() : nullptr;
			if (!Active || Active->GetClass()->GetFName() != TEXT("WBP_RaidDebrief_C")) return false;
			UI->AcknowledgeRaidResult();
			for (const FPDRaidParticipant& Participant : Raid->GetRaidParticipants())
			{
				auto* Controller = Participant.PlayerState ? Cast<APDPlayerController>(Participant.PlayerState->GetPlayerController()) : nullptr;
				if (Controller && Controller != PC) Mode->AcknowledgeRaidResult(Controller, Raid->GetRaidId());
			}
			bConfirmedRaidResult = true;
			Test->AddInfo(TEXT("Extraction result confirmed; waiting for real camp travel"));
		}
		else if (Step == 6 && PC && PC->IsSessionProfileReady() && World->GetGameState<APDStationGameState>()
			&& World->GetGameState<APDStationGameState>()->GetStationSnapshot().Phase == EPDStationPhase::StationOpen && !Profile->IsBusy())
		{
			Test->TestTrue(TEXT("레이드 귀환 시 새 캠프 상태 재조회"), World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState));
			Test->TestEqual(TEXT("Extracted items returned to camp"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountByItemId(Item), Carried);
			Test->TestEqual(TEXT("Private stash returned to camp"), PC->GetInventoryCommandComponent()->GetTargetInventory()->CountInStash(Item), Stored);
			CheckProtected(PC->GetInventoryCommandComponent()->GetTargetInventory()->MakeSnapshot(), TEXT("캠프 귀환"));
			UPDServiceComponent* Restored = PC->FindComponentByClass<UPDServiceComponent>();
			Test->TestTrue(TEXT("Completed NPC quest restored after real map travel"), Restored && Restored->GetRuntimeState().CompletedQuests.Contains(TEXT("Quest_FirstAmmo")));
			CheckSavedUI(Instance, TEXT("After return to camp"));
			PC->GetInventoryCommandComponent()->RequestOpenInventoryStash();
			Test->TestTrue(TEXT("Returned camp stash opens without keeper"), PC->GetInventoryCommandComponent()->IsStashOpen());
			PC->GetInventoryCommandComponent()->CloseContainer();
			Flow->RequestLeaveStation();
			Next(TEXT("Returned camp verified; requested session exit"));
		}
		else if (Step == 7 && Flow->IsInMainMenu() && !Profile->IsBusy() && !Profile->IsDirty())
		{
			CheckSavedUI(Instance, TEXT("After returning to main menu"));
			UPDUISubsystem* UI = Instance->GetFirstGamePlayer()->GetSubsystem<UPDUISubsystem>();
			UPDSaveStatusWidget* Indicator = Cast<UPDSaveStatusWidget>(FindFProperty<FObjectProperty>(UPDUISubsystem::StaticClass(), TEXT("SaveStatusWidget"))->GetObjectPropertyValue_InContainer(UI));
			Test->TestTrue(TEXT("Main menu has existing save indicator in viewport"), Indicator && Indicator->IsInViewport());
			if (!Profile->RequestLoadProfile(Owner, Slot, Error)) return Fail(Error);
			Next(TEXT("Exited to menu; reading actual saved file"));
		}
		else if (Step == 8 && !Profile->IsBusy())
		{
			const FPDProfileData Data = Profile->GetProfile();
			Test->TestFalse(TEXT("Resolved raid is not marked unfinished on disk"), Data.ActiveRaidId.IsValid());
			Test->TestTrue(TEXT("Completed NPC quest survived file reload"), Data.NPCProgress.CompletedQuests.Contains(TEXT("Quest_FirstAmmo")));
			Test->TestFalse(TEXT("File reload clears transient receipt display"), Instance->GetFirstGamePlayer()->GetSubsystem<UPDServiceRequestSubsystem>()->HasSaveState());
			int32 DiskCarry = 0, DiskStash = 0;
			for (const FPDItemContainerEntry& Entry : Data.Items.Inventory) if (Entry.Item.ItemId == Item) DiskCarry += Entry.Item.Quantity;
			for (const FPDItemContainerEntry& Entry : Data.Items.Stash) if (Entry.Item.ItemId == Item) DiskStash += Entry.Item.Quantity;
			Test->TestEqual(TEXT("Extracted quantity persisted to disk"), DiskCarry, Carried);
			Test->TestEqual(TEXT("Stash quantity persisted to disk"), DiskStash, Stored);
			CheckProtected(Data.Items, TEXT("종료 후 실제 파일 재로드"));
			Test->AddInfo(TEXT("Camp round trip and actual file reload completed. Isolated slot: ") + Profile->GetSelectedSlotName());
			return true;
		}
		return false;
	}
private:
	/** @brief 저장·이동 경계에서 안전주머니의 종류·수량·개체·탄종·잔탄을 같은 값으로 확인합니다. */
	void CheckProtected(const FPDPersonalItemSnapshot& Snapshot, const TCHAR* Phase)
	{
		Test->TestTrue(FString(Phase) + TEXT(": 안전주머니 전체 값 보존"), Snapshot.SafePocket.Num() == 1
			&& Snapshot.SafePocket[0].SlotIndex == 0 && Snapshot.SafePocket[0].Item == ProtectedItem);
	}
	void CheckSavedUI(UGameInstance* Instance, const TCHAR* Phase)
	{
		UPDUISubsystem* UI = Instance->GetFirstGamePlayer()->GetSubsystem<UPDUISubsystem>();
		UPDSaveStatusWidget* Indicator = Cast<UPDSaveStatusWidget>(FindFProperty<FObjectProperty>(UPDUISubsystem::StaticClass(), TEXT("SaveStatusWidget"))->GetObjectPropertyValue_InContainer(UI));
		Test->TestTrue(FString(Phase) + TEXT(": authored save indicator survives actual travel"), Indicator && Indicator->IsInViewport()
			&& Indicator->GetClass()->GetPathName() == TEXT("/Game/PADO/UI/Save/WBP_SaveStatus.WBP_SaveStatus_C"));
		if (UPDPrimaryLayoutWidget* Layout = UI->GetPrimaryLayout())
		{
			const UCommonActivatableWidgetContainerBase* HUD = Layout->GetLayerStack(EPDUILayer::HUD);
			const UCommonActivatableWidget* Active = HUD ? HUD->GetActiveWidget() : nullptr;
			if (Instance->GetWorld()->GetGameState<APDStationGameState>())
			{
				const TCHAR* ExpectedHUD = UPDStationHUDWidget::FindMenuCamera(Instance->GetWorld())
					? TEXT("/Game/PADO/UI/Station/WBP_StationHub.WBP_StationHub_C")
					: TEXT("/Game/PADO/UI/Station/WBP_StationHUD.WBP_StationHUD_C");
				Test->TestTrue(FString(Phase) + TEXT(": actual station uses its authored HUD"), Active && Active->GetClass()->GetPathName() == ExpectedHUD);
			}
			else if (Instance->GetWorld()->GetGameState<APDRaidGameState>())
				Test->TestTrue(FString(Phase) + TEXT(": actual raid reuses the existing RaidHUD"), Active && Active->GetClass()->GetPathName() == TEXT("/Game/PADO/UI/Raid/WBP_RaidHUD.WBP_RaidHUD_C"));
		}
		else Test->AddError(FString(Phase) + TEXT(": primary layout missing after travel"));
		CheckProtected(Instance->GetSubsystem<UPDProfileSubsystem>()->GetProfile().Items, Phase);
		UPDServiceRequestSubsystem* Requests = Instance->GetFirstGamePlayer()->GetSubsystem<UPDServiceRequestSubsystem>();
		Test->TestTrue(FString(Phase) + TEXT(": same result remains Saved"), Requests->HasSaveState()
			&& Requests->GetLatestSave().Receipt.ResultId == RewardResult && Requests->GetLatestSave().State == EPDServiceFileSaveState::Saved);
		UPDServiceViewModel* Model = Instance->GetFirstGamePlayer()->GetSubsystem<UPDUISubsystem>()->FindOrCreateViewModel<UPDServiceViewModel>();
		const FString Saved = FText::Format(UPDServiceViewModel::Text(TEXT("Save.Line")), UPDServiceViewModel::Text(TEXT("Save.Saved"))).ToString();
		Test->TestEqual(FString(Phase) + TEXT(": existing save text"), Model->SaveText.ToString(), Saved);
	}
	bool Fail(const FString& Error) { Test->AddError(FString::Printf(TEXT("Camp round trip step %d: %s"), Step, *Error)); return true; }
	void Next(const TCHAR* Message) { Test->AddInfo(Message); UE_LOG(LogTemp, Display, TEXT("CampAudit: %s"), Message); ++Step; }
	FAutomationTestBase* Test;
	int32 Step = 0, Carried = 0, Stored = 0;
	int32 RewardInventoryRevision = 0;
	int64 RewardNPCRevision = 0;
	FGuid RewardResult;
	FPDItemInstance ProtectedItem;
	bool bSawSaveFailure = false;
	bool bConfirmedRaidResult = false;
	bool bRequestedManualSave = false, bRecoveredCheckpoint = false;
	bool bWaitedForPartySave = false;
	TSet<FString> RetriedPartySaves;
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
		if (FPlatformTime::Seconds() - Started > 420.) { Test->AddError(FString::Printf(TEXT("Guest timeout at %d"), Step)); return true; }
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
			if (Inventory->GetSafePocketEntries().Num() != 1) return false;
			ProtectedItem = Inventory->GetSafePocketEntries()[0].Item;
			Test->TestTrue(TEXT("원격 참가자는 본인의 안전주머니 잔탄을 받음"), ProtectedItem.LoadedAmmo == 4 && ProtectedItem.LoadedAmmoItemId == Item);
			/** 프로필 준비 복제보다 명단이 늦으면 다음 갱신에서 현재 값을 다시 읽습니다. */
			if (!World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState)) return false;
			Test->TestTrue(TEXT("참가자도 복제된 명단으로 캠프 상태 확인"), World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState));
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
			CheckProtected(PC->GetInventoryCommandComponent()->GetTargetInventory()->MakeSnapshot(), TEXT("원격 레이드 진입"));
			++Step;
		}
		else if (Step == 5 && PC->IsSessionProfileReady() && World->GetGameState<APDStationGameState>())
		{
			if (!World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState)) return false;
			Test->TestTrue(TEXT("참가자 귀환 후 새 캠프 문맥 재조회"), World->GetGameState<APDStationGameState>()->IsPlayerInCamp(PC->PlayerState));
			CheckProtected(PC->GetInventoryCommandComponent()->GetTargetInventory()->MakeSnapshot(), TEXT("원격 캠프 귀환"));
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
			CheckProtected(Profile->GetProfile().Items, TEXT("원격 종료 후 파일 재로드"));
			return true;
		}
		return false;
	}
private:
	/** @brief 서버에서 받은 본인 개체가 복제·저장 경계에서 다른 참가자의 내용으로 바뀌지 않도록 확인합니다. */
	void CheckProtected(const FPDPersonalItemSnapshot& Snapshot, const TCHAR* Phase)
	{
		Test->TestTrue(FString(Phase) + TEXT(": 본인 안전주머니 전체 값 보존"), Snapshot.SafePocket.Num() == 1
			&& Snapshot.SafePocket[0].Item == ProtectedItem);
	}
	FAutomationTestBase* Test;
	int32 Step = 0;
	FPDItemInstance ProtectedItem;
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
