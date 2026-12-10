#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Core/Ending/PDEndingSettings.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/DataTable.h"
#include "GameFramework/PlayerState.h"
#include "InputCoreTypes.h"
#include "UI/Ending/PDEndingWidget.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidEndingTest, "PADO.Core.Raid.Ending",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDRaidEndingTest
{
	UDataTable* MakeCredits(TConstArrayView<FPDCreditLine> Lines)
	{
		UDataTable* Table = NewObject<UDataTable>(GetTransientPackage());
		Table->RowStruct = FPDCreditLine::StaticStruct();
		for (int32 Index = 0; Index < Lines.Num(); ++Index)
		{
			Table->AddRow(*FString::Printf(TEXT("Line%02d"), Index), Lines[Index]);
		}
		return Table;
	}

	FPDCreditLine Line(const EPDCreditLineStyle Style, const TCHAR* Text = TEXT(""))
	{
		FPDCreditLine Result;
		Result.Style = Style;
		Result.Text = FText::FromString(Text);
		return Result;
	}
}

/** 엔딩 기본 설정, 크레딧 비었을 때 건너뛰기 규칙, 보스 클리어 전 엔딩 진입 거절을 검증합니다. */
bool FPDRaidEndingTest::RunTest(const FString& Parameters)
{
	using namespace PDRaidEndingTest;
	const UPDEndingSettings* Defaults = GetDefault<UPDEndingSettings>();
	TestTrue(TEXT("최종 보스 클리어 뒤 엔딩 기본 사용"), Defaults->bPlayEndingOnFinalBossClear);
	TestFalse(TEXT("엔딩 영상 미디어 소스 기본 경로"), Defaults->EndingMovie.IsNull());
	TestEqual(TEXT("예비 영상 파일 경로"), Defaults->FallbackMovieFile, FString(TEXT("Movies/LS_Octo_v2.mp4")));
	TestFalse(TEXT("크레딧 영상 미디어 소스 기본 경로"), Defaults->CreditsMovie.IsNull());
	TestEqual(TEXT("예비 크레딧 영상 파일 경로"), Defaults->FallbackCreditsMovieFile, FString(TEXT("Movies/PADO_Ending_Credits_Music_2.mp4")));
	TestEqual(TEXT("크레딧 빨리감기 기본 4배속"), Defaults->CreditsFastForwardRate, 4.0f);

	UPDEndingSettings* Settings = NewObject<UPDEndingSettings>(GetTransientPackage());
	TArray<FPDCreditLine> Lines;
	Settings->CreditsTable.Reset();
	Settings->LoadCreditLines(Lines);
	TestEqual(TEXT("크레딧 테이블이 없으면 비어 있음"), Lines.Num(), 0);

	Settings->CreditsTable = MakeCredits({});
	Settings->LoadCreditLines(Lines);
	TestEqual(TEXT("행이 없는 테이블은 비어 있음"), Lines.Num(), 0);

	Settings->CreditsTable = MakeCredits({Line(EPDCreditLineStyle::Spacer), Line(EPDCreditLineStyle::Name, TEXT("  "))});
	Settings->LoadCreditLines(Lines);
	TestEqual(TEXT("빈 줄·공백만 있으면 크레딧 건너뜀"), Lines.Num(), 0);

	Settings->CreditsTable = MakeCredits({Line(EPDCreditLineStyle::Title, TEXT("PADO")), Line(EPDCreditLineStyle::Spacer),
		Line(EPDCreditLineStyle::Role, TEXT("기획")), Line(EPDCreditLineStyle::Name, TEXT("")), Line(EPDCreditLineStyle::Name, TEXT("홍길동"))});
	Settings->LoadCreditLines(Lines);
	if (TestEqual(TEXT("빈 이름 줄만 빠지고 순서 유지"), Lines.Num(), 4))
	{
		TestEqual(TEXT("첫 줄 제목"), Lines[0].Style, EPDCreditLineStyle::Title);
		TestEqual(TEXT("마지막 줄 이름"), Lines[3].Text.ToString(), FString(TEXT("홍길동")));
	}

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}
	APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
	APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
	APlayerState* Player = World->SpawnActor<APlayerState>();
	if (TestNotNull(TEXT("레이드 모드"), Mode) && TestNotNull(TEXT("레이드 상태"), State) && TestNotNull(TEXT("참가자"), Player))
	{
		Mode->GameState = State;
		State->InitializeRaidParticipants({Player});
		TestFalse(TEXT("보스 클리어 전에는 엔딩 대상 아님"), Mode->ShouldPlayRaidEnding());
		Mode->NotifyRaidEndingFinished(nullptr, Mode->GetRaidId());
		TestFalse(TEXT("시작 전 종료 알림 무시"), Mode->IsRaidEndingStarted());
		TestEqual(TEXT("시작 전 종료 기록 없음"), Mode->RaidEndingFinishedPlayers.Num(), 0);

		Mode->bRaidBossClearCompleted = true;
		TestFalse(TEXT("보스 클리어만으로는(엔딩 결정 전) 엔딩 대상 아님"), Mode->ShouldPlayRaidEnding());
		TestFalse(TEXT("보스가 없으면 엔딩 사용 예정 아님"), Mode->WillPlayRaidEndingForBoss(nullptr));
		Mode->bRaidEndingActive = true;
		TestTrue(TEXT("보스 처치 시 엔딩 결정 뒤 엔딩 대상"), Mode->ShouldPlayRaidEnding());
		Mode->bRaidEndingFallbackToStation = true;
		TestFalse(TEXT("메인 메뉴 불가 시 정거장 귀환으로 대체"), Mode->ShouldPlayRaidEnding());
		Mode->bRaidEndingFallbackToStation = false;

		Mode->StartRaidEnding();
		TestTrue(TEXT("엔딩 시작"), Mode->IsRaidEndingStarted());
		/** 컨트롤러가 없는 참가자(연결 끊김과 같음)는 기다리지 않습니다. */
		TestTrue(TEXT("연결 없는 참가자는 대기 대상 아님"), Mode->AreRaidEndingsFinished());
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/** FPDEndingWidgetTest는 UPDEndingWidget의 friend라 단계·플래그를 직접 맞춰 입력 규칙만 검증합니다(영상은 열지 않음). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEndingWidgetTest, "PADO.Core.Raid.EndingInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDEndingWidgetTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("왼쪽 Alt는 조합키"), UPDEndingWidget::IsModifierKey(EKeys::LeftAlt));
	TestTrue(TEXT("오른쪽 Alt는 조합키"), UPDEndingWidget::IsModifierKey(EKeys::RightAlt));
	TestTrue(TEXT("Windows 키는 조합키"), UPDEndingWidget::IsModifierKey(EKeys::LeftCommand));
	TestFalse(TEXT("스페이스는 일반 입력"), UPDEndingWidget::IsModifierKey(EKeys::SpaceBar));
	TestFalse(TEXT("ESC는 일반 입력"), UPDEndingWidget::IsModifierKey(EKeys::Escape));

	UPDEndingWidget* Widget = NewObject<UPDEndingWidget>(GetTransientPackage());
	if (!TestNotNull(TEXT("엔딩 위젯"), Widget))
	{
		return false;
	}
	Widget->Stage = UPDEndingWidget::EStage::Credits;
	Widget->bCreditsMovie = true;

	TestTrue(TEXT("Alt 누름은 삼킴"), Widget->HandleSkipInputDown(EKeys::LeftAlt, false));
	TestFalse(TEXT("Alt만 누르면 빨리감기 아님"), Widget->IsFastForwarding());
	TestTrue(TEXT("Alt 뗌도 삼킴"), Widget->HandleSkipInputUp(EKeys::LeftAlt));

	Widget->HandleSkipInputDown(EKeys::SpaceBar, false);
	TestTrue(TEXT("스페이스를 누르면 빨리감기"), Widget->IsFastForwarding());
	Widget->HandleApplicationActivationChanged(false);
	TestFalse(TEXT("포커스를 잃으면 누름 해제"), Widget->IsSkipHeld());
	TestFalse(TEXT("포커스를 잃으면 빨리감기 해제"), Widget->IsFastForwarding());
	Widget->HandleApplicationActivationChanged(true);
	TestFalse(TEXT("포커스를 되찾아도 저절로 빨리감기 안 함"), Widget->IsFastForwarding());

	Widget->HandleSkipInputDown(EKeys::Escape, false);
	TestTrue(TEXT("ESC는 빨리감기 입력"), Widget->IsFastForwarding());
	Widget->HandleSkipInputUp(EKeys::Escape);
	TestFalse(TEXT("ESC를 떼면 빨리감기 끝"), Widget->IsFastForwarding());

	Widget->Stage = UPDEndingWidget::EStage::None;
	Widget->bCreditsMovie = false;
	return true;
}

#endif
