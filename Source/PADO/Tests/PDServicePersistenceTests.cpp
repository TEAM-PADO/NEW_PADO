#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "NPC/PDServiceNPC.h"
#include "Character/PDPlayerController.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Core/Station/PDStationGameState.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UObject/UnrealType.h"

namespace PDServicePersistenceTests
{
	FPDServicePersistenceContext MakeContext()
	{
		FPDServicePersistenceContext Context;
		Context.SessionId = FGuid::NewGuid();
		Context.ProfileId = FGuid::NewGuid();
		Context.RestoreGenerationId = FGuid::NewGuid();
		return Context;
	}

	FPDServiceResearchLevel MakeLevel(FName Id, int32 Level)
	{
		FPDServiceResearchLevel Entry;
		Entry.ResearchId = Id;
		Entry.Level = Level;
		return Entry;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServicePersistenceTest, "PADO.NPC.Service.Persistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDServicePersistenceTest::RunTest(const FString&)
{
	using namespace PDServicePersistenceTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("World"), World)) return false;
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->Possess(Body);
	APDStationGameState* Station = World->SpawnActor<APDStationGameState>();
	World->SetGameState(Station);
	FPDStationSnapshot* StationState = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	StationState->Participants.AddDefaulted_GetRef().PlayerState = Controller->PlayerState;
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Controller, true);
	UPDServiceComponent* Service = Controller->FindComponentByClass<UPDServiceComponent>();
	if (!TestNotNull(TEXT("Service component"), Service)) return false;

	// 시험 정의: 의뢰 Q_A(연구 서비스·Region_Next 해금), Q_B, 연구 R(최대 5단계).
	UDataTable* Quests = NewObject<UDataTable>();
	Quests->RowStruct = FPDServiceQuestData::StaticStruct();
	FPDServiceQuestData Quest;
	Quest.NpcId = TEXT("NPC_Test");
	Quest.UnlockServices = {FName(TEXT("Research"))};
	Quest.UnlockRegions = {FName(TEXT("Region_Next"))};
	Quests->AddRow(TEXT("Q_A"), Quest);
	Quest.UnlockServices.Reset();
	Quest.UnlockRegions.Reset();
	Quests->AddRow(TEXT("Q_B"), Quest);
	Service->ServiceQuests = Quests;
	UDataTable* Research = NewObject<UDataTable>();
	Research->RowStruct = FPDServiceResearchData::StaticStruct();
	FPDServiceResearchData ResearchRow;
	ResearchRow.Costs = {1, 1, 2, 2, 3};
	ResearchRow.Values = {1, 2, 3, 4, 5};
	Research->AddRow(TEXT("R"), ResearchRow);
	Service->ServiceResearch = Research;
	UDataTable* NPCs = NewObject<UDataTable>();
	NPCs->RowStruct = FPDNPCData::StaticStruct();
	FPDNPCData NPCData;
	NPCData.Quests = {FName(TEXT("Q_A")), FName(TEXT("Q_B"))};
	NPCs->AddRow(TEXT("NPC_Test"), NPCData);
	APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>(FVector(100, 0, 0), FRotator::ZeroRotator);
	NPC->SetData(NPCs, TEXT("NPC_Test"));
	TestTrue(TEXT("NPC session"), Controller->GetInventoryCommandComponent()->ServerOpenService(NPC));
	FPDServiceRequest Request;
	Request.NpcId = TEXT("NPC_Test");
	Request.Service = EPDServiceType::QuestAccept;
	const auto Accept = [&](FName QuestId)
	{
		++Request.RequestId;
		Request.DefinitionId = QuestId;
		Request.ViewRevision = Service->RuntimeState.Revision;
		return Service->HandleRequest(Request);
	};

	// 코어가 Begin을 부르기 전에는 지금처럼 세션 메모리로 동작한다.
	FPDServicePersistenceContext Context = MakeContext();
	FPDServiceProgressData Progress;
	TestTrue(TEXT("Legacy mode keeps services open"), Service->AllowsServiceByPersistence());
	TestTrue(TEXT("Prepare without Begin is rejected"), Service->PrepareProgressRestore(Context, Progress).Code == EPDServiceRestoreCode::NotPrepared);
	FPDServiceProgressData Snapshot;
	TestFalse(TEXT("No snapshot before a completed restore"), Service->TryMakeProgressSnapshot(Snapshot));
	TestTrue(TEXT("Legacy quest accept works"), Accept(TEXT("Q_B")).IsSuccess());

	// Begin: 문맥 확인, 요청 구간(RequestContextId)은 NPC가 만든다, 서비스는 막힌다.
	FPDServicePersistenceContext Empty;
	TestTrue(TEXT("Begin needs session/profile/generation"), Service->BeginProgressRestore(Empty).Code == EPDServiceRestoreCode::InvalidContext);
	const FPDServiceRestoreResult Begun = Service->BeginProgressRestore(Context);
	TestTrue(TEXT("Begin succeeds"), Begun.Code == EPDServiceRestoreCode::Success && Begun.RequestContextId.IsValid());
	Context.RequestContextId = Begun.RequestContextId;
	TestFalse(TEXT("Services blocked while restoring"), Service->AllowsServiceByPersistence());
	TestTrue(TEXT("Service request rejected while restoring"), Accept(TEXT("Q_A")).Code == EPDServiceResultCode::InvalidRequest);

	// 문맥 불일치.
	FPDServicePersistenceContext Wrong = Context;
	Wrong.RequestContextId = FGuid::NewGuid();
	TestTrue(TEXT("Other request context is invalid"), Service->PrepareProgressRestore(Wrong, Progress).Code == EPDServiceRestoreCode::InvalidContext);
	Wrong = Context;
	Wrong.RestoreGenerationId = FGuid::NewGuid();
	TestTrue(TEXT("Other generation is stale"), Service->PrepareProgressRestore(Wrong, Progress).Code == EPDServiceRestoreCode::StaleContext);

	// 값 검증.
	const auto PrepareCode = [&](const FPDServiceProgressData& Value) { return Service->PrepareProgressRestore(Context, Value).Code; };
	FPDServiceProgressData Bad;
	Bad.SchemaVersion = 2;
	TestTrue(TEXT("Newer schema is unsupported"), PrepareCode(Bad) == EPDServiceRestoreCode::UnsupportedVersion);
	Bad = FPDServiceProgressData();
	Bad.Money = -1;
	TestTrue(TEXT("Negative money is invalid"), PrepareCode(Bad) == EPDServiceRestoreCode::InvalidData);
	Bad = FPDServiceProgressData();
	Bad.AcceptedQuests = {FName(TEXT("Q_A")), FName(TEXT("Q_A"))};
	TestTrue(TEXT("Duplicate quest is invalid"), PrepareCode(Bad) == EPDServiceRestoreCode::InvalidData);
	Bad = FPDServiceProgressData();
	Bad.AcceptedQuests = {FName(TEXT("Q_A"))};
	Bad.CompletedQuests = {FName(TEXT("Q_A"))};
	TestTrue(TEXT("Accepted and completed together is invalid"), PrepareCode(Bad) == EPDServiceRestoreCode::InvalidData);
	Bad = FPDServiceProgressData();
	Bad.ResearchLevels.Add(MakeLevel(TEXT("R"), 6));
	TestTrue(TEXT("Research above the maximum is reported, not clamped"), PrepareCode(Bad) == EPDServiceRestoreCode::InvalidData);
	Bad = FPDServiceProgressData();
	Bad.CompletedQuests = {FName(TEXT("Q_Removed"))};
	TestTrue(TEXT("Unknown quest blocks"), PrepareCode(Bad) == EPDServiceRestoreCode::UnknownDefinition);
	Bad = FPDServiceProgressData();
	Bad.UnlockedRegions = {FName(TEXT("Region_Unknown"))};
	TestTrue(TEXT("Unknown region blocks"), PrepareCode(Bad) == EPDServiceRestoreCode::UnknownDefinition);

	// 순서 위반.
	TestTrue(TEXT("Apply needs a prepared token"), Service->ApplyPreparedProgressRestore(Context, FGuid::NewGuid()).Code == EPDServiceRestoreCode::NotPrepared);

	// 정상 복원: 예약 ID(Research·Region_Next)는 지역 맵이 없어도 유효하다.
	Progress.Money = 500;
	Progress.Revision = 7;
	Progress.CompletedQuests = {FName(TEXT("Q_A"))};
	Progress.AcceptedQuests = {FName(TEXT("Q_B"))};
	Progress.UnlockedServices = {FName(TEXT("Research"))};
	Progress.UnlockedRegions = {FName(TEXT("Region_Next"))};
	Progress.ResearchLevels.Add(MakeLevel(TEXT("R"), 2));
	const FPDServiceRestoreResult Prepared = Service->PrepareProgressRestore(Context, Progress);
	TestTrue(TEXT("Reserved IDs prepare"), Prepared.Code == EPDServiceRestoreCode::Success && Prepared.PreparationId.IsValid());
	TestEqual(TEXT("Prepare does not change runtime"), Service->RuntimeState.Money, int64(0));
	TestTrue(TEXT("Complete cannot precede Apply"), Service->CompleteProgressRestore(Context, Prepared.PreparationId).Code == EPDServiceRestoreCode::NotPrepared);
	int32 RegionNotices = 0;
	Service->OnUnlockedRegionsChanged.AddLambda([&RegionNotices](UPDServiceComponent&) { ++RegionNotices; });
	TestTrue(TEXT("Apply succeeds"), Service->ApplyPreparedProgressRestore(Context, Prepared.PreparationId).Code == EPDServiceRestoreCode::Success);
	TestFalse(TEXT("Restored region stays locked until Complete"), Service->HasUnlockedRegion(TEXT("Region_Next")));
	TestEqual(TEXT("Apply sends no region notice"), RegionNotices, 0);
	TestTrue(TEXT("Applied values are plain replacements"), Service->RuntimeState.Money == 500 && Service->RuntimeState.Revision == 7
		&& Service->RuntimeState.GetResearchLevel(TEXT("R")) == 2 && Service->RuntimeState.UnlockedRegions.Contains(TEXT("Region_Next")));
	TestFalse(TEXT("Still blocked after Apply"), Service->AllowsServiceByPersistence());
	TestTrue(TEXT("Complete needs core's commit subscriber"), Service->CompleteProgressRestore(Context, Prepared.PreparationId).Code == EPDServiceRestoreCode::NotPrepared);
	TArray<FPDServiceCommittedSnapshot> Commits;
	Service->OnProgressCommitted.AddLambda([&Commits](const FPDServiceCommittedSnapshot& Committed) { Commits.Add(Committed); });
	TestTrue(TEXT("Complete succeeds"), Service->CompleteProgressRestore(Context, Prepared.PreparationId).Code == EPDServiceRestoreCode::Success);
	TestTrue(TEXT("Services open after Complete"), Service->IsProgressRestored() && Service->AllowsServiceByPersistence());
	TestTrue(TEXT("Restored region unlocks on Complete"), Service->HasUnlockedRegion(TEXT("Region_Next")));
	TestEqual(TEXT("Complete notifies the region change once"), RegionNotices, 1);
	TestTrue(TEXT("Snapshot after restore"), Service->TryMakeProgressSnapshot(Snapshot) && Snapshot.Money == 500 && Snapshot.Revision == 7);
	TestTrue(TEXT("Restore itself sends no commit"), Commits.IsEmpty());

	// 확정 통지: 상태를 바꾼 성공에만 한 번.
	Service->RuntimeState.AcceptedQuests.Reset();
	const FPDServiceResult Accepted = Accept(TEXT("Q_B"));
	TestTrue(TEXT("Accept succeeds after restore"), Accepted.IsSuccess());
	if (TestEqual(TEXT("One commit for one change"), Commits.Num(), 1))
	{
		const FPDServiceCommittedSnapshot& Commit = Commits[0];
		TestTrue(TEXT("Commit carries the request and bound context"), Commit.NpcRequestId == Request.RequestId && Commit.Context == Context
			&& Commit.Service == EPDServiceType::QuestAccept && Commit.NpcId == Request.NpcId);
		TestTrue(TEXT("Commit carries the committed progress"), Commit.Progress.AcceptedQuests.Contains(TEXT("Q_B")) && Commit.Progress.Revision == Service->RuntimeState.Revision);
	}
	TestTrue(TEXT("Replay returns the cached result"), Service->HandleRequest(Request).IsSuccess());
	TestEqual(TEXT("Replay sends no second commit"), Commits.Num(), 1);
	TestTrue(TEXT("Rejected request"), Accept(TEXT("Q_B")).Code == EPDServiceResultCode::InvalidRequest);
	TestEqual(TEXT("Rejection sends no commit"), Commits.Num(), 1);

	// 접수와 파일 저장 상태.
	FPDServiceCheckpointReceipt Receipt;
	Receipt.Context = Context;
	Receipt.NpcRequestId = Accepted.RequestId;
	Receipt.NpcRevision = Accepted.NewRevision;
	Receipt.ResultId = FGuid::NewGuid();
	TestTrue(TEXT("Receipt accepted"), Service->NotifyCheckpointAccepted(Receipt));
	TestTrue(TEXT("Same receipt again is fine"), Service->NotifyCheckpointAccepted(Receipt));
	FPDServiceCheckpointReceipt Other = Receipt;
	Other.ResultId = FGuid::NewGuid();
	TestFalse(TEXT("Different ResultId never overwrites"), Service->NotifyCheckpointAccepted(Other));
	Other = Receipt;
	Other.NpcRequestId += 100;
	Other.ResultId = FGuid::NewGuid();
	Other.NpcRevision = Service->RuntimeState.Revision + 1;
	TestFalse(TEXT("Future revision rejected"), Service->NotifyCheckpointAccepted(Other));
	FPDServiceSaveNotification Save;
	Save.Receipt = Receipt;
	TestTrue(TEXT("Not scheduled yet"), Service->NotifyFileSaveState(Save) && Service->FindSaveNotification(Receipt.NpcRequestId)->State == EPDServiceFileSaveState::NotScheduled);
	Save.SaveRequestId = 1;
	Save.State = EPDServiceFileSaveState::Pending;
	TestTrue(TEXT("Attempt 1 pending"), Service->NotifyFileSaveState(Save));
	Save.State = EPDServiceFileSaveState::Saved;
	TestTrue(TEXT("Attempt 1 saved"), Service->NotifyFileSaveState(Save));
	Save.State = EPDServiceFileSaveState::Pending;
	TestFalse(TEXT("Late pending of a finished attempt is ignored"), Service->NotifyFileSaveState(Save));
	TestTrue(TEXT("State stays saved"), Service->FindSaveNotification(Receipt.NpcRequestId)->State == EPDServiceFileSaveState::Saved);
	Save.SaveRequestId = 2;
	TestTrue(TEXT("Retry starts as a new attempt"), Service->NotifyFileSaveState(Save));
	Save.SaveRequestId = 3;
	Save.State = EPDServiceFileSaveState::Failed;
	TestFalse(TEXT("Another attempt cannot finish the active one"), Service->NotifyFileSaveState(Save));
	Save.SaveRequestId = 2;
	Save.Failure = EPDServiceFileSaveFailure::WriteFailed;
	TestTrue(TEXT("Attempt 2 failed"), Service->NotifyFileSaveState(Save) && Service->FindSaveNotification(Receipt.NpcRequestId)->Failure == EPDServiceFileSaveFailure::WriteFailed);

	// 같은 세션·프로필의 새 복원: 요청 구간 유지, 서비스가 돈 뒤의 옛 개정은 거절, 같은 값은 NoChange.
	FPDServicePersistenceContext Next = Context;
	Next.RestoreGenerationId = FGuid::NewGuid();
	const FPDServiceRestoreResult Again = Service->BeginProgressRestore(Next);
	TestTrue(TEXT("Same session/profile keeps the request context"), Again.IsSuccess() && Again.RequestContextId == Context.RequestContextId);
	Next.RequestContextId = Again.RequestContextId;
	TestFalse(TEXT("Receipts of the previous generation are ignored"), Service->NotifyFileSaveState(Save));
	TestTrue(TEXT("Older revision after services ran conflicts"), Service->PrepareProgressRestore(Next, Progress).Code == EPDServiceRestoreCode::RevisionConflict);
	FPDServiceProgressData Current;
	Current = Service->MakeProgressData();
	const FPDServiceRestoreResult Same = Service->PrepareProgressRestore(Next, Current);
	TestTrue(TEXT("Same values prepare"), Same.IsSuccess());
	TestTrue(TEXT("Same values apply as NoChange"), Service->ApplyPreparedProgressRestore(Next, Same.PreparationId).Code == EPDServiceRestoreCode::NoChange);
	TestTrue(TEXT("NoChange can complete"), Service->CompleteProgressRestore(Next, Same.PreparationId).IsSuccess());

	// 다른 프로필: 새 요청 구간, 결과 캐시도 함께 교체.
	FPDServicePersistenceContext Switched = MakeContext();
	const FPDServiceRestoreResult NewOwner = Service->BeginProgressRestore(Switched);
	TestTrue(TEXT("Different profile gets a new request context"), NewOwner.IsSuccess() && NewOwner.RequestContextId != Context.RequestContextId);
	TestTrue(TEXT("Result cache is replaced with the context"), Service->RecentResults.IsEmpty());
	Switched.RequestContextId = NewOwner.RequestContextId;
	Service->AbortProgressRestore(Switched);
	TestFalse(TEXT("Abort keeps services blocked"), Service->AllowsServiceByPersistence());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
