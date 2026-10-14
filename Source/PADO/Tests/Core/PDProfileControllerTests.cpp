#if WITH_DEV_AUTOMATION_TESTS

#include "Character/PDPlayerController.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileControllerBoundaryTest, "PADO.Core.ProfileSync.ControllerBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 저장 RPC와 완료 콜백이 Controller에 있고 초기화 전 요청이 안전하게 거절되는지 검증합니다. */
bool FPDProfileControllerBoundaryTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}
	APDPlayerController* First = World->SpawnActor<APDPlayerController>();
	APDPlayerController* Second = World->SpawnActor<APDPlayerController>();
	if (TestNotNull(TEXT("첫 Controller"), First) && TestNotNull(TEXT("두 번째 Controller"), Second))
	{
		TestNull(TEXT("첫 Controller에 별도 Link 생성하지 않음"), First->GetDefaultSubobjectByName(TEXT("ProfileSessionLink")));
		TestNull(TEXT("두 번째 Controller에 별도 Link 생성하지 않음"), Second->GetDefaultSubobjectByName(TEXT("ProfileSessionLink")));
		FString Error;
		First->InitializeSessionProfile();
		TestFalse(TEXT("GameInstance 없는 월드에서 초기화 완료를 오인하지 않음"), First->IsSessionProfileReady());
		TestFalse(TEXT("프로필 연결 전 체크포인트 생성 거절"), First->TrySaveProfileCheckpoint(Error));
		TestFalse(TEXT("프로필 연결 전 런타임 캡처 거절"), First->CaptureSessionProfile(Error));
		TestFalse(TEXT("다른 Controller의 초기화 상태 유지"), Second->IsSessionProfileReady());
		TestFalse(TEXT("탈출 결과 RPC가 없는 새 Controller는 탈출 성공 아님"), First->HasConfirmedRaidExtraction());
	}
	const TPair<FName, EFunctionFlags> RpcFunctions[] =
	{
		{TEXT("ServerSubmitProfile"), FUNC_NetServer},
		{TEXT("ClientSaveProfileCheckpoint"), FUNC_NetClient},
		{TEXT("ServerProfileCheckpointSaved"), FUNC_NetServer}
	};
	for (const auto& Rpc : RpcFunctions)
	{
		const UFunction* Function = APDPlayerController::StaticClass()->FindFunctionByName(Rpc.Key);
		if (TestNotNull(TEXT("Controller RPC 등록"), Function))
		{
			TestTrue(TEXT("신뢰성 있는 올바른 방향의 RPC"), Function->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | Rpc.Value)));
		}
	}
	const UFunction* Completion = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("HandleProfileSaveComplete"));
	if (TestNotNull(TEXT("실제 저장 완료 콜백도 Controller에 등록"), Completion))
	{
		TestFalse(TEXT("로컬 파일 완료 콜백 자체는 RPC가 아님"), Completion->HasAnyFunctionFlags(FUNC_Net));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
