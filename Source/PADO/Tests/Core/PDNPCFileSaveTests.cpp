#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

namespace PDNPCFileSaveTests
{
	/** 실제 GUID 시험 파일만 쓰며 Controller 없이 연속 저장·취소·메뉴 이후 재시도를 확인합니다. */
	class FRoundTrip final : public IAutomationLatentCommand
	{
	public:
		explicit FRoundTrip(FAutomationTestBase* InTest)
			: Test(InTest), Instance(NewObject<UGameInstance>()), ReaderInstance(NewObject<UGameInstance>()),
			Writer(NewObject<UPDProfileSubsystem>(Instance.Get())), Reader(NewObject<UPDProfileSubsystem>(ReaderInstance.Get())),
			Validator(NewObject<UPDInventoryComponent>())
		{
			UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>(Validator.Get());
			FString Error;
			Catalog->Initialize({}, Error);
			Validator->SetCatalogOverride(Catalog);
			UPDProfileSubsystem::MakeSlotName(Owner, Slot, File);
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - Started > 40.0)
			{
				Test->AddError(TEXT("NPC 파일 상태 시험 시간 초과. 진행 중 시험 파일은 유지합니다."));
				Writer->Deinitialize();
				return true;
			}
			FString Error;
			if (Stage == 0)
			{
				if (!Test->TestTrue(TEXT("고유 프로필 생성"), Writer->CreateProfile(Owner, Slot, Error))) { return true; }
				Checkpoint.SessionId = FGuid::NewGuid();
				Checkpoint.ProfileId = Writer->GetProfile().ProfileId;
				Writer->BindSession(Checkpoint.SessionId, Error);
				AddReceipt(1);
				Test->TestTrue(TEXT("파일 이전 코어 접수"), Writer->SynchronizeNPCReceipts(Checkpoint.SessionId, Checkpoint.NPCReceipts));
				Test->TestTrue(TEXT("접수는 NotScheduled"), States()[0].State == EPDServiceFileSaveState::NotScheduled);
				/** 진행을 포함하지 않은 앞선 쓰기의 성공이 뒤 거래를 저장 완료로 표시하면 안 됩니다. */
				FirstSave = Writer->RequestSave(Error);
				ApplyCheckpoint(1, Error);
				AddReceipt(2);
				ApplyCheckpoint(2, Error);
				Stage = 1;
				return false;
			}
			if (Stage == 1)
			{
				if (Writer->IsBusy()) { return false; }
				Test->TestTrue(TEXT("옛 파일 성공은 뒤 NPC 결과를 Saved로 표시하지 않음"), States()[0].State == EPDServiceFileSaveState::NotScheduled);
				FirstSave = Writer->RequestSave(Error);
				Test->TestTrue(TEXT("합쳐 저장한 두 결과 Pending"), States()[0].SaveRequestId == FirstSave && States()[1].SaveRequestId == FirstSave);
				AddReceipt(3);
				ApplyCheckpoint(3, Error);
				Test->TestTrue(TEXT("앞선 파일이 새 거래를 포함하지 않음"), States()[2].State == EPDServiceFileSaveState::NotScheduled);
				LastSave = Writer->RequestSave(Error);
				Test->TestTrue(TEXT("뒤 사본은 세 결과를 포함"), States()[0].SaveRequestId == LastSave && States()[2].SaveRequestId == LastSave);
				Stage = 2;
				return false;
			}
			if (Stage == 2)
			{
				if (Writer->IsBusy()) { return false; }
				for (const auto& State : States())
				{
					Test->TestTrue(TEXT("포함된 최신 파일만 Saved"), State.State == EPDServiceFileSaveState::Saved && State.SaveRequestId == LastSave);
				}
				AddReceipt(4);
				ApplyCheckpoint(4, Error);
				Writer->SetDebugSaveFailures(1);
				FirstSave = Writer->RequestSave(Error, true);
				AddReceipt(5);
				ApplyCheckpoint(5, Error);
				LastSave = Writer->RequestSave(Error, true);
				Writer->ReleaseSessionBinding();
				Stage = 3;
				return false;
			}
			if (Stage == 3)
			{
				if (!Writer->IsSaveRetryPending()) { return false; }
				Test->TestTrue(TEXT("실패로 취소된 뒤 시도의 결과는 Failed"), States()[3].State == EPDServiceFileSaveState::Failed
					&& States()[4].State == EPDServiceFileSaveState::Failed && States()[4].SaveRequestId == LastSave);
				Test->TestTrue(TEXT("이미 저장된 옛 거래는 뒤 파일 실패로 되돌리지 않음"), States()[0].State == EPDServiceFileSaveState::Saved);
				Stage = 4;
				return false;
			}
			if (Stage == 4)
			{
				if (Writer->IsBusy()) { return false; }
				Test->TestTrue(TEXT("메뉴·Controller 없는 상태에서도 재시도 Saved"), States()[4].State == EPDServiceFileSaveState::Saved
					&& States()[4].SaveRequestId > LastSave && States()[3].SaveRequestId == States()[4].SaveRequestId);
				Test->TestEqual(TEXT("파일 재시도로 NPC 진행 재실행 없음"), Writer->GetProfile().NPCProgress.Revision, int64(5));
				/** 같은 결과를 새 복원 세대에 연결해도 저장 상태와 파일 시도 번호를 보존합니다. */
				Writer->BindSession(Checkpoint.SessionId, Error);
				for (auto& Receipt : Checkpoint.NPCReceipts) { Receipt.Context.RestoreGenerationId = FGuid::NewGuid(); }
				Test->TestTrue(TEXT("새 수신 문맥에 추적 상태 연결"), Writer->SynchronizeNPCReceipts(Checkpoint.SessionId, Checkpoint.NPCReceipts));
				Test->TestTrue(TEXT("새 세대에서도 Saved 유지"), States()[4].State == EPDServiceFileSaveState::Saved
					&& States()[4].Receipt.Context == Checkpoint.NPCReceipts[4].Context);
				Writer->ReleaseSessionBinding();
				Reader->RequestLoadProfile(Owner, Slot, Error);
				Stage = 5;
				return false;
			}
			if (Reader->IsBusy()) { return false; }
			Test->TestTrue(TEXT("실제 재시도 파일 로드"), Reader->HasProfile());
			Test->TestEqual(TEXT("파일의 최신 NPC 진행"), Reader->GetProfile().NPCProgress.Revision, int64(5));
			Test->TestTrue(TEXT("실행 중 추적 이력은 파일에 넣지 않음"), Reader->GetNPCFileSaveStates().IsEmpty());
			Test->TestTrue(TEXT("이번 고유 시험 파일만 정리"), UGameplayStatics::DeleteGameInSlot(File, 0));
			Writer->Deinitialize();
			return true;
		}

