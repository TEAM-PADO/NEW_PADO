#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Misc/AutomationTest.h"
#include "Character/PDPlayerController.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Profile/PDProfileSaveGame.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "OnlineSubsystem.h"
#include "NPC/Service/PDServiceComponent.h"

namespace PDStationAdmissionTests
{
	/** 원본 바이트를 복사한 GUID 슬롯으로 실제 입장·저장·재입장·레이드 왕복을 검증합니다. */
	class FRun final : public IAutomationLatentCommand
	{
	public:
		FRun(FAutomationTestBase* InTest, FString InOwner, FString InSlot, const FPDProfileData& InExpected)
			: Test(InTest), Owner(MoveTemp(InOwner)), Slot(MoveTemp(InSlot)), Expected(InExpected) {}

		bool Update() override
		{
			if (FPlatformTime::Seconds() - Started > 180.) { return Fail(TEXT("확장 슬롯 왕복 시험 시간 초과")); }
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::Game && Context.World()) { World = Context.World(); }
			}
			UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
			UPDProfileSubsystem* Profile = Instance ? Instance->GetSubsystem<UPDProfileSubsystem>() : nullptr;
			UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
			APDPlayerController* PC = World ? Cast<APDPlayerController>(World->GetFirstPlayerController()) : nullptr;
			if (!Profile || !Flow || !World->GetFirstPlayerController()) { return false; }
			FString Error;
			if (Step == 0)
			{
				if (!Flow->IsInMainMenu() || !Profile->RequestLoadProfile(Owner, Slot, Error)) { return Fail(Error); }
				Next(TEXT("복사된 원본 프로필을 비동기 로드"));
			}
			else if ((Step == 1 || Step == 5) && !Profile->IsBusy())
			{
				if (!CheckFile(Profile)) { return true; }
				FPDSessionSettings Settings;
				Settings.RoomName = TEXT("StationAdmissionAudit");
				Settings.bIsLANMatch = true;
				Settings.bUseLobbiesIfAvailable = false;
				Flow->RequestCreateStationSession(Settings, FString());
				Next(TEXT("기존 프로필로 정거장 생성·입장 요청"));
			}
			else if ((Step == 2 || Step == 6 || Step == 9) && PC && PC->GetPawn() && PC->IsSessionProfileReady()
				&& World->GetGameState<APDStationGameState>() && !Profile->IsBusy()
				&& World->GetGameState<APDStationGameState>()->GetStationSnapshot().Phase == EPDStationPhase::StationOpen)
			{
				if (!CheckRuntime(PC)) { return true; }
				if (Step == 2)
				{
					if (!PC->TrySaveProfileCheckpoint(Error)) { return Fail(Error); }
					Next(TEXT("첫 입장 물품·연구 확인 후 기존 저장 요청"));
				}
				else if (Step == 6)
				{
					APDStationGameMode* Mode = World->GetAuthGameMode<APDStationGameMode>();
					if (!Mode || !Mode->TrySetPlayerReady(PC, true, Error)
						|| !Mode->TryApproveRaidStart(PC, Error)) { return Fail(Error); }
					Next(TEXT("저장·재입장 보존 확인 후 레이드 출격"));
				}
				else
				{
					Flow->RequestLeaveStation();
					Next(TEXT("레이드 귀환 후 물품·연구 확인 및 세션 종료"));
				}
			}
			else if (Step == 3 && !Profile->IsBusy() && !Profile->IsDirty())
			{
				Flow->RequestLeaveStation();
				Next(TEXT("저장 완료 후 첫 세션 종료"));
			}
			else if ((Step == 4 || Step == 10) && Flow->IsInMainMenu() && !Profile->IsBusy() && !Profile->IsDirty())
			{
				if (!Profile->RequestLoadProfile(Owner, Slot, Error)) { return Fail(Error); }
				Next(TEXT("실제 저장 파일 재로드"));
			}
			else if (Step == 7 && PC && PC->IsSessionProfileReady() && World->GetGameState<APDRaidGameState>()
				&& World->GetGameState<APDRaidGameState>()->HasMatchStarted())
			{
				if (!CheckRuntime(PC)) { return true; }
				ExtractionEnd = World->GetGameState()->GetServerWorldTimeSeconds() + 5.;
				if (!World->GetAuthGameMode<APDRaidGameMode>()->NotifyExtractionEntered(PC->PlayerState,
					TEXT("AdmissionAudit"), 5.f, ExtractionEnd)) { return Fail(TEXT("탈출 시작 거절")); }
				Next(TEXT("실제 레이드 시작·복원 확인 및 서버 탈출 시작"));
			}
			else if (Step == 8 && PC && World->GetGameState<APDRaidGameState>()
				&& World->GetGameState()->GetServerWorldTimeSeconds() >= ExtractionEnd)
			{
				if (!World->GetAuthGameMode<APDRaidGameMode>()->NotifyExtractionStayCompleted(PC->PlayerState,
					TEXT("AdmissionAudit"))) { return Fail(TEXT("탈출 완료 거절")); }
				Next(TEXT("탈출 확정 후 기존 정거장 귀환 대기"));
			}
			else if (Step == 11 && !Profile->IsBusy())
			{
				if (!CheckFile(Profile)) { return true; }
				Test->TestFalse(TEXT("최종 파일에 미완료 출격 없음"), Profile->GetProfile().ActiveRaidId.IsValid());
				Test->AddInfo(TEXT("원본 프로필의 입장·파일 저장·재입장·레이드 왕복 검증 완료. 별도 슬롯: ") + Slot);
				return true;
			}
			return false;
		}

	private:
		bool CheckFile(const UPDProfileSubsystem* Profile)
		{
			if (!Profile->HasProfile()) { Fail(TEXT("시험 프로필 파일 로드 실패")); return false; }
			const FPDProfileData Data = Profile->GetProfile();
			return Test->TestEqual(TEXT("원본 ProfileId 유지"), Data.ProfileId, Expected.ProfileId)
				&& Test->TestTrue(TEXT("파일의 전체 물품·개체·수량·탄종·잔탄 보존"),
					FPDPersonalItemSnapshot::StaticStruct()->CompareScriptStruct(&Data.Items, &Expected.Items, 0))
				&& Test->TestTrue(TEXT("파일의 전체 NPC 진행·연구·Revision 보존"),
					FPDServiceProgressData::StaticStruct()->CompareScriptStruct(&Data.NPCProgress, &Expected.NPCProgress, 0));
		}
		bool CheckRuntime(APDPlayerController* PC)
		{
			UPDInventoryComponent* Inventory = PC->GetInventoryCommandComponent()->GetTargetInventory();
			UPDServiceComponent* Services = PC->FindComponentByClass<UPDServiceComponent>();
			if (!Inventory || !Services) { Fail(TEXT("인벤토리·NPC 서비스 누락")); return false; }
			const FPDPersonalItemSnapshot Items = Inventory->MakeSnapshot();
			FPDServiceProgressData Progress;
			if (!Services->TryMakeProgressSnapshot(Progress)) { Fail(TEXT("NPC 진행 복원 미완료")); return false; }
			return Test->TestEqual(TEXT("연구 1단계의 기본 10칸 복원"), Inventory->GetBaseSlotCapacity(), 10)
				&& Test->TestTrue(TEXT("런타임 전체 물품·개체·수량·탄종·잔탄 보존"),
					FPDPersonalItemSnapshot::StaticStruct()->CompareScriptStruct(&Items, &Expected.Items, 0))
				&& Test->TestTrue(TEXT("런타임 전체 NPC 진행·연구·Revision 보존"),
					FPDServiceProgressData::StaticStruct()->CompareScriptStruct(&Progress, &Expected.NPCProgress, 0));
		}
		bool Fail(const FString& Error) { Test->AddError(FString::Printf(TEXT("AdmissionAudit step %d: %s"), Step, *Error)); return true; }
		void Next(const TCHAR* Message) { Test->AddInfo(Message); UE_LOG(LogTemp, Display, TEXT("AdmissionAudit: %s"), Message); ++Step; }
		FAutomationTestBase* Test;
		FString Owner, Slot;
		FPDProfileData Expected;
		int32 Step = 0;
		double Started = FPlatformTime::Seconds(), ExtractionEnd = 0.;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationAdmissionRoundTripTest, "PADO.CampFlow.StationAdmissionRoundTrip",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

