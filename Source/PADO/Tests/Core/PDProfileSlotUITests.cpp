#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDProfileSaveGame.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Tests/Core/PDProfileSlotTestReceiver.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileAccountRulesTest, "PADO.Core.ProfileUI.AccountAndSlots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실제 로그인 계정·파일에 접근하지 않고 계정 공급자와 기존 슬롯 이름 호환을 확인합니다. */
bool FPDProfileAccountRulesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("첫 UI 슬롯은 기존 slot1"), UPDProfileSubsystem::GetProfileSlotId(0), FString(TEXT("slot1")));
	TestEqual(TEXT("마지막 UI 슬롯은 기존 slot3"), UPDProfileSubsystem::GetProfileSlotId(2), FString(TEXT("slot3")));
	TestTrue(TEXT("네 번째 UI 슬롯 생성 불가"), UPDProfileSubsystem::GetProfileSlotId(3).IsEmpty());
	TestTrue(TEXT("음수 슬롯 거절"), UPDProfileSubsystem::GetProfileSlotId(-1).IsEmpty());
	FString Owner;
	TestEqual(TEXT("Steam 로그인 없으면 Local로 바꾸지 않음"), UPDProfileSubsystem::ResolveAccountRules(
		FName(TEXT("STEAM")), false, FString(), 0, Owner), EPDProfileResultCode::NotLoggedIn);
	TestTrue(TEXT("실패한 계정 조회는 이전 ID 제거"), Owner.IsEmpty());
	TestEqual(TEXT("Steam 문자열은 기존 규칙 유지"), UPDProfileSubsystem::ResolveAccountRules(
		FName(TEXT("STEAM")), true, TEXT("TestSteamIdentity"), 0, Owner), EPDProfileResultCode::Success);
	TestEqual(TEXT("기존 UI와 동일한 Owner 문자열"), Owner, FString(TEXT("TestSteamIdentity")));
	TestEqual(TEXT("Null 개발 환경 지원"), UPDProfileSubsystem::ResolveAccountRules(
		FName(TEXT("NULL")), false, FString(), 2, Owner), EPDProfileResultCode::Success);
	TestEqual(TEXT("추가 PIE 창의 기존 파일 구분"), Owner, FString(TEXT("Local_2")));
	TestEqual(TEXT("알 수 없는 공급자 거절"), UPDProfileSubsystem::ResolveAccountRules(
		NAME_None, false, FString(), 0, Owner), EPDProfileResultCode::AccountUnavailable);
	return true;
}