	private:
		TArray<FPDServiceSaveNotification> States() const { return Writer->GetNPCFileSaveStates(); }
		void AddReceipt(const int64 Revision)
		{
			FPDServiceCheckpointReceipt Receipt;
			Receipt.Context.SessionId = Checkpoint.SessionId;
			Receipt.Context.ProfileId = Checkpoint.ProfileId;
			Receipt.Context.RestoreGenerationId = Generation;
			Receipt.Context.RequestContextId = RequestContext;
			Receipt.ResultId = FGuid::NewGuid();
			Receipt.NpcRequestId = Revision;
			Receipt.NpcRevision = Revision;
			Checkpoint.NPCReceipts.Add(Receipt);
		}
		void ApplyCheckpoint(const int64 Revision, FString& Error)
		{
			Checkpoint.ResultId = FGuid::NewGuid();
			Checkpoint.Sequence = Revision * 2;
			Checkpoint.NPCProgress.Revision = Revision;
			Checkpoint.NPCProgress.Money = Revision * 100;
			Test->TestTrue(TEXT("물품·NPC 동일 체크포인트"), Writer->CommitCheckpoint(Checkpoint, Validator.Get(), Error));
		}
		FAutomationTestBase* Test;
		TStrongObjectPtr<UGameInstance> Instance, ReaderInstance;
		TStrongObjectPtr<UPDProfileSubsystem> Writer, Reader;
		TStrongObjectPtr<UPDInventoryComponent> Validator;
		FPDProfileCheckpoint Checkpoint;
		FGuid Generation = FGuid::NewGuid(), RequestContext = FGuid::NewGuid();
		FString Owner = TEXT("AutomationNPCFileSave"), Slot = FGuid::NewGuid().ToString(EGuidFormats::Digits), File;
		double Started = FPlatformTime::Seconds();
		int32 Stage = 0;
		int64 FirstSave = 0, LastSave = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCFileSaveTest, "PADO.Core.ProfileSync.NPCFileSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 저장 시점은 유지하면서 접수별 파일 포함 범위·합쳐 저장·실패·맵 독립 재시도를 검증합니다. */
bool FPDNPCFileSaveTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDNPCFileSaveTests::FRoundTrip(this));
	return true;
}

#endif
