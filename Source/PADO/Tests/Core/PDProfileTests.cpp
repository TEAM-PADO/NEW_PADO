#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Profile/PDProfileSaveGame.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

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
				Test->TestFalse(TEXT("미저장 슬롯 교체 거절"), Writer->RequestLoadProfile(OwnerId, SlotId, Error));
				Test->TestEqual(TEXT("첫 저장 요청 ID"), Writer->RequestSave(Error), int64(1));
				Test->TestTrue(TEXT("기존 API로 빈 확정 스냅샷 검증"), Writer->CommitConfirmedItems(FPDPersonalItemSnapshot(), Validator.Get(), Error));
				Test->TestEqual(TEXT("변경 버전 증가"), Writer->GetProfile().ProfileRevision, int64(2));
				Test->TestEqual(TEXT("두 번째 요청 큐 접수"), Writer->RequestSave(Error), int64(2));
				Test->TestTrue(TEXT("미저장 최신 변경 반영"), Writer->CommitConfirmedItems(FPDPersonalItemSnapshot(), Validator.Get(), Error));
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
