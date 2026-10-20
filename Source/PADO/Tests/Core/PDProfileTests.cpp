#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Profile/PDProfileSaveGame.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/StrongObjectPtr.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProfileProgressUnlock, "Item.Id.Test.ProfileProgressUnlock");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfilePersistenceFormatTest, "PADO.Core.Profile.PersistentFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 현재 형식만 허용하고 파일·서버·체크포인트가 공유하는 진행 형식 검사를 검증합니다. */
bool FPDProfilePersistenceFormatTest::RunTest(const FString& Parameters)
{
	UPDProfileSaveGame* Save = NewObject<UPDProfileSaveGame>();
	Save->OwnerId = TEXT("FormatTest");
	Save->Profile.ProfileId = FGuid::NewGuid();
	Save->Profile.ProfileRevision = 1;
	TestEqual(TEXT("현재 형식과 기본 진행 허용"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::Success);
	for (const int32 Version : {1, 2, UPDProfileSaveGame::CurrentSaveVersion + 1})
	{
		Save->SaveVersion = Version;
		TestEqual(TEXT("구형·미래 형식 자동 변환 없이 거절"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::UnsupportedVersion);
	}
	Save->SaveVersion = UPDProfileSaveGame::CurrentSaveVersion;
	Save->Profile.NPCProgress.SchemaVersion = 0;
	TestEqual(TEXT("NPC 버전 0을 필드 부재로 기본화하지 않음"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::UnsupportedVersion);
	Save->Profile.NPCProgress.SchemaVersion = FPDServiceProgressData::CurrentSchemaVersion + 1;
	TestEqual(TEXT("미지원 NPC 상위 형식 거절"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::UnsupportedVersion);
	Save->Profile.NPCProgress = FPDServiceProgressData();
	Save->Profile.NPCProgress.Money = -1;
	TestEqual(TEXT("음수 재화는 손상 데이터로 거절"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::InvalidProfile);
	Save->Profile.NPCProgress.Money = 0;
	Save->Profile.NPCProgress.AcceptedQuests = {TEXT("Quest_Test"), TEXT("Quest_Test")};
	TestEqual(TEXT("중복 의뢰 거절"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::InvalidProfile);
	Save->Profile.NPCProgress.AcceptedQuests.Pop();
	Save->Profile.NPCProgress.CompletedQuests = {TEXT("Quest_Test")};
	TestEqual(TEXT("동시 수락·완료 충돌 거절"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::InvalidProfile);
	Save->Profile.NPCProgress = FPDServiceProgressData();
	Save->Profile.NPCProgress.UnlockedRegions = {TEXT("Region_Next")};
	TestEqual(TEXT("미제공 지역 권한은 파일에서 보존"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::Success);
	FPDServiceResearchLevel Research;
	Research.ResearchId = TEXT("Research_Test");
	Research.Level = -1;
	Save->Profile.NPCProgress.ResearchLevels.Add(Research);
	TestEqual(TEXT("음수 연구 단계 거절"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::InvalidProfile);
	Save->Profile.NPCProgress = FPDServiceProgressData();
	Save->Profile.NPCProgress.AcceptedQuests.SetNum(513);
	TestEqual(TEXT("과도한 진행 전송량 거절"), UPDProfileSubsystem::ValidateProfileFile(Save, Save->OwnerId), EPDProfileResultCode::InvalidProfile);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileSlotTest, "PADO.Core.Profile.SlotIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 계정 간 파일 충돌 및 경로 입력을 거절하고, 대소문자 파일 이름을 정규화하는지 검증합니다. */
bool FPDProfileSlotTest::RunTest(const FString& Parameters)
{
	FString First, Second, Normalized;
	TestTrue(TEXT("유효한 슬롯 이름 생성"), UPDProfileSubsystem::MakeSlotName(TEXT("Steam_A"), TEXT("Slot_1"), First));
	TestTrue(TEXT("다른 계정 슬롯 생성"), UPDProfileSubsystem::MakeSlotName(TEXT("Steam_B"), TEXT("Slot_1"), Second));
	TestNotEqual(TEXT("계정마다 다른 파일"), First, Second);
	TestTrue(TEXT("대소문자 정규화"), UPDProfileSubsystem::MakeSlotName(TEXT("Steam_A"), TEXT("slot_1"), Normalized));
	TestEqual(TEXT("동일한 Windows 슬롯 이름"), First, Normalized);
	TestFalse(TEXT("경로 이탈 거절"), UPDProfileSubsystem::MakeSlotName(TEXT("Steam_A"), TEXT("../slot"), Second));
	TestFalse(TEXT("빈 계정 거절"), UPDProfileSubsystem::MakeSlotName(TEXT(""), TEXT("slot"), Second));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileSerializationTest, "PADO.Core.Profile.Serialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 플레이어 담당자의 중첩 구조체가 실제 SaveGame 직렬화에서 소실되지 않는지 검증합니다. */
bool FPDProfileSerializationTest::RunTest(const FString& Parameters)
{
	UPDProfileSaveGame* Save = NewObject<UPDProfileSaveGame>();
	Save->OwnerId = TEXT("SerializationTest");
	Save->Profile.ProfileId = FGuid::NewGuid();
	Save->Profile.ProfileRevision = 7;
	Save->Profile.bHasItemSnapshot = true;
	Save->Profile.NPCProgress.Money = 1250;
	Save->Profile.NPCProgress.Revision = 6;
	Save->Profile.NPCProgress.AcceptedQuests = {TEXT("Quest_Accepted")};
	Save->Profile.NPCProgress.CompletedQuests = {TEXT("Quest_Completed")};
	Save->Profile.NPCProgress.UnlockedItems.AddTag(TAG_ProfileProgressUnlock);
	Save->Profile.NPCProgress.UnlockedServices = {TEXT("Research")};
	Save->Profile.NPCProgress.UnlockedRegions = {TEXT("Region_Next")};
	FPDServiceResearchLevel Research;
	Research.ResearchId = TEXT("Research_MaxHealth");
	Research.Level = 3;
	Save->Profile.NPCProgress.ResearchLevels.Add(Research);
	Save->Profile.LastSelectedAbility = TEXT("Ability_TestSelection");
	Save->LastSavedAtUtc = FDateTime(2026, 10, 20, 1, 2, 3);
	FPDItemContainerEntry Entry;
	Entry.SlotIndex = 3;
	Entry.Item.InstanceId = FGuid::NewGuid();
	Entry.Item.Quantity = 4;
	Entry.Item.LoadedAmmo = 5;
	Save->Profile.Items.Inventory.Add(Entry);
	Save->Profile.Items.Equipment.Add(Entry);
	Save->Profile.Items.Stash.Add(Entry);
	Save->Profile.Items.Quickslots.SetNum(4);
	TArray<uint8> Bytes;
	TestTrue(TEXT("메모리로 직렬화"), UGameplayStatics::SaveGameToMemory(Save, Bytes));
	const UPDProfileSaveGame* Loaded = Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("저장 클래스 복원"), Loaded))
	{
		return false;
	}
	TestEqual(TEXT("프로필 식별자 유지"), Loaded->Profile.ProfileId, Save->Profile.ProfileId);
	TestEqual(TEXT("버전 유지"), Loaded->Profile.ProfileRevision, int64(7));
	TestEqual(TEXT("NPC 재화 유지"), Loaded->Profile.NPCProgress.Money, int64(1250));
	TestEqual(TEXT("NPC 개정은 프로필 개정과 독립"), Loaded->Profile.NPCProgress.Revision, int64(6));
	TestTrue(TEXT("수락 의뢰 유지"), Loaded->Profile.NPCProgress.AcceptedQuests.Contains(TEXT("Quest_Accepted")));
	TestTrue(TEXT("완료 의뢰 유지"), Loaded->Profile.NPCProgress.CompletedQuests.Contains(TEXT("Quest_Completed")));
	TestTrue(TEXT("추가 아이템 해금 유지"), Loaded->Profile.NPCProgress.UnlockedItems.HasTagExact(TAG_ProfileProgressUnlock));
	TestTrue(TEXT("서비스 해금 유지"), Loaded->Profile.NPCProgress.UnlockedServices.Contains(TEXT("Research")));
	TestTrue(TEXT("미제공 지역 해금 유지"), Loaded->Profile.NPCProgress.UnlockedRegions.Contains(TEXT("Region_Next")));
	if (TestEqual(TEXT("연구 단계 항목 유지"), Loaded->Profile.NPCProgress.ResearchLevels.Num(), 1))
	{
		TestEqual(TEXT("연구 단계 유지"), Loaded->Profile.NPCProgress.ResearchLevels[0].Level, 3);
	}
	TestEqual(TEXT("마지막 능력 선택 유지"), Loaded->Profile.LastSelectedAbility, Save->Profile.LastSelectedAbility);
	TestEqual(TEXT("성공 파일 UTC 시각 직렬화"), Loaded->LastSavedAtUtc, Save->LastSavedAtUtc);
	TestEqual(TEXT("창고 항목 유지"), Loaded->Profile.Items.Stash.Num(), 1);
	TestEqual(TEXT("장비 항목 유지"), Loaded->Profile.Items.Equipment.Num(), 1);
	TestEqual(TEXT("퀵슬롯 길이 유지"), Loaded->Profile.Items.Quickslots.Num(), 4);
	if (TestEqual(TEXT("인벤토리 항목 유지"), Loaded->Profile.Items.Inventory.Num(), 1))
	{
		TestEqual(TEXT("아이템 인스턴스 유지"), Loaded->Profile.Items.Inventory[0].Item.InstanceId, Entry.Item.InstanceId);
		TestEqual(TEXT("장전 탄 수 유지"), Loaded->Profile.Items.Inventory[0].Item.LoadedAmmo, 5);
	}
	return true;
}

namespace PDProfileTests
{
	/** 실제 비동기 저장 큐와 로드, 잘못된 버전 파일 보존을 고유 시험 슬롯에서 검증합니다. */
	class FStorageRoundTrip final : public IAutomationLatentCommand
	{
	public:
		explicit FStorageRoundTrip(FAutomationTestBase* InTest)
			: Test(InTest), WriterInstance(NewObject<UGameInstance>()), ReaderInstance(NewObject<UGameInstance>()),
			Writer(NewObject<UPDProfileSubsystem>(WriterInstance.Get())), Reader(NewObject<UPDProfileSubsystem>(ReaderInstance.Get())),
			Validator(NewObject<UPDInventoryComponent>()), SlotId(FGuid::NewGuid().ToString(EGuidFormats::Digits))
		{
			UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>(Validator.Get());
			FString Error;
			Catalog->Initialize({}, Error);
			Validator->SetCatalogOverride(Catalog);
			UPDProfileSubsystem::MakeSlotName(OwnerId, SlotId, SlotName);
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - StartedAt > 30.0)
			{
				Test->AddError(TEXT("비동기 프로필 시험 시간 초과. 진행 중 작업이 있어 시험 파일은 유지합니다."));
				return true;
			}
			FString Error;
			if (Stage == 0)
			{
				Test->TestTrue(TEXT("신규 프로필 생성"), Writer->CreateProfile(OwnerId, SlotId, Error));
				Test->TestFalse(TEXT("신규 프로필은 아이템 적용 대상이 아님"), Writer->GetProfile().bHasItemSnapshot);
				Test->TestEqual(TEXT("신규 프로필 재화 0"), Writer->GetProfile().NPCProgress.Money, int64(0));
				Test->TestTrue(TEXT("신규 프로필은 추가 지역 해금 없음"), Writer->GetProfile().NPCProgress.UnlockedRegions.IsEmpty());
				Test->TestEqual(TEXT("저장 전 성공 시각 없음"), Writer->GetLastSavedAtUtc(), FDateTime());
				Test->TestFalse(TEXT("미저장 슬롯 교체 거절"), Writer->RequestLoadProfile(OwnerId, SlotId, Error));
				Test->TestEqual(TEXT("첫 저장 요청 ID"), Writer->RequestSave(Error), int64(1));
				FPDProfileCheckpoint Checkpoint;
				Checkpoint.SessionId = FGuid::NewGuid();
				Checkpoint.ProfileId = Writer->GetProfile().ProfileId;
				Checkpoint.ResultId = FGuid::NewGuid();
				Checkpoint.Sequence = 1;
				Checkpoint.NPCProgress.Money = 500;
				Checkpoint.NPCProgress.Revision = 1;
				Checkpoint.LastSelectedAbility = TEXT("Ability_TestSelection");
				Writer->BindSession(Checkpoint.SessionId, Error);
				Test->TestTrue(TEXT("물품·개인 진행을 같은 결과로 적용"), Writer->CommitCheckpoint(Checkpoint, Validator.Get(), Error));
				Test->TestTrue(TEXT("중복 확정은 다시 변경하지 않음"), Writer->CommitCheckpoint(Checkpoint, Validator.Get(), Error));
				Test->TestEqual(TEXT("변경 버전 증가"), Writer->GetProfile().ProfileRevision, int64(2));
				Test->TestEqual(TEXT("두 번째 요청 큐 접수"), Writer->RequestSave(Error), int64(2));
				Checkpoint.ResultId = FGuid::NewGuid();
				Checkpoint.Sequence = 2;
				Checkpoint.NPCProgress.Money = 750;
				Checkpoint.NPCProgress.Revision = 2;
				Test->TestTrue(TEXT("미저장 최신 진행 반영"), Writer->CommitCheckpoint(Checkpoint, Validator.Get(), Error));
				Stage = 1;
				return false;
			}
			if (Writer->IsBusy() || Reader->IsBusy())
			{
				return false;
			}
			if (Stage == 1)
			{
				Test->TestTrue(TEXT("이전 저장 완료는 최신 변경을 저장 완료로 만들지 않음"), Writer->IsDirty());
				Test->TestTrue(TEXT("슬롯 비동기 로드"), Reader->RequestLoadProfile(OwnerId, SlotId, Error));
				Stage = 2;
				return false;
			}
			if (Stage == 2)
			{
				Test->TestTrue(TEXT("로드 완료"), Reader->HasProfile());
				Test->TestEqual(TEXT("큐 마지막 저장 사본은 버전 2"), Reader->GetProfile().ProfileRevision, int64(2));
				Test->TestTrue(TEXT("확정 스냅샷 표시 복원"), Reader->GetProfile().bHasItemSnapshot);
				Test->TestEqual(TEXT("저장 사본의 NPC 진행 복원"), Reader->GetProfile().NPCProgress.Money, int64(500));
				Test->TestEqual(TEXT("이전 저장은 최신 NPC 진행을 덮지 않음"), Writer->GetProfile().NPCProgress.Money, int64(750));
				Test->TestEqual(TEXT("능력 선택 파일 복원"), Reader->GetProfile().LastSelectedAbility, FName(TEXT("Ability_TestSelection")));
				Test->TestTrue(TEXT("실제 저장 성공 시각 존재"), Reader->GetLastSavedAtUtc() > FDateTime());
				Test->TestEqual(TEXT("마지막 저장 성공 캐시와 파일 시각 일치"), Reader->GetLastSavedAtUtc(), Writer->GetLastSavedAtUtc());
				Test->TestFalse(TEXT("기존 슬롯 생성으로 덮어쓰기 거절"), Reader->CreateProfile(OwnerId, SlotId, Error));
				FPDPersonalItemSnapshot Invalid;
				Invalid.Version = -1;
				Test->TestFalse(TEXT("스냅샷 버전 오류 거절"), Reader->CommitConfirmedItems(Invalid, Validator.Get(), Error));
				UPDProfileSaveGame* Unsupported = NewObject<UPDProfileSaveGame>();
				Unsupported->SaveVersion = -1;
				Unsupported->OwnerId = OwnerId;
				Unsupported->Profile = Reader->GetProfile();
				Test->TestTrue(TEXT("시험용 미지원 버전 파일 생성"), UGameplayStatics::SaveGameToSlot(Unsupported, SlotName, 0));
				Test->TestTrue(TEXT("미지원 파일 로드 접수"), Reader->RequestLoadProfile(OwnerId, SlotId, Error));
				Stage = 3;
				return false;
			}
			Test->TestEqual(TEXT("로드 실패 후 기존 캐시 유지"), Reader->GetProfile().ProfileRevision, int64(2));
			const UPDProfileSaveGame* Preserved = Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
			if (Test->TestNotNull(TEXT("파일 자동 삭제 또는 덮어쓰기 없음"), Preserved))
			{
				Test->TestEqual(TEXT("문제 파일 그대로 유지"), Preserved->SaveVersion, -1);
			}
			/** 이번 시험에서 생성한 고유 슬롯만 정리합니다. 사용자 슬롯은 대상으로 삼지 않습니다. */
			Test->TestTrue(TEXT("고유 시험 파일 정리"), UGameplayStatics::DeleteGameInSlot(SlotName, 0));
			return true;
		}

	private:
		FAutomationTestBase* Test;
		/** 엔진의 ClassWithin 계약과 실제 런타임의 GameInstance 소유 관계를 지킵니다. */
		TStrongObjectPtr<UGameInstance> WriterInstance;
		TStrongObjectPtr<UGameInstance> ReaderInstance;
		TStrongObjectPtr<UPDProfileSubsystem> Writer;
		TStrongObjectPtr<UPDProfileSubsystem> Reader;
		TStrongObjectPtr<UPDInventoryComponent> Validator;
		FString OwnerId = TEXT("PADO_Automation_Profile");
		FString SlotId;
		FString SlotName;
		int32 Stage = 0;
		double StartedAt = FPlatformTime::Seconds();
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileStorageTest, "PADO.Core.Profile.AsyncStorage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDProfileStorageTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDProfileTests::FStorageRoundTrip(this));
	return true;
}

#endif
