#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "InputCoreTypes.h"
#include "Sound/SoundBase.h"
#include "Engine/DataTable.h"
#include "Tutorial/Struct/PDTutorialLine.h"
#include "Settings/Enum/PDSubtitleSize.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "UI/Tutorial/PDTutorialHUDWidget.h"
#include "Tutorial/PDTutorialLineTrigger.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTutorialLineRulesTest, "PADO.Tutorial.LineRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTutorialLineRulesTest::RunTest(const FString&)
{
	// 튜토리얼 맵 판정: PIE 접두사와 경로를 무시하고 짧은 이름이 정확히 같을 때만 참이다.
	TestTrue(TEXT("Plain map name"), UPDTutorialSubsystem::IsTutorialMapName(TEXT("L_Tutorial"), TEXT("L_Tutorial")));
	TestTrue(TEXT("PIE map name"), UPDTutorialSubsystem::IsTutorialMapName(TEXT("UEDPIE_0_L_Tutorial"), TEXT("L_Tutorial")));
	TestTrue(TEXT("Package path setting"), UPDTutorialSubsystem::IsTutorialMapName(TEXT("L_Tutorial"), TEXT("/Game/PADO/Levels/Tutorial/L_Tutorial")));
	TestFalse(TEXT("Sublevel is not the persistent tutorial"), UPDTutorialSubsystem::IsTutorialMapName(TEXT("L_Tutorial_Shader"), TEXT("L_Tutorial")));
	TestFalse(TEXT("Main menu"), UPDTutorialSubsystem::IsTutorialMapName(TEXT("UEDPIE_0_L_MainMenu"), TEXT("L_Tutorial")));
	TestFalse(TEXT("Disabled setting"), UPDTutorialSubsystem::IsTutorialMapName(TEXT("L_Tutorial"), NAME_None));

	// 맵 경로 풀기: 패키징 게임처럼 짧은 이름 디스크 검색에 기대지 않고 설정의 전체 경로로 풀린다.
	FString Resolved;
	TestTrue(TEXT("Tutorial package path resolves"), UPDTutorialSubsystem::ResolveMapPackageName(TEXT("/Game/PADO/Levels/Tutorial/L_Tutorial"), Resolved));
	TestEqual(TEXT("Tutorial package path"), Resolved, FString(TEXT("/Game/PADO/Levels/Tutorial/L_Tutorial")));
	TestTrue(TEXT("Short main menu name resolves"), UPDTutorialSubsystem::ResolveMapPackageName(TEXT("L_MainMenu"), Resolved));
	TestEqual(TEXT("Main menu uses the game flow path"), Resolved, FString(TEXT("/Game/PADO/Levels/L_MainMenu")));
	TestFalse(TEXT("Empty map does not resolve"), UPDTutorialSubsystem::ResolveMapPackageName(NAME_None, Resolved));

	// 자막 시간: 음성이 있으면 음성 길이에 여유를 더하고, 없으면 지정 시간을 쓴다.
	FPDTutorialLine Line;
	Line.Duration = 3.f;
	TestEqual(TEXT("No voice uses Duration"), UPDTutorialHUDWidget::ResolveLineSeconds(Line, 0.f), 3.f);
	TestTrue(TEXT("Voice length wins"), UPDTutorialHUDWidget::ResolveLineSeconds(Line, 6.f) > 6.f);
	TestEqual(TEXT("Looping voice falls back"), UPDTutorialHUDWidget::ResolveLineSeconds(Line, INDEFINITELY_LOOPING_DURATION), 3.f);
	Line.Duration = 0.f;
	TestEqual(TEXT("Duration has a floor"), UPDTutorialHUDWidget::ResolveLineSeconds(Line, 0.f), 0.5f);

	// 자막 크기 설정은 보통이 1배다.
	TestEqual(TEXT("Medium subtitle"), UPDTutorialHUDWidget::SubtitleScale(static_cast<uint8>(EPDSubtitleSize::Medium)), 1.f);
	TestTrue(TEXT("Small < Large"), UPDTutorialHUDWidget::SubtitleScale(static_cast<uint8>(EPDSubtitleSize::Small))
		< UPDTutorialHUDWidget::SubtitleScale(static_cast<uint8>(EPDSubtitleSize::Large)));

	// 플레이어가 없으면(매핑을 알 수 없으면) 지정한 대체 키를 순서대로, 중복 없이 쓴다.
	FPDTutorialKeyPrompt Prompt;
	Prompt.FallbackKeys = { EKeys::LeftControl, EKeys::LeftControl, FKey(), EKeys::C };
	const TArray<FKey> Keys = UPDTutorialHUDWidget::ResolvePromptKeys(nullptr, Prompt);
	TestEqual(TEXT("Fallback key count"), Keys.Num(), 2);
	if (Keys.Num() == 2)
	{
		TestEqual(TEXT("First fallback"), Keys[0], EKeys::LeftControl);
		TestEqual(TEXT("Second fallback"), Keys[1], EKeys::C);
	}

	// 트리거는 id만 가진다. 표에서 id 순서대로 찾고, 없는 id는 건너뛰며 행 이름을 Id로 채운다.
	UDataTable* Table = NewObject<UDataTable>(GetTransientPackage());
	Table->RowStruct = FPDTutorialLine::StaticStruct();
	FPDTutorialLine RowA;
	RowA.Subtitle = FText::FromString(TEXT("A"));
	FPDTutorialLine RowB;
	RowB.Subtitle = FText::FromString(TEXT("B"));
	RowB.Delay = 2.f;
	Table->AddRow(TEXT("T10a"), RowA);
	Table->AddRow(TEXT("T10b"), RowB);
	AddExpectedError(TEXT("is not in"), EAutomationExpectedErrorFlags::Contains, 1);
	const TArray<FPDTutorialLine> Lines = UPDTutorialSubsystem::ResolveLines({ TEXT("T10b"), TEXT("Missing"), TEXT("T10a") }, Table);
	if (TestEqual(TEXT("Resolved line count"), Lines.Num(), 2))
	{
		TestEqual(TEXT("Order follows ids"), Lines[0].Id, FName(TEXT("T10b")));
		TestEqual(TEXT("Row data copied"), Lines[0].Delay, 2.f);
		TestEqual(TEXT("Second id"), Lines[1].Id, FName(TEXT("T10a")));
	}

	// 다음 구역 대사가 오면 끝나지 않은 행동 단계(치료 T08~T08d)는 접고, 시간으로 넘어가는 줄은 남긴다.
	const auto MakeLine = [](const TCHAR* Id, const EPDTutorialLineAdvance Advance)
	{
		FPDTutorialLine Made;
		Made.Id = Id;
		Made.Advance = Advance;
		return Made;
	};
	TOptional<FPDTutorialLine> StepCurrent = MakeLine(TEXT("T08b"), EPDTutorialLineAdvance::QuickslotAssigned);
	TArray<FPDTutorialLine> StepQueue = {
		MakeLine(TEXT("T08c"), EPDTutorialLineAdvance::WindowClosed),
		MakeLine(TEXT("T08d"), EPDTutorialLineAdvance::ItemUsed),
		MakeLine(TEXT("T07"), EPDTutorialLineAdvance::Timed) };
	TestTrue(TEXT("Unfinished current step is dropped"), UPDTutorialHUDWidget::DropUnfinishedSteps(StepCurrent, StepQueue));
	TestFalse(TEXT("No current line after the drop"), StepCurrent.IsSet());
	if (TestEqual(TEXT("Only timed lines stay queued"), StepQueue.Num(), 1))
	{
		TestEqual(TEXT("Timed line kept"), StepQueue[0].Id, FName(TEXT("T07")));
	}

	TOptional<FPDTutorialLine> TimedCurrent = MakeLine(TEXT("T06"), EPDTutorialLineAdvance::Timed);
	TArray<FPDTutorialLine> PendingSteps = { MakeLine(TEXT("T08"), EPDTutorialLineAdvance::WindowOpened) };
	TestFalse(TEXT("A timed current line keeps playing"), UPDTutorialHUDWidget::DropUnfinishedSteps(TimedCurrent, PendingSteps));
	TestTrue(TEXT("Timed current line stays"), TimedCurrent.IsSet());
	TestEqual(TEXT("Queued steps behind a timed line are dropped"), PendingSteps.Num(), 0);

	// 가방이 열려 있어도 자막을 가리지 않는다. ESC·설정 같은 전체 메뉴만 가리고, 창 위에 띄우는 줄은 그때도 보인다.
	TestFalse(TEXT("Bag open (no full menu) keeps subtitles"), UPDTutorialHUDWidget::ShouldHideForWindows(false, false));
	TestTrue(TEXT("Full menu hides subtitles"), UPDTutorialHUDWidget::ShouldHideForWindows(true, false));
	TestFalse(TEXT("Lines shown over windows stay visible"), UPDTutorialHUDWidget::ShouldHideForWindows(true, true));

	// 다시 안내 트리거는 폰이 없으면 아이템이 없는 것으로 본다.
	TestFalse(TEXT("No pawn has no item"), APDTutorialLineTrigger::PawnHasItem(nullptr, FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon.AssaultRifle"), false)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTutorialLineDataTest, "PADO.Tutorial.LineData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTutorialLineDataTest::RunTest(const FString&)
{
	// 실제 대사 표가 단계 진행·목표 마커 규칙을 지키는지 본다.
	const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/Levels/Tutorial/Data/DT_TutorialLines.DT_TutorialLines"));
	if (!TestNotNull(TEXT("DT_TutorialLines"), Table)) return false;
	const auto Row = [Table](const TCHAR* Name) { return Table->FindRow<FPDTutorialLine>(Name, TEXT("PADO.Tutorial.LineData"), false); };

	TestNull(TEXT("T02 removed"), Row(TEXT("T02")));
	TestNull(TEXT("T07 removed"), Row(TEXT("T07")));
	TestNull(TEXT("T12 removed"), Row(TEXT("T12")));

	if (const FPDTutorialLine* T05 = Row(TEXT("T05")); TestNotNull(TEXT("T05"), T05) && T05->Prompts.Num() > 0)
	{
		TestTrue(TEXT("T05 E completes when the corpse window opens"), T05->Prompts[0].bCompleteWhenWindowOpens);
	}

	const FGameplayTag Bandage = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"), false);
	const TPair<const TCHAR*, EPDTutorialLineAdvance> Steps[] = {
		{ TEXT("T08"), EPDTutorialLineAdvance::WindowOpened },
		{ TEXT("T08b"), EPDTutorialLineAdvance::QuickslotAssigned },
		{ TEXT("T08c"), EPDTutorialLineAdvance::WindowClosed },
		{ TEXT("T08d"), EPDTutorialLineAdvance::ItemUsed } };
	for (const auto& Step : Steps)
	{
		const FPDTutorialLine* Line = Row(Step.Key);
		if (!TestNotNull(Step.Key, Line)) continue;
		TestEqual(FString::Printf(TEXT("%s advance"), Step.Key), Line->Advance, Step.Value);
		TestFalse(FString::Printf(TEXT("%s has a prompt"), Step.Key), Line->Prompts.IsEmpty());
		if (Step.Value == EPDTutorialLineAdvance::QuickslotAssigned || Step.Value == EPDTutorialLineAdvance::ItemUsed)
		{
			TestEqual(FString::Printf(TEXT("%s watches the bandage"), Step.Key), Line->AdvanceItem, Bandage);
		}
		// 퀵슬롯 설정 단계는 자막 없이 키 안내 문구로만 가르친다.
		if (FCString::Strcmp(Step.Key, TEXT("T08")) != 0)
		{
			TestTrue(FString::Printf(TEXT("%s has no subtitle"), Step.Key), Line->Subtitle.IsEmpty());
		}
	}

	// 정문 봉쇄(T10a)는 Light11을 거쳐 쪽문으로, 따로 나뉜 T10b는 쪽문을 바로 가리킨다. 먼저 뜬 쪽이 마커를 정한다.
	if (const FPDTutorialLine* T10a = Row(TEXT("T10a")); TestNotNull(TEXT("T10a"), T10a))
	{
		TestEqual(TEXT("T10a goes past Light11 first"), T10a->ObjectiveTag, FName(TEXT("Tut_Waypoint_Light11")));
		TestEqual(TEXT("T10a then points at the side door"), T10a->ObjectiveNextTag, FName(TEXT("Tut_SideDoor")));
	}
	if (const FPDTutorialLine* T10b = Row(TEXT("T10b")); TestNotNull(TEXT("T10b"), T10b))
	{
		TestEqual(TEXT("T10b points at the side door"), T10b->ObjectiveTag, FName(TEXT("Tut_SideDoor")));
		TestTrue(TEXT("T10b has no via point"), T10b->ObjectiveNextTag.IsNone());
		TestTrue(TEXT("T10b has no map prompt"), T10b->Prompts.IsEmpty());
	}
	TestNull(TEXT("T12w renamed to T14"), Row(TEXT("T12w")));
	if (const FPDTutorialLine* T13 = Row(TEXT("T13")); TestNotNull(TEXT("T13"), T13))
	{
		TestEqual(TEXT("T13 points at door 4"), T13->ObjectiveTag, FName(TEXT("Tut_Door4")));
	}
	if (const FPDTutorialLine* Window = Row(TEXT("T14")); TestNotNull(TEXT("T14"), Window))
	{
		TestEqual(TEXT("T14 points at the window"), Window->ObjectiveTag, FName(TEXT("Tut_Window")));
		TestFalse(TEXT("T14 has a break prompt"), Window->Prompts.IsEmpty());
	}
	// 창문을 깨고 내려가면(T11) 바닥의 코어는 줍든 말든 두고, 바로 출구(시네마틱 지점)를 가리킨다.
	TestNull(TEXT("T15 replaced by T11"), Row(TEXT("T15")));
	if (const FPDTutorialLine* T11 = Row(TEXT("T11")); TestNotNull(TEXT("T11"), T11))
	{
		TestEqual(TEXT("T11 points at the exit"), T11->ObjectiveTag, FName(TEXT("Tut_Cinematic")));
		TestTrue(TEXT("T11 no longer chains to T16"), T11->ObjectiveDoneLine.IsNone());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTutorialFirstRunTest, "PADO.Tutorial.FirstRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTutorialFirstRunTest::RunTest(const FString&)
{
	using FC = UPDTutorialSubsystem::FFirstRunConditions;
	FC Packaged; Packaged.bEnabled = true;
	TestTrue(TEXT("Packaged first run goes to the tutorial"), UPDTutorialSubsystem::ShouldRedirect(Packaged));
	FC Completed = Packaged; Completed.bCompleted = true;
	TestFalse(TEXT("Completed tutorial stays on the menu"), UPDTutorialSubsystem::ShouldRedirect(Completed));
	FC Disabled = Packaged; Disabled.bEnabled = false;
	TestFalse(TEXT("Disabled setting stays on the menu"), UPDTutorialSubsystem::ShouldRedirect(Disabled));
	FC PIE = Packaged; PIE.bPIE = true; PIE.bEditorProcess = true;
	TestFalse(TEXT("PIE does not redirect by default"), UPDTutorialSubsystem::ShouldRedirect(PIE));
	FC PIEAllowed = PIE; PIEAllowed.bAllowInPIE = true;
	TestTrue(TEXT("PIE redirects only with pd.Tutorial.FirstRunInPIE"), UPDTutorialSubsystem::ShouldRedirect(PIEAllowed));
	FC EditorNonPIE = Packaged; EditorNonPIE.bEditorProcess = true;
	TestFalse(TEXT("Editor process outside PIE never redirects"), UPDTutorialSubsystem::ShouldRedirect(EditorNonPIE));
	FC Standalone = Packaged;
	TestTrue(TEXT("Standalone game (-game) behaves like packaged"), UPDTutorialSubsystem::ShouldRedirect(Standalone));
	FC NoTutorial = Packaged; NoTutorial.bUnattendedOrNoTutorial = true;
	TestFalse(TEXT("-NoTutorial / unattended stays on the menu"), UPDTutorialSubsystem::ShouldRedirect(NoTutorial));
	FC Client = Packaged; Client.bStandalone = false;
	TestFalse(TEXT("Network client stays on the menu"), UPDTutorialSubsystem::ShouldRedirect(Client));
	return true;
}
#endif
