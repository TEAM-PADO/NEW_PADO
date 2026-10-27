#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/GameFlow/PDGameInstance.h"
#include "Core/Session/PDOnlineSession.h"
#include "Core/Session/PDSessionAccess.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Engine/PendingNetGame.h"
#include "IpNetDriver.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationJoinFailureTest, "PADO.Core.GameFlow.StationJoinFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 정리 성공 이후만 재입력을 허용하며 중복 완료·취소·일반 오류를 구분하는 상태 전이를 검증합니다. */
bool FPDStationJoinFailureTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UPDGameInstance> Instance(NewObject<UPDGameInstance>());
	TStrongObjectPtr<UPDGameFlowSubsystem> Flow(NewObject<UPDGameFlowSubsystem>(Instance.Get()));
	TestTrue(TEXT("GameInstance가 접속 실패 확장 클래스 제공"), Instance->GetOnlineSessionClass() == UPDOnlineSession::StaticClass());
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	TStrongObjectPtr<UPendingNetGame> Pending(NewObject<UPendingNetGame>());
	TStrongObjectPtr<UIpNetDriver> Driver(NewObject<UIpNetDriver>());
	TStrongObjectPtr<UIpNetDriver> OtherDriver(NewObject<UIpNetDriver>());
	TStrongObjectPtr<UGameInstance> OtherInstance(NewObject<UGameInstance>());
	if (World && Context)
	{
		Context->OwningGameInstance = Instance.Get();
		Context->PendingNetGame = Pending.Get();
		Pending->NetDriver = Driver.Get();
		TestTrue(TEXT("null World라도 본인 Pending Driver이면 소유 일치"), Flow->MatchesPendingJoinContext(Context, Instance.Get(), nullptr, Driver.Get()));
		TestTrue(TEXT("본인 월드와 Driver 일치"), Flow->MatchesPendingJoinContext(Context, Instance.Get(), World, Driver.Get()));
		TestFalse(TEXT("다른 GameInstance의 이벤트 거절"), Flow->MatchesPendingJoinContext(Context, OtherInstance.Get(), nullptr, Driver.Get()));
		TestFalse(TEXT("다른 Driver의 이벤트 거절"), Flow->MatchesPendingJoinContext(Context, Instance.Get(), nullptr, OtherDriver.Get()));
		TestFalse(TEXT("null Driver 거절"), Flow->MatchesPendingJoinContext(Context, Instance.Get(), nullptr, nullptr));
		Context->PendingNetGame = nullptr;
		TestFalse(TEXT("정리된 Pending은 이전 오류를 가져오지 않음"), Flow->MatchesPendingJoinContext(Context, Instance.Get(), nullptr, Driver.Get()));
		Pending->NetDriver = nullptr;
		PDTestWorldUtils::DestroyTestWorld(World);
	}
	Flow->bHasPendingJoin = true;
	Flow->PendingJoin.Session.bRequiresPassword = true;
	Flow->PendingJoinPassword = TEXT("Wrong123");
	Flow->bClientStationJoin = true;
	Flow->FlowState = EPDGameFlowState::TravelingToStation;
	TestFalse(TEXT("소유 Pending·Driver 없는 null 실패를 가져오지 않음"), Flow->IsOwnPendingJoinFailure(nullptr, nullptr));
	Flow->BeginJoinRecovery(PDSessionAccess::IncorrectPasswordError);
	TestTrue(TEXT("정리 요청 전 재입력 불가"), Flow->GetFlowState() == EPDGameFlowState::RecoveringJoin);
	TestTrue(TEXT("후보 유지"), Flow->HasPendingJoin());
	TestTrue(TEXT("틀린 비밀번호 원문 제거"), Flow->PendingJoinPassword.IsEmpty());
	/** 실제 OSS 오류를 유발하지 않고 완료 콜백 경계만 재현합니다. Steam 패킷은 별도 테스트합니다. */
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(false, TEXT("Test cleanup failure"));
	TestTrue(TEXT("정리 실패 후 복구 단계 유지"), Flow->GetFlowState() == EPDGameFlowState::RecoveringJoin);
	Flow->RequestJoinStation(FPDSessionEntry());
	TestTrue(TEXT("정리 중 새 참가 요청으로 상태 초기화하지 않음"), Flow->GetFlowState() == EPDGameFlowState::RecoveringJoin);
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestTrue(TEXT("정리 성공 뒤 비밀번호 재입력"), Flow->GetFlowState() == EPDGameFlowState::AwaitingPassword);
	TestTrue(TEXT("마지막 거절 코드 보존"), Flow->GetLastJoinFailure().Code == EPDSessionResultCode::PasswordIncorrect);
	TestTrue(TEXT("마지막 거절 진단 설명 보존"), Flow->GetLastJoinFailure().Error == PDSessionAccess::IncorrectPasswordError);
	TestTrue(TEXT("내부 참가 실패 원문 유지"), Flow->LastJoinError == PDSessionAccess::IncorrectPasswordError);
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestTrue(TEXT("중복 완료는 현재 상태 유지"), Flow->GetFlowState() == EPDGameFlowState::AwaitingPassword);
	Flow->CancelPendingJoin();
	TestFalse(TEXT("재입력 취소 시 후보 제거"), Flow->HasPendingJoin());
	TestTrue(TEXT("취소 후 기본 흐름"), Flow->GetFlowState() == EPDGameFlowState::MainMenu);
	Flow->bHasPendingJoin = true;
	Flow->PendingJoin.Session.bRequiresPassword = true;
	Flow->BeginJoinRecovery(PDSessionAccess::PasswordCooldownError);
	Flow->CancelPendingJoin();
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestFalse(TEXT("정리 중 취소도 성공 후 후보 제거"), Flow->HasPendingJoin());
	TestTrue(TEXT("대기 중 취소 후 재입력 창을 열지 않음"), Flow->GetFlowState() == EPDGameFlowState::MainMenu);
	Flow->bHasPendingJoin = true;
	Flow->PendingJoin.Session.bRequiresPassword = true;
	Flow->BeginJoinRecovery(TEXT("The session is full."));
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestTrue(TEXT("정원 초과를 비밀번호 오류로 재입력하지 않음"), Flow->GetFlowState() == EPDGameFlowState::MainMenu);
	TestFalse(TEXT("일반 참가 실패 후 후보 제거"), Flow->HasPendingJoin());
	return true;
}

#endif
