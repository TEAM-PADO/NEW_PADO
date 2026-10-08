#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationEditorPreviewTest,
	"PADO.Core.Station.EditorPreviewWithoutGameInstance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** GameInstance가 없는 에디터 미리보기에서 실제 GameMode 초기화가 안전한지 검증합니다. */
bool FPDStationEditorPreviewTest::RunTest(const FString& Parameters)
{
	UWorld* PreviewWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("미리보기 월드 생성"), PreviewWorld))
	{
		return false;
	}
	TestNull(TEXT("미리보기에는 GameInstance가 없음"), PreviewWorld->GetGameInstance());
	APDStationGameMode* Mode = PreviewWorld->SpawnActor<APDStationGameMode>();
	if (TestNotNull(TEXT("정거장 GameMode 생성"), Mode))
	{
		/** 엔진이 GameState를 생성하고 InitGameState를 호출하는 경로를 재현합니다. */
		Mode->PreInitializeComponents();
		TestNotNull(TEXT("GameInstance 없이 정거장 GameState 초기화 완료"), PreviewWorld->GetGameState<APDStationGameState>());
	}
	PreviewWorld->DestroyWorld(false);
	return true;
}

#endif
