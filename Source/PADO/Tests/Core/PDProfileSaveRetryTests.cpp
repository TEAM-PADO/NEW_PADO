#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/StrongObjectPtr.h"

namespace PDProfileSaveRetryTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ProtectedMaterial, "Test.Profile.SaveRetry.SafePocket");
	/** 월드·Controller 없이 실제 파일 저장과 Core Ticker의 재시도 수명을 검증합니다. */
	class FRetryRoundTrip final : public IAutomationLatentCommand
	{
	public:
		explicit FRetryRoundTrip(FAutomationTestBase* InTest)
			: Test(InTest), Instance(NewObject<UGameInstance>()), ReaderInstance(NewObject<UGameInstance>()),
			Writer(NewObject<UPDProfileSubsystem>(Instance.Get())), Reader(NewObject<UPDProfileSubsystem>(ReaderInstance.Get())),
			Validator(NewObject<UPDInventoryComponent>()), SlotId(FGuid::NewGuid().ToString(EGuidFormats::Digits))
		{
			UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>(Validator.Get());
			FString Error;
			UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(Catalog);
			Definition->ItemId = ProtectedMaterial;
			Definition->MaxStackSize = 20;
			Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
			Catalog->Initialize({Definition}, Error);
			Validator->SetCatalogOverride(Catalog);
			UPDProfileSubsystem::MakeSlotName(OwnerId, SlotId, SlotName);
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - StartedAt > 60.0)
			{
				Writer->Deinitialize();
				Test->AddError(TEXT("저장 재시도 시험 시간 초과. 진행 작업의 시험 파일은 유지합니다."));
				return true;
			}
			FString Error;
			if (Stage == 0)
			{
				Test->TestTrue(TEXT("고유 시험 프로필 생성"), Writer->CreateProfile(OwnerId, SlotId, Error));
				SessionId = FGuid::NewGuid();
				Test->TestTrue(TEXT("세션 바인딩"), Writer->BindSession(SessionId, Error));
				Writer->SetDebugSaveFailures(1);
				Test->TestTrue(TEXT("앞선 일반 저장 접수"), Writer->RequestSave(Error) > 0);
				ApplyProgress(1, 100, Error);
				Test->TestTrue(TEXT("최종 종료 저장을 큐에 추가"), Writer->RequestSave(Error, true) > 0);
				Stage = 1;
				return false;
			}
			if (Stage == 1)
			{
				if (!Writer->IsSaveRetryPending())
				{
					return false;
				}
				Test->TestTrue(TEXT("실패 뒤에도 최신 캐시 유지"), Writer->IsDirty());
				Test->TestTrue(TEXT("실패가 안전주머니 확정 사본을 지우지 않음"),
					Writer->GetProfile().Items.SafePocket.Num() == 1 && Writer->GetProfile().Items.SafePocket[0].Item == ProtectedItem);
				Test->TestTrue(TEXT("대기 중 UI Busy 유지"), Writer->IsBusy());
				Test->TestEqual(TEXT("최초 실패는 재시도 횟수에 포함하지 않음"), Writer->GetSaveRetryAttempt(), 0);
				Test->TestEqual(TEXT("실패·취소 시 저장 성공 시각 없음"), Writer->GetLastSavedAtUtc(), FDateTime());
				ApplyProgress(2, 200, Error);
				/** 개인 거점 복귀처럼 세션 바인딩을 해제해도 예약은 유지돼야 합니다. */
				Writer->ReleaseSessionBinding();
				Test->TestEqual(TEXT("재시도 대기 중 최신 Revision 변경"), Writer->GetProfile().ProfileRevision, int64(3));
				Stage = 2;
				return false;
			}
			if (Writer->IsBusy() || Reader->IsBusy())
			{
				if (Stage != 4 && Stage != 8)
				{
					return false;
				}
			}
			if (Stage == 2)
			{
				Test->TestFalse(TEXT("자동 재시도 성공 후 Dirty 해제"), Writer->IsDirty());
				Test->TestTrue(TEXT("실제 파일 비동기 로드"), Reader->RequestLoadProfile(OwnerId, SlotId, Error));
				Stage = 3;
				return false;
			}
			if (Stage == 3)
			{
				Test->TestTrue(TEXT("재시도로 생성된 파일 존재"), Reader->HasProfile());
				Test->TestEqual(TEXT("취소된 옛 큐 대신 최신 캐시 저장"), Reader->GetProfile().ProfileRevision, int64(3));
				Test->TestEqual(TEXT("최신 NPC 진행이 재시도 파일에 유지"), Reader->GetProfile().NPCProgress.Money, int64(200));
				Test->TestEqual(TEXT("재시도는 NPC 변경을 재실행하지 않음"), Reader->GetProfile().NPCProgress.Revision, int64(2));
				Test->TestTrue(TEXT("이탈 후 자동 재시도가 최신 안전주머니 ID·수량을 파일에 저장"),
					Reader->GetProfile().Items.SafePocket.Num() == 1 && Reader->GetProfile().Items.SafePocket[0].Item == ProtectedItem);
				Test->TestEqual(TEXT("옛 저장 사본 대신 최신 수량 유지"), ProtectedItem.Quantity, 7);
				LastSuccessfulTime = Writer->GetLastSavedAtUtc();
				Test->TestTrue(TEXT("재시도 성공은 실제 성공 시각 기록"), LastSuccessfulTime > FDateTime());
				Writer->CommitConfirmedItems(FPDPersonalItemSnapshot(), Validator.Get(), Error);
				Writer->SetDebugSaveFailures(1);
				Writer->RequestSave(Error, true);
				Stage = 4;
				return false;
			}
			if (Stage == 4)
			{
				if (!Writer->IsSaveRetryPending())
				{
					return false;
				}
				Test->TestEqual(TEXT("새 저장 실패는 직전 성공 시각 유지"), Writer->GetLastSavedAtUtc(), LastSuccessfulTime);
				Test->TestTrue(TEXT("대기 중 수동 저장 접수"), Writer->RequestSave(Error, true) > 0);
				Test->TestFalse(TEXT("수동 저장이 자동 예약을 대체하여 중복 방지"), Writer->IsSaveRetryPending());
				Stage = 5;
				return false;
			}
			if (Stage == 5)
			{
				Test->TestFalse(TEXT("수동 저장 성공"), Writer->IsDirty());
				Writer->CommitConfirmedItems(FPDPersonalItemSnapshot(), Validator.Get(), Error);
				Writer->SetDebugSaveFailures(4);
				Writer->RequestSave(Error, true);
				Stage = 6;
				return false;
			}
			if (Stage == 6)
			{
				Test->TestTrue(TEXT("재시도 한도 후 미저장 캐시 유지"), Writer->IsDirty());
				Test->TestEqual(TEXT("자동 재시도는 최대 3회"), Writer->GetSaveRetryAttempt(), 3);
				Test->TestFalse(TEXT("한도 이후 추가 예약 없음"), Writer->IsSaveRetryPending());
				Test->TestTrue(TEXT("한도 이후 명시적 수동 재시도 허용"), Writer->RequestSave(Error, true) > 0);
				Stage = 7;
				return false;
			}
			if (Stage == 7)
			{
				Test->TestFalse(TEXT("한도 후 수동 재시도 성공"), Writer->IsDirty());
				Writer->CommitConfirmedItems(FPDPersonalItemSnapshot(), Validator.Get(), Error);
				Writer->SetDebugSaveFailures(1);
				Writer->RequestSave(Error, true);
				Stage = 8;
				return false;
			}
			if (!Writer->IsSaveRetryPending())
			{
				return false;
			}
			Writer->Deinitialize();
			Test->TestFalse(TEXT("서브시스템 종료 시 예약 해제"), Writer->IsSaveRetryPending());
			Test->TestEqual(TEXT("종료된 서브시스템에서 저장 재시작 불가"), Writer->RequestSave(Error, true), int64(0));
			/** 이번 시험의 GUID 슬롯만 제거하며 사용자의 저장 파일은 대상으로 삼지 않습니다. */
			Test->TestTrue(TEXT("고유 시험 파일 정리"), UGameplayStatics::DeleteGameInSlot(SlotName, 0));
			return true;
		}

	private:
		/** 거래 재실행 없이 테스트용 서버 확정 사본만 기존 체크포인트 API에 전달합니다. */
		void ApplyProgress(int64 Sequence, int64 Money, FString& Error)
		{
			FPDProfileCheckpoint Checkpoint;
			Checkpoint.SessionId = SessionId;
			Checkpoint.ProfileId = Writer->GetProfile().ProfileId;
			Checkpoint.ResultId = FGuid::NewGuid();
			Checkpoint.Sequence = Sequence;
			FPDItemContainerEntry& Protected = Checkpoint.Items.SafePocket.AddDefaulted_GetRef();
			Protected.SlotIndex = 0;
			Protected.Item = FPDItemInstance::MakeNew(ProtectedMaterial, Sequence == 1 ? 3 : 7);
			ProtectedItem = Protected.Item;
			Checkpoint.NPCProgress.Money = Money;
			Checkpoint.NPCProgress.Revision = Sequence;
			Test->TestTrue(TEXT("재시도 중 최신 진행 확정"), Writer->CommitCheckpoint(Checkpoint, Validator.Get(), Error));
		}
		FGuid SessionId;
		FPDItemInstance ProtectedItem;
		FDateTime LastSuccessfulTime;
		FAutomationTestBase* Test;
		TStrongObjectPtr<UGameInstance> Instance;
		TStrongObjectPtr<UGameInstance> ReaderInstance;
		TStrongObjectPtr<UPDProfileSubsystem> Writer;
		TStrongObjectPtr<UPDProfileSubsystem> Reader;
		TStrongObjectPtr<UPDInventoryComponent> Validator;
		FString OwnerId = TEXT("PADO_Automation_SaveRetry");
		FString SlotId;
		FString SlotName;
		int32 Stage = 0;
		double StartedAt = FPlatformTime::Seconds();
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileSaveRetryTest, "PADO.Core.Profile.SaveRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 파일 실패·최신 상태 재시도·수동 중복 방지·횟수 제한·종료 정리를 검증합니다. */
bool FPDProfileSaveRetryTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDProfileSaveRetryTests::FRetryRoundTrip(this));
	return true;
}

#endif
