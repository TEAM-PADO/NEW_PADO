#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/Struct/PDPersonalItemSnapshot.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidExtractionStateTest, "PADO.Core.Raid.ExtractionState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 참가자 등록과 탈출 상태 전이가 중복·늦은 요청에 안전한지 검증합니다. */
bool FPDRaidExtractionStateTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}

	APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
	APlayerState* First = World->SpawnActor<APlayerState>();
	APlayerState* Second = World->SpawnActor<APlayerState>();
	if (TestNotNull(TEXT("레이드 상태"), State) && TestNotNull(TEXT("첫 참가자"), First)
		&& TestNotNull(TEXT("두 번째 참가자"), Second))
	{
		TArray<APlayerState*> Players = {First, Second, First, nullptr};
		State->InitializeRaidParticipants(Players);
		TestEqual(TEXT("유효한 참가자를 중복 없이 등록"), State->GetRaidParticipants().Num(), 2);
		TestEqual(TEXT("최초 상태는 활동 중"), State->FindRaidParticipant(First)->State, EPDRaidParticipantState::Active);

		TestFalse(TEXT("식별자 없는 탈출구 거절"), State->BeginExtraction(First, NAME_None, 5.0f, 10.0));
		TestFalse(TEXT("올바르지 않은 체류 시간 거절"), State->BeginExtraction(First, TEXT("Exit_A"), 0.0f, 10.0));
		TestTrue(TEXT("탈출 대기 시작"), State->BeginExtraction(First, TEXT("Exit_A"), 5.0f, 10.0));
		TestEqual(TEXT("탈출구 전체 체류 시간 보관"), State->FindRaidParticipant(First)->ExtractionDurationSeconds, 5.0f);
		TestEqual(TEXT("서버 종료 시각 보관"), State->FindRaidParticipant(First)->ExtractionEndServerTime, 10.0);
		TestFalse(TEXT("대기 중 다른 탈출구 중복 진입 거절"), State->BeginExtraction(First, TEXT("Exit_B"), 5.0f, 11.0));
		TestFalse(TEXT("다른 탈출구 이탈은 기존 대기를 취소하지 않음"), State->CancelExtraction(First, TEXT("Exit_B")));
		TestTrue(TEXT("같은 탈출구 이탈은 대기를 취소"), State->CancelExtraction(First, TEXT("Exit_A")));
		TestEqual(TEXT("이탈 후 활동 상태 복구"), State->FindRaidParticipant(First)->State, EPDRaidParticipantState::Active);

		TestTrue(TEXT("재진입 가능"), State->BeginExtraction(First, TEXT("Exit_A"), 5.0f, 20.0));
		TestTrue(TEXT("정상 탈출은 한 번만 확정"), State->CompleteExtraction(First));
		TestFalse(TEXT("완료 후 중복 완료 거절"), State->CompleteExtraction(First));
		TestFalse(TEXT("완료한 참가자의 실패 덮어쓰기 거절"), State->FailParticipant(First));

		TestTrue(TEXT("활동 중 참가자의 실패 확정"), State->FailParticipant(Second));
		TestFalse(TEXT("실패한 참가자는 탈출 대기 불가"), State->BeginExtraction(Second, TEXT("Exit_A"), 5.0f, 30.0));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidExtractionRulesTest, "PADO.Core.Raid.ExtractionRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 탈출구 완료 요청이 현재 체류와 일치하고 생존한 경우에만 승인되는지 검증합니다. */
bool FPDRaidExtractionRulesTest::RunTest(const FString& Parameters)
{
	FPDRaidParticipant Participant;
	Participant.State = EPDRaidParticipantState::Extracting;
	Participant.ExtractionId = TEXT("Exit_A");
	Participant.ExtractionDurationSeconds = 5.0f;
	Participant.ExtractionEndServerTime = 10.0;

	TestTrue(TEXT("같은 탈출구 체류 완료와 생존 상태면 승인"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_A"), false));
	TestFalse(TEXT("다른 탈출구의 늦은 완료 요청은 거절"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_B"), false));
	TestFalse(TEXT("체류 완료와 사망이 겹치면 사망 우선"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_A"), true));
	Participant.State = EPDRaidParticipantState::Failed;
	TestFalse(TEXT("이미 실패한 결과는 완료로 바꾸지 않음"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_A"), false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidResultRulesTest, "PADO.Core.Raid.ResultRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 전원 결과 확정 조건과 미탈출 물품 손실 범위를 검증합니다. */
bool FPDRaidResultRulesTest::RunTest(const FString& Parameters)
{
	FPDRaidParticipant First;
	First.State = EPDRaidParticipantState::Extracted;
	FPDRaidParticipant Second;
	Second.State = EPDRaidParticipantState::Failed;
	TArray<FPDRaidParticipant> Participants = {First, Second};
	TestFalse(TEXT("탈출·실패만 남으면 전체 결과 확정 가능"),
		APDRaidGameMode::HasUnresolvedParticipant(Participants));

	Participants[1].State = EPDRaidParticipantState::Active;
	TestTrue(TEXT("활동 참가자가 남으면 레이드 유지"),
		APDRaidGameMode::HasUnresolvedParticipant(Participants));
	Participants[1].State = EPDRaidParticipantState::Extracting;
	TestTrue(TEXT("탈출 대기 참가자가 남아도 레이드 유지"),
		APDRaidGameMode::HasUnresolvedParticipant(Participants));

	FPDPersonalItemSnapshot Current;
	Current.Inventory.SetNum(1);
	Current.Equipment.SetNum(1);
	Current.Quickslots.SetNum(4);
	Current.Stash.SetNum(1);
	const FPDPersonalItemSnapshot Failed = APDRaidGameMode::MakeFailedRaidSnapshot(Current);
	TestTrue(TEXT("미탈출 실패 시 인벤토리 제거"), Failed.Inventory.IsEmpty());
	TestTrue(TEXT("미탈출 실패 시 장비 제거"), Failed.Equipment.IsEmpty());
	TestTrue(TEXT("미탈출 실패 시 퀵슬롯 등록 제거"), Failed.Quickslots.IsEmpty());
	TestEqual(TEXT("개인 창고 데이터는 유지"), Failed.Stash.Num(), 1);
	TestEqual(TEXT("스냅샷 버전은 유지"), Failed.Version, Current.Version);
	return true;
}

#endif
