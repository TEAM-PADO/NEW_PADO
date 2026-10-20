#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMainMenuFlowTest, "PADO.Core.GameFlow.MainMenuEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실제 사용자 파일·Steam 접속 없이 메뉴 경계와 기존 선택 캐시의 참가 가능 조건을 검증합니다. */
bool FPDMainMenuFlowTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>());
	TStrongObjectPtr<UPDProfileSubsystem> Profile(NewObject<UPDProfileSubsystem>(Instance.Get()));
	TStrongObjectPtr<UPDGameFlowSubsystem> Flow(NewObject<UPDGameFlowSubsystem>(Instance.Get()));
	TStrongObjectPtr<UPDSessionSubsystem> Session(NewObject<UPDSessionSubsystem>(Instance.Get()));
	UPDGameFlowSettings* Settings = GetMutableDefault<UPDGameFlowSettings>();
	const TSoftObjectPtr<UWorld> PreviousMenu = Settings->MainMenuMap;
	const TSoftObjectPtr<UWorld> PreviousBase = Settings->PersonalBaseMap;
	const TSoftObjectPtr<UWorld> PreviousStation = Settings->StationMap;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("메뉴 경계 시험 월드"), World))
	{
		return false;
	}
	FString Error;
	Settings->MainMenuMap = TSoftObjectPtr<UWorld>(World);
	TestTrue(TEXT("설정된 단독 게임 월드만 메뉴로 인정"), Flow->IsMainMenuWorld(World));
	TestFalse(TEXT("null 월드는 메뉴가 아님"), Flow->IsMainMenuWorld(nullptr));
	World->SetGameState(World->SpawnActor<APDStationGameState>());
	TestFalse(TEXT("맵 경로가 같아도 캠프 GameState는 메뉴가 아님"), Flow->IsMainMenuWorld(World));
	World->SetGameState(World->SpawnActor<APDRaidGameState>());
	TestFalse(TEXT("맵 경로가 같아도 레이드 GameState는 메뉴가 아님"), Flow->IsMainMenuWorld(World));
	World->SetGameState(nullptr);
	Settings->MainMenuMap.Reset();
	Settings->PersonalBaseMap = TSoftObjectPtr<UWorld>(World);
	TestFalse(TEXT("이행용 개인 거점 설정으로 메뉴를 추정하지 않음"), Flow->IsMainMenuWorld(World));
	Settings->MainMenuMap = PreviousMenu;
	Settings->PersonalBaseMap.Reset();
	Flow->SessionSubsystem = Session.Get();
	TestTrue(TEXT("개인 거점 설정 없이 실제 메뉴 복귀 목적지 검증"), Flow->ValidateMainMenuReturn(Error));
	Settings->MainMenuMap = Settings->StationMap;
	TestFalse(TEXT("캠프와 같은 메뉴 목적지는 종료 전에 거절"), Flow->ValidateMainMenuReturn(Error));
	Settings->MainMenuMap = PreviousMenu;
	Settings->StationMap = PreviousStation;
	Settings->PersonalBaseMap = PreviousBase;
	PDTestWorldUtils::DestroyTestWorld(World);

	TestTrue(TEXT("기본 상위 흐름은 개인 거점이 아닌 메뉴"), Flow->GetFlowState() == EPDGameFlowState::MainMenu);
	TestFalse(TEXT("실제 메뉴 월드가 없으면 상태만 메뉴여도 새 참가 불가"), Flow->CanEnterStationSession(Error));
	TestFalse(TEXT("프로필 미선택은 입장 거절"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->AutomationOwnerId = TEXT("PADO_Automation_Menu");
	Profile->SelectedOwnerId = Profile->AutomationOwnerId;
	Profile->SelectedSlotName = TEXT("PADO_Automation_Menu_slot1");
	Profile->bHasProfile = true;
	Profile->Profile.ProfileId = FGuid::NewGuid();
	Profile->Profile.ProfileRevision = 1;
	TestFalse(TEXT("신규 캐시만 만들고 최초 저장 전이면 참가 거절"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->LastSavedRevision = 1;
	TestTrue(TEXT("선택·저장 완료 캐시는 파일 재로드 없이 참가 가능"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->bLoading = true;
	TestFalse(TEXT("슬롯 로드 중 이전 캐시로 참가 불가"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->bLoading = false;
	Profile->bDispatchingResults = true;
	TestFalse(TEXT("슬롯 완료 콜백의 재진입은 다음 프레임까지 보류"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->bDispatchingResults = false;
	const FGuid SessionId = FGuid::NewGuid();
	Profile->BindSession(SessionId, Error);
	TestFalse(TEXT("기존 세션 바인딩 중 방 바꾸기 불가"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->ReleaseSessionBinding();
	Profile->Profile.ActiveRaidId = FGuid::NewGuid();
	TestFalse(TEXT("미완료 출격 복구 전 참가 불가"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->Profile.ActiveRaidId.Invalidate();
	Profile->SelectedOwnerId = TEXT("OtherAccount");
	TestFalse(TEXT("선택 후 계정이 바뀌면 참가 거절"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->SelectedOwnerId = Profile->AutomationOwnerId;
	Profile->Profile.NPCProgress.Money = -1;
	TestFalse(TEXT("잘못된 진행은 입장 전에 거절"), Profile->CanUseSelectedProfileForSession(Error));
	Profile->Profile.NPCProgress.Money = 0;
	TestTrue(TEXT("거절 후에도 정상 캐시 유지"), Profile->CanUseSelectedProfileForSession(Error));
	TestEqual(TEXT("입장 검사만으로 저장·프로필 개정 증가 없음"), Profile->Profile.ProfileRevision, int64(1));

	Flow->bHasPendingJoin = true;
	Flow->FlowState = EPDGameFlowState::AwaitingProfile;
	Flow->ContinuePendingJoin();
	TestTrue(TEXT("메뉴·슬롯 준비 전 계속 요청은 후보 유지"), Flow->HasPendingJoin());
	TestTrue(TEXT("실패해도 자동 생성·참가하지 않음"), Flow->GetFlowState() == EPDGameFlowState::AwaitingProfile);
	Flow->CancelPendingJoin();
	TestFalse(TEXT("데이터 선택 중 취소도 후보 제거"), Flow->HasPendingJoin());
	TestTrue(TEXT("데이터 선택 취소 후 메뉴 대기"), Flow->GetFlowState() == EPDGameFlowState::MainMenu);
	Flow->FlowState = EPDGameFlowState::Station;
	Flow->RequestCreateStationSession(FPDSessionSettings(), FString());
	Flow->RequestJoinStation(FPDSessionEntry());
	TestTrue(TEXT("캠프의 새 생성·참가 거절은 기존 흐름 유지"), Flow->GetFlowState() == EPDGameFlowState::Station);
	Flow->FlowState = EPDGameFlowState::RaidActive;
	Flow->RequestCreateStationSession(FPDSessionSettings(), FString());
	Flow->RequestJoinStation(FPDSessionEntry());
	TestTrue(TEXT("레이드의 새 생성·참가 거절은 기존 흐름 유지"), Flow->GetFlowState() == EPDGameFlowState::RaidActive);
	return true;
}

#endif