/** 명시한 세이브를 읽기만 하며 원본과 다른 GUID 파일만 기존 저장 API의 대상으로 사용합니다. */
bool FPDStationAdmissionRoundTripTest::RunTest(const FString& Parameters)
{
	FString Source;
	TArray<uint8> Bytes;
	if (!FParse::Value(FCommandLine::Get(), TEXT("StationAdmissionProfile="), Source) || !FFileHelper::LoadFileToArray(Bytes, *Source))
	{
		AddError(TEXT("읽기 전용 원본 경로 -StationAdmissionProfile=... 이 필요합니다."));
		return false;
	}
	const UPDProfileSaveGame* Saved = Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("첨부 세이브 형식 로드"), Saved)) { return false; }
	if (!TestTrue(TEXT("완료된 현재 버전 프로필만 시험"), Saved->SaveVersion == UPDProfileSaveGame::CurrentSaveVersion
		&& !Saved->Profile.ActiveRaidId.IsValid())) { return false; }
	if (!IOnlineSubsystem::Get() || IOnlineSubsystem::Get()->GetSubsystemName() != FName(TEXT("NULL")))
	{
		AddError(TEXT("실제 계정·Steam 세션을 사용하지 않도록 NULL OSS로 실행해야 합니다."));
		return false;
	}
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType != EWorldType::Game || !Context.World() || !Context.World()->GetGameInstance()) { continue; }
		UPDProfileSubsystem* Profile = Context.World()->GetGameInstance()->GetSubsystem<UPDProfileSubsystem>();
		if (!Profile) { continue; }
		const FString Slot = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FString SlotName;
		if (!UPDProfileSubsystem::MakeSlotName(Saved->OwnerId, Slot, SlotName)
			|| UGameplayStatics::DoesSaveGameExist(SlotName, 0) || !UGameplayStatics::SaveDataToSlot(Bytes, SlotName, 0))
		{
			AddError(TEXT("원본과 분리된 시험 슬롯 복사 실패"));
			return false;
		}
		/** 로드된 파일의 소유자는 바꾸지 않고 자동화의 계정 조회만 같은 값으로 제한합니다. */
		Profile->AutomationOwnerId = Saved->OwnerId;
		ADD_LATENT_AUTOMATION_COMMAND(PDStationAdmissionTests::FRun(this, Saved->OwnerId, Slot, Saved->Profile));
		return true;
	}
	AddError(TEXT("메인 메뉴의 독립 게임 월드에서 실행해야 합니다."));
	return false;
}

#endif