/** 고유 계정의 세 슬롯만 생성·삭제합니다. 실제 사용자 계정과 기존 파일은 대상으로 삼지 않습니다. */
class FPDProfileSlotRoundTrip final : public IAutomationLatentCommand
{
public:
	explicit FPDProfileSlotRoundTrip(FAutomationTestBase* InTest)
		: Test(InTest), Instance(NewObject<UGameInstance>()), Profile(NewObject<UPDProfileSubsystem>(Instance.Get())),
		Receiver(NewObject<UPDProfileSlotTestReceiver>(Instance.Get()))
	{
		OwnerA = TEXT("PADO_Automation_UI_A_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		OwnerB = TEXT("PADO_Automation_UI_B_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Profile->AutomationOwnerId = OwnerA;
		Receiver->Profile = Profile.Get();
		Profile->OnProfileOperationComplete.AddDynamic(Receiver.Get(), &UPDProfileSlotTestReceiver::HandleOperation);
		Profile->OnSaveComplete.AddDynamic(Receiver.Get(), &UPDProfileSlotTestReceiver::HandleSave);
		for (int32 Index = 0; Index < 3; ++Index)
		{
			FString File;
			UPDProfileSubsystem::MakeSlotName(OwnerA, UPDProfileSubsystem::GetProfileSlotId(Index), File);
			Files.Add(File);
		}
		UPDProfileSubsystem::MakeSlotName(OwnerB, TEXT("slot1"), OtherFile);
	}

	virtual bool Update() override
	{
		if (FPlatformTime::Seconds() - StartedAt > 60.0)
		{
			Profile->Deinitialize();
			Test->AddError(TEXT("슬롯 API 시험 시간 초과. 진행 작업이 있는 시험 파일은 남깁니다."));
			return true;
		}
		if (Profile->IsBusy())
		{
			return false;
		}
		if (Stage > 0)
		{
			if (!Test->TestTrue(TEXT("접수마다 완료 이벤트 한 번"), Receiver->Results.Num() == ExpectedCompletions))
			{
				return true;
			}
			Test->TestEqual(TEXT("반환 ID와 완료 ID 일치"), Receiver->Results.Last().RequestId, Pending.RequestId);
			Test->TestEqual(TEXT("완료 중 재진입 거절"), Receiver->ReentrantCode, EPDProfileResultCode::Busy);
		}
		FString Error;
		switch (Stage)
		{
		case 0:
			Test->TestEqual(TEXT("범위 밖 삭제는 즉시 거절"), Profile->RequestDeleteProfileSlot(3).Code, EPDProfileResultCode::InvalidSlot);
			Issue(Profile->RequestQueryProfileSlots());
			Test->TestEqual(TEXT("중복 목록 조회 거절"), Profile->RequestQueryProfileSlots().Code, EPDProfileResultCode::Busy);
			Test->TestTrue(TEXT("접수 반환 전에 완료 이벤트 없음"), Receiver->Results.IsEmpty());
			break;
		case 1:
			Test->TestEqual(TEXT("정확히 세 슬롯 반환"), Last().Slots.Num(), 3);
			for (const FPDProfileSlotInfo& Slot : Last().Slots)
			{
				Test->TestFalse(TEXT("처음에는 모두 빈 슬롯"), Slot.bExists);
				Test->TestEqual(TEXT("빈 슬롯 코드"), Slot.Code, EPDProfileResultCode::SlotNotFound);
			}
			Test->TestFalse(TEXT("조회는 선택 캐시 생성 안 함"), Profile->HasProfile());
			Issue(Profile->RequestCreateProfileSlot(0));
			Test->TestEqual(TEXT("생성 중 삭제 거절"), Profile->RequestDeleteProfileSlot(0).Code, EPDProfileResultCode::Busy);
			break;
		case 2:
			Expect(EPDProfileResultCode::Success);
			Test->TestTrue(TEXT("생성 완료는 실제 파일 성공"), UGameplayStatics::DoesSaveGameExist(Files[0], 0));
			Test->TestFalse(TEXT("생성 완료 후 미저장 없음"), Profile->IsDirty());
			SavedId = Profile->GetProfile().ProfileId;
			Issue(Profile->RequestCreateProfileSlot(0));
			break;
		case 3:
			Expect(EPDProfileResultCode::SlotOccupied);
			Test->TestEqual(TEXT("중복 생성은 기존 프로필 유지"), Profile->GetProfile().ProfileId, SavedId);
			CreateFixture(Files[1], OwnerA, -1);
			CreateFixture(Files[2], OwnerB, UPDProfileSaveGame::CurrentSaveVersion);
			CreateFixture(OtherFile, OwnerB, UPDProfileSaveGame::CurrentSaveVersion);
			{
				UPDProfileSaveGame* Unfinished = NewObject<UPDProfileSaveGame>();
				Unfinished->OwnerId = OwnerA;
				Unfinished->Profile = Profile->GetProfile();
				Unfinished->LastSavedAtUtc = Profile->GetLastSavedAtUtc();
				Unfinished->Profile.ActiveRaidId = FGuid::NewGuid();
				Test->TestTrue(TEXT("미완료 출격 시험 파일 기록"), UGameplayStatics::SaveGameToSlot(Unfinished, Files[0], 0));
			}
			Issue(Profile->RequestQueryProfileSlots());
			break;
		case 4:
			Expect(EPDProfileResultCode::Success);
			if (Test->TestEqual(TEXT("문제 파일도 목록에 유지"), Last().Slots.Num(), 3))
			{
				Test->TestTrue(TEXT("미완료 기록은 요약만 제공"), Last().Slots[0].bHasUnfinishedRaid);
				Test->TestEqual(TEXT("슬롯 요약은 성공 파일 시각 제공"), Last().Slots[0].LastSavedAtUtc, Profile->GetLastSavedAtUtc());
				Test->TestEqual(TEXT("파일 버전 문제 구분"), Last().Slots[1].Code, EPDProfileResultCode::UnsupportedVersion);
				Test->TestTrue(TEXT("미지원 파일도 점유 상태"), Last().Slots[1].bExists);
				Test->TestEqual(TEXT("파일 내부 소유자 구분"), Last().Slots[2].Code, EPDProfileResultCode::OwnerMismatch);
			}
			Test->TestFalse(TEXT("조회는 선택 캐시의 출격 기록을 바꾸지 않음"), Profile->GetProfile().ActiveRaidId.IsValid());
			{
				const UPDProfileSaveGame* Unchanged = Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromSlot(Files[0], 0));
				Test->TestTrue(TEXT("조회는 파일의 미완료 기록을 해제하지 않음"), Unchanged && Unchanged->Profile.ActiveRaidId.IsValid());
			}
			Issue(Profile->RequestLoadProfileSlot(1));
			break;
		case 5:
			Expect(EPDProfileResultCode::UnsupportedVersion);
			Test->TestEqual(TEXT("실패한 로드는 기존 캐시 보존"), Profile->GetProfile().ProfileId, SavedId);
			Test->TestTrue(TEXT("실패 파일 자동 삭제 안 함"), UGameplayStatics::DoesSaveGameExist(Files[1], 0));
			Issue(Profile->RequestLoadProfileSlot(0));
			break;
		case 6:
			Expect(EPDProfileResultCode::Success);
			Test->TestTrue(TEXT("실제 로드는 기존 미완료 출격 복구 실행"), Profile->DidRecoverUnfinishedRaid());
			Test->TestFalse(TEXT("복구 후 파일 저장 완료"), Profile->IsDirty());
			Issue(Profile->RequestQueryProfileSlots());
			Profile->AutomationOwnerId = OwnerB;
			break;
		case 7:
			Expect(EPDProfileResultCode::AccountChanged);
			Test->TestTrue(TEXT("계정 변경 시 이전 목록 반환 안 함"), Last().Slots.IsEmpty());
			Test->TestEqual(TEXT("다른 계정으로 기존 캐시 저장 거절"), Profile->RequestSaveSelectedProfile().Code, EPDProfileResultCode::AccountChanged);
			Profile->AutomationOwnerId = OwnerA;
			Profile->BindSession(FGuid::NewGuid(), Error);
			Test->TestEqual(TEXT("세션 중 삭제 거절"), Profile->RequestDeleteProfileSlot(0).Code, EPDProfileResultCode::SessionBound);
			Profile->ReleaseSessionBinding();
			++Profile->Profile.ProfileRevision;
			Test->TestEqual(TEXT("미저장 변경 중 삭제 거절"), Profile->RequestDeleteProfileSlot(0).Code, EPDProfileResultCode::UnsavedChanges);
			--Profile->Profile.ProfileRevision;
			Profile->bAutomationFailNextDelete = true;
			Issue(Profile->RequestDeleteProfileSlot(0));
			break;
		case 8:
			Expect(EPDProfileResultCode::DeleteFailed);
			Test->TestTrue(TEXT("삭제 실패는 파일 보존"), UGameplayStatics::DoesSaveGameExist(Files[0], 0));
			Test->TestEqual(TEXT("삭제 실패는 선택 캐시 보존"), Profile->GetProfile().ProfileId, SavedId);
			Issue(Profile->RequestDeleteProfileSlot(1));
			break;
		case 9:
			Expect(EPDProfileResultCode::Success);
			Test->TestTrue(TEXT("다른 슬롯 삭제는 선택 캐시 유지"), Profile->HasProfile());
			Test->TestFalse(TEXT("요청한 미지원 파일만 삭제"), UGameplayStatics::DoesSaveGameExist(Files[1], 0));
			Issue(Profile->RequestDeleteProfileSlot(0));
			Test->TestEqual(TEXT("중복 삭제 접수 거절"), Profile->RequestDeleteProfileSlot(0).Code, EPDProfileResultCode::Busy);
			break;
		case 10:
			Expect(EPDProfileResultCode::Success);
			Test->TestFalse(TEXT("선택 슬롯 삭제 성공 후 캐시 해제"), Profile->HasProfile());
			Test->TestTrue(TEXT("다른 계정 파일 보존"), UGameplayStatics::DoesSaveGameExist(OtherFile, 0));
			Test->TestEqual(TEXT("삭제한 캐시 재저장 불가"), Profile->RequestSaveSelectedProfile().Code, EPDProfileResultCode::NoProfile);
			Profile->SetDebugSaveFailures(1);
			Issue(Profile->RequestCreateProfileSlot(0));
			break;
		case 11:
			Expect(EPDProfileResultCode::SaveFailed);
			Test->TestTrue(TEXT("생성 저장 실패는 캐시 유지"), Profile->IsDirty());
			Test->TestTrue(TEXT("기존 저장 이벤트도 코드 제공"), !Receiver->Saves.IsEmpty() && Receiver->Saves.Last().Code == EPDProfileResultCode::SaveFailed);
			Issue(Profile->RequestSaveSelectedProfile(false));
			break;
		case 12:
			Expect(EPDProfileResultCode::Success);
			Test->TestFalse(TEXT("수동 재저장 후 Dirty 해제"), Profile->IsDirty());
			Issue(Profile->RequestDeleteProfileSlot(0));
			break;
		case 13:
			Expect(EPDProfileResultCode::Success);
			Issue(Profile->RequestDeleteProfileSlot(0));
			break;
		case 14:
			Expect(EPDProfileResultCode::SlotNotFound);
			Issue(Profile->RequestDeleteProfileSlot(2));
			break;
		default:
			Expect(EPDProfileResultCode::Success);
			Test->TestTrue(TEXT("사용자 API는 다른 계정 파일을 건드리지 않음"), UGameplayStatics::DoesSaveGameExist(OtherFile, 0));
			/** 다른 계정 보호 검증을 위해 이 시험이 직접 만든 정확한 파일 하나만 정리합니다. */
			Test->TestTrue(TEXT("고유 다른 계정 시험 파일 정리"), UGameplayStatics::DeleteGameInSlot(OtherFile, 0));
			for (const FString& File : Files)
			{
				Test->TestFalse(TEXT("시험 계정의 세 파일 정리 완료"), UGameplayStatics::DoesSaveGameExist(File, 0));
			}
			Profile->Deinitialize();
			Test->TestEqual(TEXT("종료 중 요청 거절"), Profile->RequestQueryProfileSlots().Code, EPDProfileResultCode::ShuttingDown);
			return true;
		}
		++Stage;
		return false;
	}

private:
	void Issue(const FPDProfileOperationResult& Receipt)
	{
		Pending = Receipt;
		Test->TestEqual(TEXT("UI 요청 접수 코드"), Receipt.Code, EPDProfileResultCode::Pending);
		Test->TestTrue(TEXT("양수 요청 ID"), Receipt.RequestId > 0);
		++ExpectedCompletions;
	}
	void Expect(const EPDProfileResultCode Code) { Test->TestEqual(TEXT("요청의 완료 코드"), Last().Code, Code); }
	const FPDProfileOperationResult& Last() const { return Receiver->Results.Last(); }
	void CreateFixture(const FString& File, const FString& Owner, const int32 Version)
	{
		UPDProfileSaveGame* Save = NewObject<UPDProfileSaveGame>();
		Save->OwnerId = Owner;
		Save->SaveVersion = Version;
		Save->Profile.ProfileId = FGuid::NewGuid();
		Save->Profile.ProfileRevision = 1;
		Test->TestTrue(TEXT("독립 시험 파일 생성"), UGameplayStatics::SaveGameToSlot(Save, File, 0));
	}
	FAutomationTestBase* Test;
	TStrongObjectPtr<UGameInstance> Instance;
	TStrongObjectPtr<UPDProfileSubsystem> Profile;
	TStrongObjectPtr<UPDProfileSlotTestReceiver> Receiver;
	FString OwnerA, OwnerB, OtherFile;
	TArray<FString> Files;
	FGuid SavedId;
	FPDProfileOperationResult Pending;
	int32 Stage = 0;
	int32 ExpectedCompletions = 0;
	double StartedAt = FPlatformTime::Seconds();
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileSlotApiTest, "PADO.Core.ProfileUI.SlotRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDProfileSlotApiTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FPDProfileSlotRoundTrip(this));
	return true;
}

#endif
