#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/PDPlayerController.h"
#include "Character/PDResearchComponent.h"
#include "AbilitySystem/Effect/PDGE_ResearchStats.h"
#include "Algo/Reverse.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Trait/PDItemContainerTrait.h"
#include "Item/Trait/PDItemEquipmentTrait.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace PDNPCProfileLinkTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Material, "Item.Id.Test.NPCProfileMaterial");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Backpack, "Item.Id.Test.NPCProfileBackpack");

	/** 사용자 파일·NPC 소스 수정 없이 기존 월드·인벤토리 API와 시험용 정의 테이블만 사용합니다. */
	struct FContext
	{
		FWorldContext* WorldContext = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
		APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
		UPDServiceComponent* Services = Controller->FindComponentByClass<UPDServiceComponent>();
		APDStationGameState* Station = World->SpawnActor<APDStationGameState>();
		TStrongObjectPtr<UGameInstance> Instance{NewObject<UGameInstance>()};
		TStrongObjectPtr<UPDSessionProfileSubsystem> Server{NewObject<UPDSessionProfileSubsystem>(Instance.Get())};
		TStrongObjectPtr<UDataTable> Quests{NewObject<UDataTable>()};
		TStrongObjectPtr<UDataTable> Research{NewObject<UDataTable>()};
		TStrongObjectPtr<UDataTable> NPCs{NewObject<UDataTable>()};
		FPDProfileData Profile;
		bool bValid = false;
		bool bInstanceInitialized = false;

		explicit FContext(bool bInitializeInstance = false)
		{
			if (!World || !Controller || !Body || !Inventory || !Services || !Station) { return; }
			if (bInitializeInstance)
			{
				World->SetGameInstance(Instance.Get());
				Instance->Init();
				bInstanceInitialized = true;
				Server.Reset(Instance->GetSubsystem<UPDSessionProfileSubsystem>());
			}
			Controller->PlayerState = Body->GetPlayerState();
			Controller->PlayerState->SetOwner(Controller);
			Controller->Player = NewObject<ULocalPlayer>(GEngine);
			Controller->Possess(Body);
			World->SetGameState(Station);
			FPDStationSnapshot* State = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))
				->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
			State->Participants.AddDefaulted_GetRef().PlayerState = Controller->PlayerState;
			UPDItemDefinition* Definition = NewObject<UPDItemDefinition>();
			Definition->ItemId = Material;
			Definition->MaxStackSize = 20;
			Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
			UPDItemDefinition* Bag = NewObject<UPDItemDefinition>();
			Bag->ItemId = Backpack;
			Bag->Presentation.StaticMesh = NewObject<UStaticMesh>(Bag);
			UPDItemEquipmentTrait* Equipment = NewObject<UPDItemEquipmentTrait>(Bag);
			Equipment->SlotType = EPDEquipmentType::Backpack;
			Bag->Traits.Add(Equipment);
			UPDItemContainerTrait* Storage = NewObject<UPDItemContainerTrait>(Bag);
			Storage->SlotCapacity = 4;
			Bag->Traits.Add(Storage);
			if (!PDCharacterTestUtils::GiveItemCatalog(Body, {Definition, Bag})) { return; }
			Inventory->ServerCreateItem(Material, 2);
			if (Inventory->GetEntries().IsEmpty()) { return; }
			Quests->RowStruct = FPDServiceQuestData::StaticStruct();
			for (FName Id : {FName(TEXT("Q_A")), FName(TEXT("Q_B")), FName(TEXT("Q_C"))})
			{
				FPDServiceQuestData Quest;
				Quest.NpcId = TEXT("NPC_Test");
				Quest.UnlockServices = {FName(TEXT("Research"))};
				Quest.UnlockRegions = {FName(TEXT("Region_Next"))};
				Quests->AddRow(Id, Quest);
			}
			Research->RowStruct = FPDServiceResearchData::StaticStruct();
			FPDServiceResearchData ResearchRow;
			ResearchRow.Costs.Init(1, 5);
			Research->AddRow(TEXT("R"), ResearchRow);
			ResearchRow.Values = {2.f, 4.f};
			ResearchRow.Costs = {1, 1};
			Research->AddRow(TEXT("Research_InventorySlots"), ResearchRow);
			/** NPC private 구현을 변경하지 않고 직렬화 설정 속성에 시험 테이블을 주입합니다. */
			FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceQuests"))
				->SetPropertyValue_InContainer(Services, FSoftObjectPtr(Quests.Get()));
			FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceResearch"))
				->SetPropertyValue_InContainer(Services, FSoftObjectPtr(Research.Get()));
			NPCs->RowStruct = FPDNPCData::StaticStruct();
			FPDNPCData NPC;
			NPC.Quests = {TEXT("Q_A"), TEXT("Q_B"), TEXT("Q_C")};
			NPCs->AddRow(TEXT("NPC_Test"), NPC);
			APDServiceNPC* Actor = World->SpawnActor<APDServiceNPC>(FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator);
			Actor->SetData(NPCs.Get(), TEXT("NPC_Test"));
			Controller->GetInventoryCommandComponent()->ServerOpenService(Actor);
			Profile.ProfileId = FGuid::NewGuid();
			Profile.ProfileRevision = 1;
			Profile.bHasItemSnapshot = true;
			Profile.Items = Inventory->MakeSnapshot();
			Profile.NPCProgress.Money = 100;
			Profile.NPCProgress.Revision = 7;
			Profile.NPCProgress.CompletedQuests = {TEXT("Q_A")};
			Profile.NPCProgress.UnlockedServices = {TEXT("Research")};
			Profile.NPCProgress.UnlockedRegions = {TEXT("Region_Next")};
			Server->ResetSession();
			bValid = true;
		}

		~FContext()
		{
			if (bInstanceInitialized) Instance->Shutdown();
			PDTestWorldUtils::DestroyTestWorld(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCProfileLinkTest, "PADO.Core.ProfileSync.NPCLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실제 의뢰 요청에서 Controller 구독·접수·동기 콜백 차단·기존 체크포인트·맵 복원까지 연결합니다. */
bool FPDNPCProfileLinkTest::RunTest(const FString& Parameters)
{
	using namespace PDNPCProfileLinkTests;
	FContext Context;
	if (!TestTrue(TEXT("NPC 연결 시험 환경"), Context.bValid)) { return false; }
	FString Error;
	Context.Controller->ProfileParticipantId = TEXT("OwnerA");
	if (!TestTrue(TEXT("기존 Controller에서 물품·NPC 복원 연결: ") + Error,
		Context.Controller->InitializeNPCSessionProfile(Context.Server.Get(), &Context.Profile, Error))) { return false; }
	TestTrue(TEXT("양쪽 완료 후에만 준비 상태 허용"), Context.Controller->IsSessionProfileReady() && Context.Services->IsProgressRestored());
	TestEqual(TEXT("재화 복원"), Context.Services->GetRuntimeState().Money, int64(100));
	TestEqual(TEXT("복원으로 NPC 개정 증가 없음"), Context.Services->GetRuntimeState().Revision, int64(7));
	TestTrue(TEXT("맵 없는 예약 지역 해금 복원"), Context.Services->GetRuntimeState().UnlockedRegions.Contains(TEXT("Region_Next")));
	TestTrue(TEXT("복원 자체를 거래 접수로 기록하지 않음"), Context.Server->FindProfile(TEXT("OwnerA"))->NPCReceipts.IsEmpty());
	const FGuid FirstGeneration = Context.Services->GetPersistenceContext().RestoreGenerationId;
	const FGuid RequestContext = Context.Services->GetPersistenceContext().RequestContextId;
	Context.Inventory->ServerCreateItem(Material, 1);
	const int32 BeforeRepeat = Context.Inventory->GetRevision();
	TestTrue(TEXT("반복 초기화 성공"), Context.Controller->InitializeNPCSessionProfile(Context.Server.Get(), &Context.Profile, Error));
	TestEqual(TEXT("반복 초기화로 현재 물품을 되돌리지 않음"), Context.Inventory->CountByItemId(Material), 3);
	TestEqual(TEXT("반복 초기화로 물품 개정 증가 없음"), Context.Inventory->GetRevision(), BeforeRepeat);
	TestEqual(TEXT("같은 초기화는 복원 세대 유지"), Context.Services->GetPersistenceContext().RestoreGenerationId, FirstGeneration);

	bool bMixedSaveRejected = false;
	const FDelegateHandle RuntimeHandle = Context.Services->OnRuntimeChanged.AddLambda([&]
	{
		FPDProfileCheckpoint DuringCommit;
		FString Rejection;
		bMixedSaveRejected = !Context.Server->CreateExitCheckpoint(TEXT("OwnerA"), Context.Inventory, DuringCommit, Rejection);
	});
	FPDServiceRequest Request;
	Request.RequestId = 1;
	Request.Service = EPDServiceType::QuestAccept;
	Request.NpcId = TEXT("NPC_Test");
	Request.DefinitionId = TEXT("Q_B");
	Request.ViewRevision = 7;
	TestTrue(TEXT("기존 서버 요청 진입점으로 의뢰 수락"), Context.Services->SendServiceRequest(Request));
	TestTrue(TEXT("확정 통지 전 새 물품·옛 진행 혼합 저장 차단"), bMixedSaveRejected);
	const FPDSessionPlayerProfile* Cached = Context.Server->FindProfile(TEXT("OwnerA"));
	if (!TestNotNull(TEXT("거래 후 서버 프로필"), Cached) ||
		!TestTrue(TEXT("거래 후 물품 사본 존재"), Cached && !Cached->RuntimeItems.Inventory.IsEmpty())) { return false; }
	TestEqual(TEXT("실제 NPC 확정 이벤트가 서버 캐시에 연결"), Cached->RuntimeNPCProgress.Revision, int64(8));
	TestTrue(TEXT("수락 의뢰 반영"), Cached->RuntimeNPCProgress.AcceptedQuests.Contains(TEXT("Q_B")));
	TestEqual(TEXT("최신 물품도 같은 사본에 반영"), Cached->RuntimeItems.Inventory[0].Item.Quantity, 3);
	TestEqual(TEXT("확정 접수는 한 건"), Cached->NPCReceipts.Num(), 1);
	TestFalse(TEXT("접수만으로 파일 저장 대기·출격 차단 상태를 만들지 않음"), Cached->HasUnfinishedCheckpoint());
	const FPDServiceSaveNotification* Notice = Context.Services->FindSaveNotification(1);
	if (TestNotNull(TEXT("기존 NPC 접수 알림 수신"), Notice))
	{
		TestTrue(TEXT("접수는 저장 성공이 아님"), Notice->State == EPDServiceFileSaveState::NotScheduled && Notice->SaveRequestId == 0);
	}
	Context.Services->SendServiceRequest(Request);
	TestEqual(TEXT("NPC 요청 재전달은 중복 거래·접수 없음"), Cached->NPCReceipts.Num(), 1);
	TestEqual(TEXT("중복 요청은 진행 개정 유지"), Cached->RuntimeNPCProgress.Revision, int64(8));
	Request.RequestId = 2;
	Request.DefinitionId = TEXT("Q_C");
	Request.ViewRevision = 8;
	Context.Services->SendServiceRequest(Request);
	TestEqual(TEXT("연속 거래 진행 보관"), Cached->RuntimeNPCProgress.Revision, int64(9));
	TestEqual(TEXT("연속 거래별 접수 보관"), Cached->NPCReceipts.Num(), 2);
	Context.Services->OnRuntimeChanged.Remove(RuntimeHandle);
	FPDProfileCheckpoint Checkpoint;
	if (!TestTrue(TEXT("기존 체크포인트 생성"), Context.Server->CreateCheckpoint(TEXT("OwnerA"), Context.Inventory, Checkpoint, Error)) ||
		!TestTrue(TEXT("체크포인트 물품 존재"), !Checkpoint.Items.Inventory.IsEmpty())) { return false; }
	TestEqual(TEXT("NPC 접수와 일반 저장은 같은 순번 공간"), Checkpoint.Sequence, int64(3));
	TestEqual(TEXT("기존 저장 사본에 최신 NPC 진행 포함"), Checkpoint.NPCProgress.Revision, int64(9));
	TestEqual(TEXT("기존 저장 사본의 물품 시점 일치"), Checkpoint.Items.Inventory[0].Item.Quantity, 3);
	TestTrue(TEXT("기존 파일 완료 ACK 유지"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Checkpoint.ResultId, true, 2, Error));
	FPDServiceSaveNotification FileState;
	FileState.Receipt = Cached->NPCReceipts[0].Receipt;
	FileState.SaveRequestId = 10;
	FileState.State = EPDServiceFileSaveState::Pending;
	TestTrue(TEXT("알려진 포함 결과의 저장 대기 연결"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), FileState));
	FileState.SaveRequestId = 11;
	TestTrue(TEXT("새 파일 시도로 교체"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), FileState));
	FileState.SaveRequestId = 10;
	FileState.State = EPDServiceFileSaveState::Saved;
	TestFalse(TEXT("옛 파일 성공은 최신 시도를 종료하지 않음"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), FileState));
	TestTrue(TEXT("NPC 기존 알림 API에 최신 Pending 반영"), Context.Services->FindSaveNotification(1)->State == EPDServiceFileSaveState::Pending);
	FileState.SaveRequestId = 11;
	FileState.State = EPDServiceFileSaveState::Failed;
	FileState.Failure = EPDServiceFileSaveFailure::WriteFailed;
	TestTrue(TEXT("기존 NPC API에 실패 연결"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), FileState));
	FileState.SaveRequestId = 12;
	FileState.State = EPDServiceFileSaveState::Pending;
	FileState.Failure = EPDServiceFileSaveFailure::None;
	TestTrue(TEXT("파일 재시도 Pending"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), FileState));
	FileState.State = EPDServiceFileSaveState::Saved;
	TestTrue(TEXT("파일 재시도 Saved"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), FileState));
	TestFalse(TEXT("다른 참가자의 파일 상태 거절"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerB"), FileState));
	FPDServiceSaveNotification MissedRetry = FileState;
	MissedRetry.Receipt = Cached->NPCReceipts[1].Receipt;
	MissedRetry.SaveRequestId = 20;
	MissedRetry.State = EPDServiceFileSaveState::Pending;
	TestTrue(TEXT("두 번째 결과의 옛 Pending"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), MissedRetry));
	MissedRetry.SaveRequestId = 21;
	MissedRetry.State = EPDServiceFileSaveState::Saved;
	TestTrue(TEXT("수신자 부재 중 끝난 새 시도 재전달"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), MissedRetry));
	TestTrue(TEXT("기존 NPC API에도 새 완료가 반영됨"), Context.Services->FindSaveNotification(2)->State == EPDServiceFileSaveState::Saved
		&& Context.Services->FindSaveNotification(2)->SaveRequestId == 21);

	APDPlayerState* NextState = PDCharacterTestUtils::SpawnPlayerState(Context.World);
	UPDInventoryComponent* NextInventory = NextState->GetInventoryComponent();
	NextInventory->SetCatalogOverride(const_cast<UPDItemCatalog*>(Context.Inventory->GetCatalog()));
	Context.Controller->PlayerState = NextState;
	TestTrue(TEXT("새 PlayerState로 물품·진행 함께 복원"), Context.Controller->InitializeNPCSessionProfile(Context.Server.Get(), nullptr, Error));
	TestEqual(TEXT("맵 이동 후 최신 휴대품"), NextInventory->CountByItemId(Material), 3);
	TestEqual(TEXT("맵 이동 후 최신 NPC 진행"), Context.Services->GetRuntimeState().Revision, int64(9));
	TestEqual(TEXT("같은 세션·프로필의 NPC 요청 문맥 유지"), Context.Services->GetPersistenceContext().RequestContextId, RequestContext);
	TestTrue(TEXT("새 인벤토리 복원은 새 복원 세대"), Context.Services->GetPersistenceContext().RestoreGenerationId != FirstGeneration);
	TestEqual(TEXT("맵 이동으로 접수 순번을 다시 만들지 않음"), Cached->LastResultSequence, int64(3));
	const FPDServiceSaveNotification* Replayed = Context.Services->FindSaveNotification(1);
	if (TestNotNull(TEXT("복원 후 접수·파일 상태 재전달"), Replayed))
	{
		TestTrue(TEXT("복원 후 이전 Saved 유지"), Replayed->State == EPDServiceFileSaveState::Saved && Replayed->SaveRequestId == 12);
		TestEqual(TEXT("파일 상태는 현재 복원 세대 사용"), Replayed->Receipt.Context.RestoreGenerationId, Context.Services->GetPersistenceContext().RestoreGenerationId);
	}
	TestFalse(TEXT("옛 세대의 파일 완료 거절"), Context.Server->ApplyNPCFileSaveState(TEXT("OwnerA"), FileState));
	const UFunction* Failure = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ClientProfileInitializationFailed"));
	if (TestNotNull(TEXT("초기화 실패는 소유자 통지"), Failure))
	{
		TestTrue(TEXT("실패 통지는 Reliable Client RPC"), Failure->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | FUNC_NetClient)));
	}
	// Exercise real objective events through the Controller's actual game-instance cache.
	// No local profile or file is created by these combat-only events.
	for (bool bExtracted : {false, true})
	{
		FContext Combat(true);
		if (!TestTrue(TEXT("Combat profile environment"), Combat.bValid)) return false;
		TStrongObjectPtr<UDataTable> Targets{NewObject<UDataTable>()};
		Targets->RowStruct = FPDQuestTargetData::StaticStruct();
		FPDQuestTargetData Target;
		Target.Type = EPDQuestObjectiveType::Kill;
		Target.ActorClass = AActor::StaticClass();
		Targets->AddRow(TEXT("EncounterEnemy"), Target);
		FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("QuestTargets"))
			->SetPropertyValue_InContainer(Combat.Services, FSoftObjectPtr(Targets.Get()));
		FPDServiceQuestData Quest;
		Quest.NpcId = TEXT("NPC_Test");
		FPDQuestObjective Goal;
		Goal.Id = TEXT("EncounterKills");
		Goal.Type = EPDQuestObjectiveType::Kill;
		Goal.Targets = {TEXT("EncounterEnemy")};
		Goal.Count = 40;
		Quest.Objectives = {Goal};
		Combat.Quests->AddRow(TEXT("Q_Encounter"), Quest);
		Combat.Profile.NPCProgress.AcceptedQuests.Add(TEXT("Q_Encounter"));
		Combat.Controller->ProfileParticipantId = TEXT("CombatOwner");
		if (!TestTrue(TEXT("Combat profile restored"), Combat.Controller->InitializeNPCSessionProfile(
			Combat.Server.Get(), &Combat.Profile, Error))) return false;
		Combat.Controller->NotifyQuestProgressChanged();
		TestTrue(TEXT("Station progress still schedules a save"), Combat.World->GetTimerManager()
			.IsTimerActive(Combat.Controller->QuestProgressSaveTimer));
		auto* Mode = Combat.World->SpawnActor<APDRaidGameMode>();
		FindFProperty<FObjectProperty>(UWorld::StaticClass(), TEXT("AuthorityGameMode"))
			->SetObjectPropertyValue_InContainer(Combat.World, Mode);
		Combat.World->SetGameState(Combat.World->SpawnActor<APDRaidGameState>());
		const FGuid Raid = FGuid::NewGuid();
		Combat.Services->BeginQuestRaid(Raid);
		Combat.Controller->NotifyQuestProgressChanged();
		FPDProfileCheckpoint Start;
		if (!TestTrue(TEXT("Existing departure checkpoint"), Combat.Server->CreateRaidStartCheckpoint(
			TEXT("CombatOwner"), Combat.Inventory, Raid, Start, Error))) return false;
		TestTrue(TEXT("Departure acknowledgement"), Combat.Server->AcknowledgeCheckpoint(
			TEXT("CombatOwner"), Start.ResultId, true, 2, Error));
		auto* Enemy = Combat.World->SpawnActor<AActor>();
		for (int32 Kill = 0; Kill < Goal.Count; ++Kill)
		{
			const FGuid Event = FGuid::NewGuid();
			Combat.Services->RecordQuestKill(*Enemy, Raid, Event);
			Combat.Services->RecordQuestKill(*Enemy, Raid, Event);
			PDTestWorldUtils::AdvanceTimers(*Combat.World, .6f);
		}
		const auto* CachedCombat = Combat.Server->FindProfile(TEXT("CombatOwner"));
		TestEqual(TEXT("Forty kills and duplicate events advance exactly forty"),
			Combat.Services->GetObjectiveCount(TEXT("Q_Encounter"), Goal.Id), Goal.Count);
		TestEqual(TEXT("Every combat update reaches server cache"), CachedCombat->RuntimeNPCProgress.Revision,
			Combat.Services->GetRuntimeState().Revision);
		TestEqual(TEXT("Combat produces zero additional checkpoints"), CachedCombat->Checkpoint.Sequence, Start.Sequence);
		TestFalse(TEXT("Combat does not leave a pending file save"), CachedCombat->HasUnfinishedCheckpoint());
		TestFalse(TEXT("Combat cancels the station timer"), Combat.World->GetTimerManager()
			.IsTimerActive(Combat.Controller->QuestProgressSaveTimer));
		Combat.Services->ResolveQuestRaid(Raid, bExtracted, NAME_None);
		TestFalse(TEXT("Raid resolution does not schedule a duplicate automatic save"),
			Combat.Controller->bQuestProgressSavePending);
		FPDProfileCheckpoint Result;
		if (!TestTrue(TEXT("Existing result checkpoint includes deferred progress"), Combat.Server->CreateRaidResultCheckpoint(
			TEXT("CombatOwner"), Combat.Inventory, Raid, Result, Error))) return false;
		const auto* SavedGoal = Result.NPCProgress.QuestObjectives.FindByPredicate([](const auto& Objective)
			{ return Objective.QuestId == TEXT("Q_Encounter") && Objective.ObjectiveId == TEXT("EncounterKills"); });
		if (TestNotNull(TEXT("Result retains kill objective after extraction or death"), SavedGoal))
			TestEqual(TEXT("Result retains all kills"), SavedGoal->Count, Goal.Count);
		TestEqual(TEXT("Result creates one checkpoint"), Result.Sequence, Start.Sequence + 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCCommitBoundaryTest, "PADO.Core.ProfileSync.NPCCommitBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 다른 소유자·세대·옛 개정·중복 충돌을 거절하며 접수는 인벤토리 명령을 재실행하지 않음을 검증합니다. */
bool FPDNPCCommitBoundaryTest::RunTest(const FString& Parameters)
{
	using namespace PDNPCProfileLinkTests;
	FContext Context;
	if (!TestTrue(TEXT("NPC 접수 시험 환경"), Context.bValid)) { return false; }
	FString Error;
	Context.Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&) {});
	if (!TestTrue(TEXT("서버 NPC 초기화"), Context.Server->InitializeNPCProfile(TEXT("OwnerA"), &Context.Profile, Context.Inventory, Context.Services, Error))) { return false; }
	FPDServiceCommittedSnapshot Snapshot;
	Snapshot.Context = Context.Services->GetPersistenceContext();
	Snapshot.NpcRequestId = 1;
	Snapshot.NpcId = TEXT("NPC_Test");
	Snapshot.Service = EPDServiceType::Buy;
	Snapshot.Progress = Context.Profile.NPCProgress;
	Snapshot.Progress.Revision = 8;
	Snapshot.Progress.Money = 90;
	Snapshot.Progress.UnlockedServices = {TEXT("Research"), TEXT("Trade")};
	Snapshot.Items = Context.Inventory->MakeSnapshot();
	FPDServiceCheckpointReceipt Receipt;
	const int32 InventoryRevision = Context.Inventory->GetRevision();
	TestTrue(TEXT("동일 시점 사본 접수"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Snapshot, Context.Inventory, Receipt, Error));
	const FGuid Result = Receipt.ResultId;
	TestEqual(TEXT("접수는 물품 명령을 다시 실행하지 않음"), Context.Inventory->GetRevision(), InventoryRevision);
	TestTrue(TEXT("동일 사본 재전달은 같은 접수"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Snapshot, Context.Inventory, Receipt, Error));
	TestEqual(TEXT("중복 접수의 ResultId 유지"), Receipt.ResultId, Result);
	FPDServiceCommittedSnapshot Reordered = Snapshot;
	Algo::Reverse(Reordered.Progress.UnlockedServices);
	TestTrue(TEXT("집합 순서만 다른 재전달은 같은 접수"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Reordered, Context.Inventory, Receipt, Error));
	TestEqual(TEXT("집합 순서 변경은 ResultId 유지"), Receipt.ResultId, Result);
	FPDServiceCommittedSnapshot Invalid = Snapshot;
	Invalid.Progress.Money = 5000;
	TestFalse(TEXT("같은 요청의 다른 값 거절"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Invalid, Context.Inventory, Receipt, Error));
	Invalid = Snapshot;
	Invalid.Context.RestoreGenerationId = FGuid::NewGuid();
	TestFalse(TEXT("옛·다른 복원 세대 거절"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Invalid, Context.Inventory, Receipt, Error));
	TestFalse(TEXT("다른 참가자 이름으로 접수 불가"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerB"), Snapshot, Context.Inventory, Receipt, Error));
	Invalid = Snapshot;
	Invalid.NpcRequestId = 2;
	TestFalse(TEXT("새 요청 번호의 같은 진행 개정 거절"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Invalid, Context.Inventory, Receipt, Error));
	Invalid.Progress.Revision = 9;
	Invalid.Items.Version = -1;
	TestFalse(TEXT("물품 검증 실패는 NPC만 부분 반영하지 않음"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Invalid, Context.Inventory, Receipt, Error));
	const FPDSessionPlayerProfile* Cached = Context.Server->FindProfile(TEXT("OwnerA"));
	TestEqual(TEXT("거절 후 마지막 정상 진행 유지"), Cached->RuntimeNPCProgress.Money, int64(90));
	TestEqual(TEXT("거절은 결과 순서를 올리지 않음"), Cached->LastResultSequence, int64(1));
	for (int64 RequestId = 2; RequestId <= 130; ++RequestId)
	{
		FPDServiceCommittedSnapshot Next = Snapshot;
		Next.NpcRequestId = RequestId;
		Next.Progress.Revision = 7 + RequestId;
		if (!TestTrue(TEXT("연속 접수"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Next, Context.Inventory, Receipt, Error))) { return false; }
	}
	TestEqual(TEXT("접수 이력 상한 128개"), Cached->NPCReceipts.Num(), 128);
	TestFalse(TEXT("이력 만료 요청을 다시 적용하지 않음"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Snapshot, Context.Inventory, Receipt, Error));
	TestEqual(TEXT("만료 재전달 뒤 최신 진행 유지"), Cached->RuntimeNPCProgress.Revision, int64(137));
	Context.Server->ResetSession();
	TestFalse(TEXT("세션 파기 후 이전 결과 거절"), Context.Server->AcceptNPCCommittedSnapshot(TEXT("OwnerA"), Snapshot, Context.Inventory, Receipt, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCProfileRestoreFailureTest, "PADO.Core.ProfileSync.NPCRestoreFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 정의 오류는 물품 적용 전에 거절하고, 적용 중 구독 손실은 Complete 실패와 서비스 차단으로 남깁니다. */
bool FPDNPCProfileRestoreFailureTest::RunTest(const FString& Parameters)
{
	using namespace PDNPCProfileLinkTests;
	FContext Context;
	if (!TestTrue(TEXT("NPC 복원 실패 시험 환경"), Context.bValid)) { return false; }
	FString Error;
	Context.Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&) {});
	FPDProfileData Invalid = Context.Profile;
	Invalid.NPCProgress.AcceptedQuests = {TEXT("Q_Removed")};
	Invalid.Items.Inventory[0].Item.Quantity = 1;
	const int32 Before = Context.Inventory->GetRevision();
	TestFalse(TEXT("없는 정의는 복원 실패"), Context.Server->InitializeNPCProfile(TEXT("OwnerA"), &Invalid, Context.Inventory, Context.Services, Error));
	TestEqual(TEXT("NPC 사전 검증 실패는 물품 적용 전 거절"), Context.Inventory->GetRevision(), Before);
	TestFalse(TEXT("복원 실패는 서비스 차단"), Context.Services->IsProgressRestored());
	TestNull(TEXT("사전 검증 실패는 서버 프로필도 등록하지 않음"), Context.Server->FindProfile(TEXT("OwnerA")));
	TestEqual(TEXT("원본 제출 사본 유지"), Invalid.Items.Inventory[0].Item.Quantity, 1);
	const FDelegateHandle Interrupt = Context.Services->OnRuntimeChanged.AddLambda([&]
	{
		Context.Services->OnProgressCommitted.Clear();
	});
	TestFalse(TEXT("부분 적용 뒤 구독이 사라지면 Complete 실패"),
		Context.Server->InitializeNPCProfile(TEXT("OwnerA"), &Context.Profile, Context.Inventory, Context.Services, Error));
	TestFalse(TEXT("부분 적용은 서비스 완료로 표시하지 않음"), Context.Services->IsProgressRestored());
	FPDProfileCheckpoint Checkpoint;
	TestFalse(TEXT("부분 복원 상태로 종료 저장 사본 생성 금지"), Context.Server->CreateExitCheckpoint(TEXT("OwnerA"), Context.Inventory, Checkpoint, Error));
	Context.Services->OnRuntimeChanged.Remove(Interrupt);
	Context.Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&) {});
	TestTrue(TEXT("실패한 적용을 완료로 기록하지 않아 새 복원 가능"),
		Context.Server->InitializeNPCProfile(TEXT("OwnerA"), nullptr, Context.Inventory, Context.Services, Error));
	TestTrue(TEXT("신규 프로필은 시작 물품 유지"), Context.Inventory->CountByItemId(Material) == 2);
	APDStationGameMode* Mode = Context.World->SpawnActor<APDStationGameMode>();
	Mode->GameState = Context.Station;
	Mode->RejectProfileInitialization(Context.Controller);
	TestTrue(TEXT("복원 실패자는 기존 나가기 판정으로 차단"), Context.Station->IsPlayerExiting(Context.Controller->PlayerState));
	TestFalse(TEXT("복원 실패자의 버리기·줍기도 기존 검사로 차단"), Context.Station->CanExchangeItems(Context.Controller->PlayerState));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCResearchCapacityRestoreTest, "PADO.Core.ProfileSync.NPCResearchCapacityRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 연구 확장 칸·저장 장비 용량을 함께 복원하고 같은 값 재적용·새 PlayerState·실패 경계를 검사합니다. */
bool FPDNPCResearchCapacityRestoreTest::RunTest(const FString& Parameters)
{
	using namespace PDNPCProfileLinkTests;
	FContext Context;
	if (!TestTrue(TEXT("연구 용량 복원 환경"), Context.bValid)) { return false; }
	Context.Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&) {});
	FPDServiceResearchLevel Level;
	Level.ResearchId = TEXT("Research_InventorySlots");
	Level.Level = 1;
	Context.Profile.NPCProgress.ResearchLevels.Add(Level);
	for (int32 Slot : {8, 9})
	{
		FPDItemContainerEntry& Entry = Context.Profile.Items.Inventory.AddDefaulted_GetRef();
		Entry.SlotIndex = Slot;
		Entry.Item = FPDItemInstance::MakeNew(Material, Slot - 5);
	}
	const FPDPersonalItemSnapshot Original = Context.Profile.Items;
	FString Error;
	TestEqual(TEXT("실제 기본 용량은 8칸 유지"), Context.Inventory->GetBaseSlotCapacity(), 8);
	TestFalse(TEXT("연구 전 기본 용량 검사는 재현 데이터의 8번 칸을 거절"), Context.Inventory->ValidateSnapshot(Original, Error));
	/** 초기 변경 구독을 놓친 경우에도 코어의 명시적 연구 갱신이 용량을 적용해야 합니다. */
	UPDResearchComponent* Research = Context.Body->GetPlayerState<APDPlayerState>()->GetResearchComponent();
	Context.Services->OnRuntimeChanged.RemoveAll(Research);
	if (!TestTrue(TEXT("확장 칸이 찬 프로필 입장: ") + Error,
		Context.Server->InitializeNPCProfile(TEXT("Expanded"), &Context.Profile, Context.Inventory, Context.Services, Error))) { return false; }
	TestEqual(TEXT("연구 1단계는 기본 10칸"), Context.Inventory->GetBaseSlotCapacity(), 10);
	const FPDPersonalItemSnapshot Restored = Context.Inventory->MakeSnapshot();
	TestTrue(TEXT("확장 칸의 개체·수량 포함 전체 물품 보존"),
		FPDPersonalItemSnapshot::StaticStruct()->CompareScriptStruct(&Original, &Restored, 0));
	const int32 Revision = Context.Inventory->GetRevision();
	TestTrue(TEXT("동일 초기화 재요청"), Context.Server->InitializeNPCProfile(TEXT("Expanded"), &Context.Profile, Context.Inventory, Context.Services, Error));
	TestEqual(TEXT("중복 초기화가 용량·물품 개정을 늘리지 않음"), Context.Inventory->GetRevision(), Revision);
	TestEqual(TEXT("중복 초기화로 연구 슬롯을 중첩하지 않음"), Context.Inventory->GetBaseSlotCapacity(), 10);
	TestEqual(TEXT("연구 효과를 중복 생성하지 않음"), Context.Body->GetPlayerState<APDPlayerState>()->GetPDAbilitySystemComponent()
		->GetGameplayEffectCount(UPDGE_ResearchStats::StaticClass(), nullptr), 1);

	ATPSCharacterBase* NextBody = PDCharacterTestUtils::SpawnPlayerCharacter(Context.World);
	APDPlayerState* NextState = NextBody->GetPlayerState<APDPlayerState>();
	UPDInventoryComponent* NextInventory = NextState->GetInventoryComponent();
	NextInventory->SetCatalogOverride(const_cast<UPDItemCatalog*>(Context.Inventory->GetCatalog()));
	NextState->SetOwner(Context.Controller);
	Context.Controller->PlayerState = NextState;
	Context.Controller->Possess(NextBody);
	/** 새 몸 생성 당시의 연구 반영을 제거해, 같은 진행값의 NoChange 복원 경로를 독립적으로 확인합니다. */
	NextInventory->ServerSetBaseCapacityBonus(UPDResearchComponent::CapacityBonusSource, 0, 0.f);
	TestEqual(TEXT("새 인벤토리는 연구 반영 전 기본 8칸"), NextInventory->GetBaseSlotCapacity(), 8);
	TestTrue(TEXT("같은 NPC 진행·새 PlayerState 복원"), Context.Server->InitializeNPCProfile(TEXT("Expanded"), nullptr, NextInventory, Context.Services, Error));
	TestEqual(TEXT("NoChange에도 연구 용량 갱신"), NextInventory->GetBaseSlotCapacity(), 10);
	TestEqual(TEXT("복원으로 NPC Revision을 증가시키지 않음"), Context.Services->GetRuntimeState().Revision, Context.Profile.NPCProgress.Revision);
	const FPDPersonalItemSnapshot NextItems = NextInventory->MakeSnapshot();
	TestTrue(TEXT("새 인벤토리에 전체 물품 그대로 복원"), FPDPersonalItemSnapshot::StaticStruct()->CompareScriptStruct(&Original, &NextItems, 0));

	FContext Equipped;
	Equipped.Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&) {});
	Equipped.Profile.NPCProgress.ResearchLevels.Add(Level);
	Equipped.Profile.Items = Original;
	FPDItemContainerEntry& Bag = Equipped.Profile.Items.Equipment.AddDefaulted_GetRef();
	Bag.SlotIndex = UPDInventoryComponent::BackpackSlot;
	Bag.Item = FPDItemInstance::MakeNew(Backpack, 1);
	FPDItemContainerEntry& Cargo = Equipped.Profile.Items.Inventory.AddDefaulted_GetRef();
	Cargo.SlotIndex = 13;
	Cargo.Item = FPDItemInstance::MakeNew(Material, 1);
	TestTrue(TEXT("연구 2칸과 저장 배낭 4칸 합산 복원"), Equipped.Server->InitializeNPCProfile(TEXT("Equipped"), &Equipped.Profile, Equipped.Inventory, Equipped.Services, Error));
	TestEqual(TEXT("연구와 배낭 총 14칸"), Equipped.Inventory->GetSlotCapacity(), 14);

	FContext Invalid;
	Invalid.Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&) {});
	Invalid.Profile.NPCProgress.ResearchLevels.Add(Level);
	Invalid.Profile.Items = Original;
	Invalid.Profile.Items.Inventory.Last().SlotIndex = 10;
	TestFalse(TEXT("확정 용량 밖의 10번 칸은 계속 거절"), Invalid.Server->InitializeNPCProfile(TEXT("Invalid"), &Invalid.Profile, Invalid.Inventory, Invalid.Services, Error));
	TestFalse(TEXT("부분 적용 실패는 서비스 이용 금지"), Invalid.Services->IsProgressRestored());
	TestNull(TEXT("실패한 물품은 서버 프로필로 등록하지 않음"), Invalid.Server->FindProfile(TEXT("Invalid")));
	TestEqual(TEXT("실패해도 제출 물품을 임의 수정하지 않음"), Invalid.Profile.Items.Inventory.Last().SlotIndex, 10);
	return true;
}

#endif
