#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDProfileSaveGame.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/Struct/PDRaidResultPresentation.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace PDRaidPersistenceTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_RaidMaterial, "Test.Raid.Record.Material");

	/** 실제 플레이어 인벤토리와 별도 GameInstance 소유 저장 객체를 함께 유지합니다. */
	struct FContext
	{
		FWorldContext* WorldContext = nullptr;
		UWorld* World = nullptr;
		TStrongObjectPtr<UGameInstance> WriterInstance{NewObject<UGameInstance>()};
		TStrongObjectPtr<UGameInstance> ReaderInstance{NewObject<UGameInstance>()};
		TStrongObjectPtr<UPDProfileSubsystem> Writer{NewObject<UPDProfileSubsystem>(WriterInstance.Get())};
		TStrongObjectPtr<UPDProfileSubsystem> Reader{NewObject<UPDProfileSubsystem>(ReaderInstance.Get())};
		TStrongObjectPtr<UPDSessionProfileSubsystem> Server{NewObject<UPDSessionProfileSubsystem>(WriterInstance.Get())};
		UPDInventoryComponent* Inventory = nullptr;
		TStrongObjectPtr<UPDItemCatalog> Catalog{NewObject<UPDItemCatalog>()};

		FContext()
		{
			World = PDTestWorldUtils::CreateTestWorld(WorldContext);
			APDPlayerState* State = PDCharacterTestUtils::SpawnPlayerState(World);
			Inventory = State ? State->GetInventoryComponent() : nullptr;
			UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(Catalog.Get());
			Definition->ItemId = TAG_RaidMaterial;
			Definition->MaxStackSize = 20;
			Definition->Weight = 0.5f;
			Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
			FString Error;
			Catalog->Initialize({Definition}, Error);
			if (Inventory)
			{
				Inventory->SetCatalogOverride(Catalog.Get());
			}
			Server->ResetSession();
		}

		~FContext()
		{
			Writer->Deinitialize();
			Reader->Deinitialize();
			PDTestWorldUtils::DestroyTestWorld(World);
		}
	};

	/** 고유 슬롯으로 출격 기록·강제 종료 복구·탈출 저장·실패·구버전 거절을 실제 파일에서 시험합니다. */
	class FRecordRoundTrip final : public IAutomationLatentCommand
	{
	public:
		explicit FRecordRoundTrip(FAutomationTestBase* InTest) : Test(InTest)
		{
			UPDProfileSubsystem::MakeSlotName(OwnerId, SlotId, SlotName);
			UPDProfileSubsystem::MakeSlotName(OwnerId, LegacySlotId, LegacySlotName);
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - StartedAt > 60.0)
			{
				Test->AddError(TEXT("출격 기록 시험 시간 초과. 진행 중 작업의 시험 파일은 유지합니다."));
				return true;
			}
			FString Error;
			if (Stage == 0)
			{
				if (!Test->TestNotNull(TEXT("시험 인벤토리"), Context.Inventory)) { return true; }
				FPDPersonalItemSnapshot Baseline;
				FPDItemContainerEntry Carried;
				Carried.SlotIndex = 0;
				Carried.Item = FPDItemInstance::MakeNew(TAG_RaidMaterial, 2);
				Baseline.Inventory.Add(Carried);
				FPDItemContainerEntry Stashed = Carried;
				Stashed.Item = FPDItemInstance::MakeNew(TAG_RaidMaterial, 4);
				StashInstanceId = Stashed.Item.InstanceId;
				Baseline.Stash.Add(Stashed);
				FPDItemContainerEntry Protected = Carried;
				Protected.Item = FPDItemInstance::MakeNew(TAG_RaidMaterial, 5);
				SafePocketItem = Protected.Item;
				Baseline.SafePocket.Add(Protected);
				Test->TestTrue(TEXT("기존 복원 API로 휴대품·창고 구성"), Context.Inventory->ServerApplySnapshot(Baseline, Error));
				Test->TestTrue(TEXT("고유 슬롯 생성"), Context.Writer->CreateProfile(OwnerId, SlotId, Error));
				FPDProfileCheckpoint Seed;
				Seed.SessionId = FGuid::NewGuid();
				Seed.ProfileId = Context.Writer->GetProfile().ProfileId;
				Seed.ResultId = FGuid::NewGuid();
				Seed.Sequence = 1;
				Seed.Items = Baseline;
				Seed.NPCProgress.Money = 600;
				Seed.NPCProgress.Revision = 10;
				Seed.NPCProgress.CompletedQuests = {TEXT("Quest_FirstCore")};
				Seed.NPCProgress.UnlockedRegions = {TEXT("Region_Next")};
				Seed.LastSelectedAbility = TEXT("Ability_TestSelection");
				Context.Writer->BindSession(Seed.SessionId, Error);
				Test->TestTrue(TEXT("출격 전 물품과 진행 반영"), Context.Writer->CommitCheckpoint(Seed, Context.Inventory, Error));
				Context.Writer->ReleaseSessionBinding();
				Test->TestTrue(TEXT("출격 전 파일 저장"), Context.Writer->RequestSave(Error) > 0);
				Stage = 1;
				return false;
			}
			if (Context.Writer->IsBusy() || Context.Reader->IsBusy()) { return false; }
			if (Stage == 1)
			{
				Test->TestTrue(TEXT("서버 프로필 등록"), Context.Server->RegisterProfile(ParticipantId, Context.Writer->GetProfile(), Context.Inventory, Error));
				Context.Writer->BindSession(Context.Server->GetSessionId(), Error);
				Test->TestTrue(TEXT("출격 기록 체크포인트 생성"), Context.Server->CreateRaidStartCheckpoint(ParticipantId, Context.Inventory, RaidId, Checkpoint, Error));
				Test->TestFalse(TEXT("RPC 생성만으로 시작 허용하지 않음"), Context.Server->IsRaidStartSaved(ParticipantId, Context.Inventory, RaidId));
				Test->TestTrue(TEXT("출격 기록을 로컬 캐시에 반영"), Context.Writer->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
				Test->TestTrue(TEXT("출격 기록 비동기 저장"), Context.Writer->RequestSave(Error) > 0);
				Stage = 2;
				return false;
			}
			if (Stage == 2)
			{
				Test->TestFalse(TEXT("파일 완료라도 서버 ACK 전에는 대기"), Context.Server->IsRaidStartSaved(ParticipantId, Context.Inventory, RaidId));
				Context.Server->AcknowledgeCheckpoint(ParticipantId, Checkpoint.ResultId, true, Context.Writer->GetProfile().ProfileRevision, TEXT(""));
				Test->TestTrue(TEXT("실제 저장 완료 ACK 후 시작 허용"), Context.Server->IsRaidStartSaved(ParticipantId, Context.Inventory, RaidId));
				Test->TestTrue(TEXT("재실행을 모사한 새 캐시에서 파일 로드"), Context.Reader->RequestLoadProfile(OwnerId, SlotId, Error));
				Stage = 3;
				return false;
			}
			if (Stage == 3)
			{
				const FPDProfileData Recovered = Context.Reader->GetProfile();
				if (!Test->TestTrue(TEXT("복구 파일의 창고 항목 유지"), Context.Reader->HasProfile() && Recovered.Items.Stash.Num() == 1)) { return true; }
				Test->TestTrue(TEXT("미완료 출격 감지"), Context.Reader->DidRecoverUnfinishedRaid());
				Test->TestTrue(TEXT("미탈출 휴대품 복구 차단"), Recovered.Items.Inventory.IsEmpty() && Recovered.Items.Equipment.IsEmpty() && Recovered.Items.Quickslots.IsEmpty());
				Test->TestFalse(TEXT("메모리 출격 기록 해제"), Recovered.ActiveRaidId.IsValid());
				Test->TestEqual(TEXT("원래 창고 물품 유지"), Recovered.Items.Stash[0].Item.InstanceId, StashInstanceId);
				Test->TestTrue(TEXT("미완료 출격 복구 파일에도 안전주머니 ID·수량 보존"),
					Recovered.Items.SafePocket.Num() == 1 && Recovered.Items.SafePocket[0].Item == SafePocketItem);
				Test->TestEqual(TEXT("복구한 출격 식별자 유지"), Recovered.ResolvedRaidId, RaidId);
				Test->TestEqual(TEXT("미완료 출격 손실은 NPC 재화를 지우지 않음"), Recovered.NPCProgress.Money, int64(600));
				Test->TestEqual(TEXT("손실 복구는 NPC 개정을 증가시키지 않음"), Recovered.NPCProgress.Revision, int64(10));
				Test->TestTrue(TEXT("탈출 실패에도 개인 해금 유지"), Recovered.NPCProgress.UnlockedRegions.Contains(TEXT("Region_Next")));
				Test->TestEqual(TEXT("손실 복구 후 능력 선택 유지"), Recovered.LastSelectedAbility, FName(TEXT("Ability_TestSelection")));
				RecoveryRevision = Recovered.ProfileRevision;
				Test->TestFalse(TEXT("복구 결과 자동 저장 완료"), Context.Reader->IsDirty());
				Context.Reader->RequestLoadProfile(OwnerId, SlotId, Error);
				Stage = 4;
				return false;
			}
			if (Stage == 4)
			{
				Test->TestFalse(TEXT("복구 완료 파일 재로드는 손실을 반복하지 않음"), Context.Reader->DidRecoverUnfinishedRaid());
				Test->TestEqual(TEXT("재로드 Revision 유지"), Context.Reader->GetProfile().ProfileRevision, RecoveryRevision);
				Context.Inventory->ServerCreateItem(TAG_RaidMaterial, 5);
				Test->TestTrue(TEXT("정상 탈출 결과와 기록 해제 생성"), Context.Server->CreateRaidResultCheckpoint(ParticipantId, Context.Inventory, RaidId, Checkpoint, Error));
				Test->TestTrue(TEXT("정상 탈출 결과 반영"), Context.Writer->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
				Context.Writer->RequestSave(Error);
				Stage = 5;
				return false;
			}
			if (Stage == 5)
			{
				Context.Server->AcknowledgeCheckpoint(ParticipantId, Checkpoint.ResultId, true, Context.Writer->GetProfile().ProfileRevision, TEXT(""));
				Context.Reader->RequestLoadProfile(OwnerId, SlotId, Error);
				Stage = 6;
				return false;
			}
			if (Stage == 6)
			{
				if (!Test->TestTrue(TEXT("탈출 저장의 인벤토리 복원"), Context.Reader->GetProfile().Items.Inventory.Num() == 1)) { return true; }
				Test->TestFalse(TEXT("완료된 탈출을 강제 종료 실패로 오인하지 않음"), Context.Reader->DidRecoverUnfinishedRaid());
				Test->TestEqual(TEXT("획득품 포함 탈출 물품 보존"), Context.Reader->GetProfile().Items.Inventory[0].Item.Quantity, 7);
				Test->TestTrue(TEXT("탈출 파일에도 안전주머니 보존"), Context.Reader->GetProfile().Items.SafePocket.Num() == 1 &&
					Context.Reader->GetProfile().Items.SafePocket[0].Item == SafePocketItem);
				RaidId = FGuid::NewGuid();
				Context.Server->CreateRaidStartCheckpoint(ParticipantId, Context.Inventory, RaidId, Checkpoint, Error);
				Context.Writer->CommitCheckpoint(Checkpoint, Context.Inventory, Error);
				Context.Writer->SetDebugSaveFailures(1);
				Context.Writer->RequestSave(Error);
				Stage = 7;
				return false;
			}
			if (Stage == 7)
			{
				Context.Server->AcknowledgeCheckpoint(ParticipantId, Checkpoint.ResultId, false, 0, TEXT("출격 기록 실패 주입"));
				Test->TestFalse(TEXT("출격 기록 파일 실패 시 시작 보류"), Context.Server->IsRaidStartSaved(ParticipantId, Context.Inventory, RaidId));
				Test->TestTrue(TEXT("실패 후 캐시 유지"), Context.Writer->IsDirty());
				Context.Writer->RequestSave(Error);
				Stage = 8;
				return false;
			}
			if (Stage == 8)
			{
				Context.Server->AcknowledgeCheckpoint(ParticipantId, Checkpoint.ResultId, true, Context.Writer->GetProfile().ProfileRevision, TEXT(""));
				Test->TestTrue(TEXT("재시도 성공 ACK 후 시작 가능"), Context.Server->IsRaidStartSaved(ParticipantId, Context.Inventory, RaidId));
				Context.Server->CreateRaidResultCheckpoint(ParticipantId, Context.Inventory, RaidId, Checkpoint, Error);
				Context.Writer->CommitCheckpoint(Checkpoint, Context.Inventory, Error);
				Context.Writer->SetDebugSaveFailures(1);
				Context.Writer->RequestSave(Error);
				Stage = 9;
				return false;
			}
			if (Stage == 9)
			{
				Test->TestTrue(TEXT("탈출 파일 실패는 저장 완료 아님"), Context.Writer->IsDirty());
				Context.Reader->RequestLoadProfile(OwnerId, SlotId, Error);
				Stage = 10;
				return false;
			}
			if (Stage == 10)
			{
				Test->TestTrue(TEXT("탈출 미저장 파일은 기존 미완료 출격으로 복구"), Context.Reader->DidRecoverUnfinishedRaid());
				Test->TestTrue(TEXT("미저장 탈출로 출격 전 휴대품이 다시 살아나지 않음"), Context.Reader->GetProfile().Items.Inventory.IsEmpty());
				UPDProfileSaveGame* Legacy = NewObject<UPDProfileSaveGame>();
				Legacy->SaveVersion = 1;
				Legacy->OwnerId = OwnerId;
				Legacy->Profile = Context.Writer->GetProfile();
				Test->TestTrue(TEXT("고유 구버전 시험 파일 생성"), UGameplayStatics::SaveGameToSlot(Legacy, LegacySlotName, 0));
				Context.Reader->RequestLoadProfile(OwnerId, LegacySlotId, Error);
				Stage = 11;
				return false;
			}
			if (Stage == 11)
			{
				Test->TestTrue(TEXT("구버전 거절 후 기존 복구 캐시 유지"), Context.Reader->GetProfile().Items.Inventory.IsEmpty());
				Test->TestTrue(TEXT("구버전 파일은 현재 선택 슬롯으로 바꾸지 않음"), Context.Reader->GetSelectedSlotName() != LegacySlotName);
			}
			const UPDProfileSaveGame* Updated = Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromSlot(LegacySlotName, 0));
			if (Test->TestNotNull(TEXT("거절된 구버전 파일 보존"), Updated))
			{
				Test->TestEqual(TEXT("구버전 자동 변환 없음"), Updated->SaveVersion, 1);
			}
			/** 이 시험이 만든 고유 파일만 삭제합니다. 사용자 슬롯을 대상으로 하지 않습니다. */
			Test->TestTrue(TEXT("출격 시험 파일 정리"), UGameplayStatics::DeleteGameInSlot(SlotName, 0));
			Test->TestTrue(TEXT("구버전 시험 파일 정리"), UGameplayStatics::DeleteGameInSlot(LegacySlotName, 0));
			return true;
		}

	private:
		FAutomationTestBase* Test;
		FContext Context;
		FPDItemInstance SafePocketItem;
		FString OwnerId = TEXT("PADO_Automation_Raid_Record");
		FString ParticipantId = TEXT("RecordOwner");
		FString SlotId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FString LegacySlotId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FString SlotName, LegacySlotName;
		FGuid RaidId = FGuid::NewGuid();
		FGuid StashInstanceId;
		FPDProfileCheckpoint Checkpoint;
		int64 RecoveryRevision = 0;
		int32 Stage = 0;
		double StartedAt = FPlatformTime::Seconds();
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidPersistenceStorageTest, "PADO.Core.Profile.RaidPersistenceStorage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidPersistenceStorageTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDRaidPersistenceTests::FRecordRoundTrip(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidPersistenceGateTest, "PADO.Core.Raid.PersistenceGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 매치 시작이 로딩·프로필·파일 ACK 조건을 생략하지 않고 종료 중에도 열리지 않는지 검증합니다. */
bool FPDRaidPersistenceGateTest::RunTest(const FString& Parameters)
{
	PDRaidPersistenceTests::FContext Context;
	APDRaidGameMode* Mode = Context.World->SpawnActor<APDRaidGameMode>();
	APDRaidGameState* State = Context.World->SpawnActor<APDRaidGameState>();
	if (!TestNotNull(TEXT("레이드 규칙"), Mode) || !TestNotNull(TEXT("레이드 상태"), State)) { return false; }
	Mode->GameState = State;
	FNameProperty* MatchProperty = FindFProperty<FNameProperty>(AGameMode::StaticClass(), TEXT("MatchState"));
	if (!TestNotNull(TEXT("매치 단계 속성"), MatchProperty)) { return false; }
	MatchProperty->SetPropertyValue_InContainer(Mode, MatchState::WaitingToStart);
	Mode->NumPlayers = 1;
	TestFalse(TEXT("Seamless 참가자 초기화 전 시작 거절"), Mode->ReadyToStartMatch_Implementation());
	Mode->bSeamlessPlayersInitialized = true;
	Mode->NumTravellingPlayers = 1;
	TestFalse(TEXT("로딩 중 참가자가 남으면 기록 저장 단계 진입 거절"), Mode->ReadyToStartMatch_Implementation());
	Mode->NumTravellingPlayers = 0;
	TestFalse(TEXT("파일 ACK를 확인할 서버 프로필이 없으면 시작 거절"), Mode->ReadyToStartMatch_Implementation());
	Mode->StartMatch();
	TestEqual(TEXT("직접 StartMatch도 기록 저장 게이트를 우회하지 않음"), Mode->GetMatchState(), MatchState::WaitingToStart);
	Mode->bHostClosing = true;
	TestFalse(TEXT("호스트 종료 중에는 시작 거절"), Mode->ReadyToStartMatch_Implementation());
	const FGuid RaidId = FGuid::NewGuid();
	State->SetRaidStartPending(RaidId, true);
	TestTrue(TEXT("UI 출격 저장 대기 상태"), State->IsRaidStartPending());
	TestEqual(TEXT("UI 이번 출격 ID"), State->GetRaidId(), RaidId);
	State->SetRaidStartPending(RaidId, false);
	TestFalse(TEXT("실제 시작 뒤 대기 해제"), State->IsRaidStartPending());
	TestFalse(TEXT("출격 기록 전 로딩 단절은 휴대품 보존"), UPDGameFlowSubsystem::ShouldApplyRaidDisconnectLoss(false, false, false));
	TestTrue(TEXT("시작 복제가 늦어도 미완료 출격 기록의 단절은 손실"), UPDGameFlowSubsystem::ShouldApplyRaidDisconnectLoss(false, true, false));
	TestTrue(TEXT("진행 중 미탈출자는 기존 손실 규칙 유지"), UPDGameFlowSubsystem::ShouldApplyRaidDisconnectLoss(true, false, false));
	TestFalse(TEXT("복제보다 먼저 성공 RPC를 받은 탈출자는 보존"), UPDGameFlowSubsystem::ShouldApplyRaidDisconnectLoss(false, true, true));
	TestFalse(TEXT("진행 중 탈출 완료자의 보존"), UPDGameFlowSubsystem::ShouldApplyRaidDisconnectLoss(true, true, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidPersistenceIdentityTest, "PADO.Core.ProfileSync.RaidPersistenceIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 참가자별 기록 ACK와 물품 변경·다른 출격·일반 저장·취소의 상호작용을 검증합니다. */
bool FPDRaidPersistenceIdentityTest::RunTest(const FString& Parameters)
{
	PDRaidPersistenceTests::FContext Context;
	FString Error;
	Context.Writer->CreateProfile(TEXT("RaidIdentityTest"), FGuid::NewGuid().ToString(EGuidFormats::Digits), Error);
	FPDProfileData Profile = Context.Writer->GetProfile();
	TestTrue(TEXT("첫 참가자 등록"), Context.Server->RegisterProfile(TEXT("First"), Profile, Context.Inventory, Error));
	APDPlayerState* Second = PDCharacterTestUtils::SpawnPlayerState(Context.World);
	UPDInventoryComponent* OtherInventory = Second->GetInventoryComponent();
	OtherInventory->SetCatalogOverride(Context.Catalog.Get());
	Profile.ProfileId = FGuid::NewGuid();
	Context.Server->RegisterProfile(TEXT("Second"), Profile, OtherInventory, Error);
	Context.Writer->BindSession(Context.Server->GetSessionId(), Error);
	const FGuid RaidId = FGuid::NewGuid();
	FPDProfileCheckpoint First, Other;
	TestTrue(TEXT("첫 참가자 기록 생성"), Context.Server->CreateRaidStartCheckpoint(TEXT("First"), Context.Inventory, RaidId, First, Error));
	TestTrue(TEXT("두 번째 참가자 기록 생성"), Context.Server->CreateRaidStartCheckpoint(TEXT("Second"), OtherInventory, RaidId, Other, Error));
	Context.Server->AcknowledgeCheckpoint(TEXT("First"), First.ResultId, true, 2, TEXT(""));
	TestTrue(TEXT("성공한 본인 기록만 시작 준비 완료"), Context.Server->IsRaidStartSaved(TEXT("First"), Context.Inventory, RaidId));
	TestFalse(TEXT("다른 참가자 ACK를 대신 사용할 수 없음"), Context.Server->IsRaidStartSaved(TEXT("Second"), OtherInventory, RaidId));
	Context.Server->AcknowledgeCheckpoint(TEXT("Second"), Other.ResultId, true, 2, TEXT(""));
	TestTrue(TEXT("두 번째 실제 ACK 반영"), Context.Server->IsRaidStartSaved(TEXT("Second"), OtherInventory, RaidId));
	Context.Inventory->ServerCreateItem(PDRaidPersistenceTests::TAG_RaidMaterial, 1);
	TestFalse(TEXT("저장 중 바뀐 물품은 이전 기록으로 시작 불가"), Context.Server->IsRaidStartSaved(TEXT("First"), Context.Inventory, RaidId));
	FPDProfileCheckpoint Updated;
	Context.Server->CreateRaidStartCheckpoint(TEXT("First"), Context.Inventory, RaidId, Updated, Error);
	TestFalse(TEXT("이전 기록 ACK가 새 사본을 완료시키지 않음"), Context.Server->AcknowledgeCheckpoint(TEXT("First"), First.ResultId, true, 2, TEXT("")));
	Context.Server->AcknowledgeCheckpoint(TEXT("First"), Updated.ResultId, true, 3, TEXT(""));
	TestTrue(TEXT("최신 사본 저장 후 시작 가능"), Context.Server->IsRaidStartSaved(TEXT("First"), Context.Inventory, RaidId));
	Context.Writer->CommitCheckpoint(Updated, Context.Inventory, Error);
	FPDProfileCheckpoint Generic;
	Context.Server->CreateCheckpoint(TEXT("First"), Context.Inventory, Generic, Error);
	TestEqual(TEXT("일반 체크포인트도 출격 기록을 보존"), Generic.ActiveRaidId, RaidId);
	TestTrue(TEXT("일반 결과 반영"), Context.Writer->CommitCheckpoint(Generic, Context.Inventory, Error));
	FPDProfileCheckpoint Invalid = Generic;
	Invalid.ResultId = FGuid::NewGuid();
	++Invalid.Sequence;
	Invalid.ActiveRaidId.Invalidate();
	Invalid.ResolvedRaidId = FGuid::NewGuid();
	TestFalse(TEXT("다른 출격 결과로 현재 기록 해제 불가"), Context.Writer->CommitCheckpoint(Invalid, Context.Inventory, Error));
	TestFalse(TEXT("서버도 다른 출격 결과를 거절"), Context.Server->CreateRaidResultCheckpoint(TEXT("First"), Context.Inventory, FGuid::NewGuid(), Invalid, Error));
	TestTrue(TEXT("미완료 일반 저장을 최신 출격 결과로 대체"), Context.Server->CreateRaidResultCheckpoint(TEXT("First"), Context.Inventory, RaidId, Updated, Error));
	TestTrue(TEXT("정상 취소 결과 반영"), Context.Writer->CommitCheckpoint(Updated, Context.Inventory, Error));
	TestFalse(TEXT("취소 결과가 현재 기록을 해제"), Context.Writer->GetProfile().ActiveRaidId.IsValid());
	TestEqual(TEXT("시작 전 정상 취소는 휴대품 보존"), Context.Writer->GetProfile().Items.Inventory.Num(), 1);
	TestFalse(TEXT("이미 확정한 출격 ID를 다시 시작하지 않음"), Context.Server->CreateRaidStartCheckpoint(TEXT("First"), Context.Inventory, RaidId, Invalid, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidResultPresentationTest, "PADO.Core.Raid.ResultPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 기존 출격 스냅샷·실패 손실 규칙을 결과 화면 자료가 다시 실행하지 않고 읽기만 하는지 검증합니다. */
bool FPDRaidResultPresentationTest::RunTest(const FString& Parameters)
{
	PDRaidPersistenceTests::FContext Context;
	FString Error;
	if (!TestNotNull(TEXT("결과 시험 인벤토리"), Context.Inventory)) { return false; }

	FPDPersonalItemSnapshot StartItems;
	FPDItemContainerEntry Carried;
	Carried.SlotIndex = 0;
	Carried.Item = FPDItemInstance::MakeNew(PDRaidPersistenceTests::TAG_RaidMaterial, 2);
	StartItems.Inventory.Add(Carried);
	FPDItemContainerEntry Protected = Carried;
	Protected.Item = FPDItemInstance::MakeNew(PDRaidPersistenceTests::TAG_RaidMaterial, 5);
	StartItems.SafePocket.Add(Protected);
	FPDItemContainerEntry Stashed = Carried;
	Stashed.Item = FPDItemInstance::MakeNew(PDRaidPersistenceTests::TAG_RaidMaterial, 7);
	StartItems.Stash.Add(Stashed);
	TestTrue(TEXT("기존 스냅샷 복원으로 시작 물품 구성"), Context.Inventory->ServerApplySnapshot(StartItems, Error));

	FPDProfileData Submitted;
	Submitted.ProfileId = FGuid::NewGuid();
	Submitted.ProfileRevision = 1;
	TestTrue(TEXT("결과 시험 서버 프로필 등록"), Context.Server->RegisterProfile(TEXT("ResultOwner"), Submitted, Context.Inventory, Error));
	const FGuid RaidId = FGuid::NewGuid();
	FPDProfileCheckpoint Checkpoint;
	TestTrue(TEXT("결과 비교용 출격 시작 스냅샷 생성"),
		Context.Server->CreateRaidStartCheckpoint(TEXT("ResultOwner"), Context.Inventory, RaidId, Checkpoint, Error));

	Context.Inventory->ServerCreateItem(PDRaidPersistenceTests::TAG_RaidMaterial, 3);
	const FPDPersonalItemSnapshot BeforeResolution = Context.Inventory->MakeSnapshot();
	FPDRaidResultPresentation Extracted;
	TestTrue(TEXT("탈출 결과 표시 자료 생성"), Context.Server->BuildRaidResultPresentation(TEXT("ResultOwner"), RaidId,
		TEXT("Region_Test"), true, false, EPDRaidResultEndReason::SafeExtraction, 10.0, 40.0, BeforeResolution, BeforeResolution, Extracted, Error));
	TestTrue(TEXT("탈출 결과는 성공으로 표시"), Extracted.bExtracted);
	TestEqual(TEXT("탈출 종료 사유"), Extracted.EndReason, EPDRaidResultEndReason::SafeExtraction);
	TestEqual(TEXT("생존 시간은 서버 시각 차이"), Extracted.SurvivalSeconds, 30.0f);
	TestEqual(TEXT("시작 뒤 늘어난 수량만 획득품"), Extracted.AcquiredItemCount, 3);
	TestEqual(TEXT("정상 탈출은 손실 없음"), Extracted.LostItemCount, 0);
	TestEqual(TEXT("탈출 후 보존 물품 총량"), Extracted.FinalItemCount, 17);
	TestEqual(TEXT("귀환 휴대품은 창고 제외"), Extracted.ReturnedItemCount, 10);
	TestFalse(TEXT("같은 종류의 창고 개체도 귀환 목록에서 제외"), Extracted.ReturnedItems.ContainsByPredicate(
		[&](const FPDRaidResultItem& Item) { return Item.InstanceId == Stashed.Item.InstanceId; }));

	const FPDPersonalItemSnapshot Failed = UPDProfileSubsystem::MakeFailedRaidSnapshot(BeforeResolution);
	FPDRaidResultPresentation FailedResult;
	TestTrue(TEXT("실패 결과 표시 자료 생성"), Context.Server->BuildRaidResultPresentation(TEXT("ResultOwner"), RaidId,
		TEXT("Region_Test"), false, true, EPDRaidResultEndReason::Death, 10.0, 50.0, BeforeResolution, Failed, FailedResult, Error));
	TestFalse(TEXT("실패 결과는 성공으로 표시하지 않음"), FailedResult.bExtracted);
	TestEqual(TEXT("사망 종료 사유"), FailedResult.EndReason, EPDRaidResultEndReason::Death);
	TestTrue(TEXT("전원 결과 확정 상태 전달"), FailedResult.bPartyResolved);
	TestEqual(TEXT("실패 전 획득품은 별도 표시"), FailedResult.AcquiredItemCount, 3);
	TestEqual(TEXT("실패로 사라진 휴대품만 손실"), FailedResult.LostItemCount, 5);
	TestEqual(TEXT("안전주머니 보존 뒤 최종 물품 총량"), FailedResult.FinalItemCount, 12);
	TestEqual(TEXT("실패 귀환 목록은 안전주머니만 포함"), FailedResult.ReturnedItemCount, 5);
	TestTrue(TEXT("안전주머니는 손실 목록에 없음"), FailedResult.LostItems.Num() == 1 && FailedResult.LostItems[0].Quantity == 5);
	FPDRaidResultPresentation Disconnected;
	TestTrue(TEXT("연결 종료 결과 표시 자료 생성"), Context.Server->BuildRaidResultPresentation(TEXT("ResultOwner"), RaidId,
		TEXT("Region_Test"), false, true, EPDRaidResultEndReason::ConnectionClosed, 10.0, 50.0, BeforeResolution, Failed, Disconnected, Error));
	TestEqual(TEXT("연결 종료 사유"), Disconnected.EndReason, EPDRaidResultEndReason::ConnectionClosed);
	TestFalse(TEXT("탈출 성공과 실패 사유가 섞이면 거절"), Context.Server->BuildRaidResultPresentation(TEXT("ResultOwner"), RaidId,
		TEXT("Region_Test"), true, true, EPDRaidResultEndReason::Death, 10.0, 50.0, BeforeResolution, BeforeResolution, Disconnected, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidCorpseResultTest, "PADO.Core.Raid.CorpseResult",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidCorpseResultTest::RunTest(const FString& Parameters)
{
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	ON_SCOPE_EXIT
	{
		World->EndPlay(EEndPlayReason::Quit);
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	World->InitializeActorsForPlay(FURL());
	auto* Mode = World->SpawnActor<APDRaidGameMode>();
	auto* State = World->SpawnActor<APDRaidGameState>();
	auto* Victim = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* Looter = PDCharacterTestUtils::SpawnPlayerState(World);
	auto* Controller = World->SpawnActor<APDPlayerController>();
	if (!Mode || !State || !Victim || !Looter || !Controller) { AddError(TEXT("Raid actors unavailable")); return false; }
	Mode->GameState = State;
	World->SetGameState(State);
	auto* AuthorityMode = FindFProperty<FObjectProperty>(UWorld::StaticClass(), TEXT("AuthorityGameMode"));
	auto* MatchPhase = FindFProperty<FNameProperty>(AGameMode::StaticClass(), TEXT("MatchState"));
	if (!TestNotNull(TEXT("Authority mode property"), AuthorityMode) || !TestNotNull(TEXT("Match state property"), MatchPhase)) { return false; }
	AuthorityMode->SetObjectPropertyValue_InContainer(World, Mode);
	MatchPhase->SetPropertyValue_InContainer(Mode, MatchState::InProgress);
	Mode->RaidId = FGuid::NewGuid();
	auto* Owner = Victim->GetPlayerState<APDPlayerState>();
	Controller->PlayerState = Owner;
	Owner->SetOwner(Controller);
	Controller->Possess(Victim);
	State->PlayerArray = {Owner, Looter};
	Mode->InitializeRaidParticipants();
	Controller->InitializeSessionProfile();

	auto* Inventory = Owner->GetInventoryComponent();
	auto* Corpse = Victim->GetCorpseLootComponent();
	auto* Catalog = NewObject<UPDItemCatalog>();
	auto* Definition = NewObject<UPDItemDefinition>(Catalog);
	Definition->ItemId = PDRaidPersistenceTests::TAG_RaidMaterial;
	Definition->MaxStackSize = 20;
	Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
	FString Error;
	if (!TestTrue(TEXT("Test catalog"), Catalog->Initialize({Definition}, Error))) { return false; }
	Inventory->SetCatalogOverride(Catalog);
	Corpse->SetCatalogOverride(Catalog);
	Looter->GetInventoryComponent()->SetCatalogOverride(Catalog);
	const auto Stack = [Definition](int32 Slot, int32 Quantity)
	{
		FPDItemContainerEntry Entry;
		Entry.SlotIndex = Slot;
		Entry.Item = FPDItemInstance::MakeNew(Definition->ItemId, Quantity);
		return Entry;
	};
	FPDPersonalItemSnapshot Start;
	Start.Inventory = {Stack(0, 12), Stack(1, 13)};
	Start.SafePocket = {Stack(0, 2)};
	Start.Stash = {Stack(0, 6)};
	FPDProfileData Profile;
	Profile.ProfileId = FGuid::NewGuid();
	Profile.ProfileRevision = 1;
	Profile.Items = Start;
	Profile.bHasItemSnapshot = true;
	const FString Id = Controller->GetSessionProfileParticipantId();
	auto* Profiles = Instance->GetSubsystem<UPDSessionProfileSubsystem>();
	FPDProfileCheckpoint Checkpoint;
	if (!TestTrue(TEXT("Register starting inventory"), Profiles->RegisterProfile(Id, Profile, Inventory, Error))
		|| !TestTrue(TEXT("Record raid start"), Profiles->CreateRaidStartCheckpoint(Id, Inventory, Mode->RaidId, Checkpoint, Error))) { return false; }

	if (!TestTrue(TEXT("Server handles player death"), Victim->GetHealthComponent()->Kill(nullptr, nullptr))) { return false; }
	TestEqual(TEXT("All bag stacks moved into the corpse"), Corpse->GetContainer().CountByItemId(Definition->ItemId), 25);
	Corpse->ServerBeginViewing(Looter);
	Corpse->ServerRevealItemKindFor(Looter, Definition->ItemId);
	const TArray<FPDItemContainerEntry> Loot = Corpse->GetContainer().GetEntries();
	for (const FPDItemContainerEntry& Entry : Loot)
	{
		FPDInventoryCommand Take;
		Take.Type = EPDInventoryCommandType::TakeFromContainer;
		Take.SourceSlot = Entry.SlotIndex;
		Take.ExpectedSourceId = Entry.Item.InstanceId;
		Take.ExpectedSourceQuantity = Entry.Item.Quantity;
		TestEqual(TEXT("Teammate loots the stack"), Looter->GetInventoryComponent()->ServerExecuteContainerCommand(Take, *Corpse).Status,
			EPDInventoryCommandStatus::Applied);
	}
	TestEqual(TEXT("Corpse is empty before results"), Corpse->GetContainer().GetUsedSlotCount(), 0);
	Mode->RememberInventoryBeforeCorpseLoot(*Inventory);
	const FPDPersonalItemSnapshot Current = Inventory->MakeSnapshot();
	const auto Failed = UPDProfileSubsystem::MakeFailedRaidSnapshot(Current);
	for (const auto End : {EPDRaidResultEndReason::Death, EPDRaidResultEndReason::ConnectionClosed})
	{
		FPDRaidResultPresentation Result;
		if (!TestTrue(TEXT("Owner result after looting"), Mode->BuildRaidResultPresentation(Owner, false, End, Current, Failed, Result))) { return false; }
		TestEqual(TEXT("One lost slot per original stack"), Result.LostItems.Num(), Start.Inventory.Num());
		for (const FPDItemContainerEntry& Entry : Start.Inventory)
		{
			TestTrue(TEXT("Original instance and stack size survive looting"), Result.LostItems.ContainsByPredicate(
				[&Entry](const FPDRaidResultItem& Item) { return Item.InstanceId == Entry.Item.InstanceId && Item.Quantity == Entry.Item.Quantity; }));
		}
		TestTrue(TEXT("Only the safe pocket returns"), Result.ReturnedItems.Num() == 1 && Result.ReturnedItems[0].InstanceId == Start.SafePocket[0].Item.InstanceId);
		TestEqual(TEXT("Stash and safe pocket survive"), Result.FinalItemCount, 8);
	}
	TestEqual(TEXT("Result leaves the looter inventory intact"), Looter->GetInventoryComponent()->GetContainer().CountByItemId(Definition->ItemId), 25);
	return true;
}

#endif
