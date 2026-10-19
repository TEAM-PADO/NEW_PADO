// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryUIThemeTest, "PADO.UI.Inventory.Theme",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryUIThemeTest::RunTest(const FString& Parameters)
{
	const UPDUITheme& Theme = *GetDefault<UPDUITheme>();

	// 인벤토리 글자는 본문보다 작고, 테마 본문 크기를 줄여도 최소 크기를 지킨다.
	TestTrue(TEXT("Small text is smaller than labels"), PDInventoryUI::GetSmallFontSize(Theme) < PDInventoryUI::GetLabelFontSize(Theme));
	TestTrue(TEXT("Labels are not larger than body text"), PDInventoryUI::GetLabelFontSize(Theme) <= Theme.BodyFontSize);
	UPDUITheme* Tiny = NewObject<UPDUITheme>();
	Tiny->BodyFontSize = 8;
	TestTrue(TEXT("Small text keeps a readable minimum"), PDInventoryUI::GetSmallFontSize(*Tiny) >= 11);

	// 놓을 수 있는지는 테마의 Positive·Negative 색이고, 미리보기는 비쳐 보인다.
	TestEqual(TEXT("Valid drop uses Positive"), PDInventoryUI::GetDropColor(Theme, true), Theme.Positive);
	TestEqual(TEXT("Invalid drop uses Negative"), PDInventoryUI::GetDropColor(Theme, false), Theme.Negative);
	TestTrue(TEXT("Drop preview is translucent"), PDInventoryUI::GetDropColor(Theme, true, true).A < 1.0f);

	// 패널 색은 테마 색을 그대로 쓰고 불투명도만 정한다.
	TestEqual(TEXT("Header follows Panel"), PDInventoryUI::GetHeaderColor(Theme).CopyWithNewOpacity(1.0f), Theme.Panel.CopyWithNewOpacity(1.0f));
	TestEqual(TEXT("Body follows Surface"), PDInventoryUI::GetBodyColor(Theme).CopyWithNewOpacity(1.0f), Theme.Surface.CopyWithNewOpacity(1.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryUITextTest, "PADO.UI.Inventory.Text",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryUITextTest::RunTest(const FString& Parameters)
{
	// 화면 문구는 ST_Inventory에서 온다. 키가 없으면 빈 문구가 아니라 누락 표시가 나오므로 원문과 비교한다.
	TestEqual(TEXT("Inventory title"), PDInventoryUI::GetText(TEXT("Inventory.Title")).ToString(), FString(TEXT("인벤토리")));
	TestEqual(TEXT("Slot count format"),
		FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")), FText::AsNumber(3), FText::AsNumber(8)).ToString(), FString(TEXT("3/8칸")));
	TestEqual(TEXT("Escaped line break becomes a new line"),
		FText::Format(PDInventoryUI::GetText(TEXT("Dialog.Range")), FText::FromString(TEXT("A")), FText::AsNumber(1), FText::AsNumber(2)).ToString(),
		FString(TEXT("A\n1 ~ 2개")));
	TestEqual(TEXT("Timed action text"), PDInventoryUI::GetText(TEXT("TimedAction.Remaining")).ToString(), FString(TEXT("{0}초")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryStashSearchTest, "PADO.UI.Inventory.StashSearch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryStashSearchTest::RunTest(const FString& Parameters)
{
	// 창고 검색은 이름에 검색어가 들어 있으면 맞는다. 대소문자와 앞뒤 공백은 보지 않는다.
	TestTrue(TEXT("Empty query shows everything"), PDInventoryUI::MatchesSearch(FText::FromString(TEXT("회복약")), TEXT("")));
	TestTrue(TEXT("Partial name matches"), PDInventoryUI::MatchesSearch(FText::FromString(TEXT("권총 고급탄")), TEXT("고급")));
	TestTrue(TEXT("Case-insensitive"), PDInventoryUI::MatchesSearch(FText::FromString(TEXT("Rifle Ammo")), TEXT("rifle")));
	TestTrue(TEXT("Surrounding spaces are ignored"), PDInventoryUI::MatchesSearch(FText::FromString(TEXT("회복약")), TEXT("  회복 ")));
	TestFalse(TEXT("Other names do not match"), PDInventoryUI::MatchesSearch(FText::FromString(TEXT("회복약")), TEXT("탄")));

	// 창고 칸 수는 남는 너비를 채우되 최소·최대를 넘지 않는다.
	TestEqual(TEXT("Columns fill the width"), PDInventoryUI::CalcGridColumns(800.0f, 80.0f, 4, 14), 10);
	TestEqual(TEXT("Never below the minimum"), PDInventoryUI::CalcGridColumns(100.0f, 80.0f, 4, 14), 4);
	TestEqual(TEXT("Capped at the maximum"), PDInventoryUI::CalcGridColumns(5000.0f, 80.0f, 4, 14), 14);

	TestEqual(TEXT("Search count text"), PDInventoryUI::GetText(TEXT("Stash.SearchCount")).ToString(), FString(TEXT("{0}개 찾음")));
	return true;
}

#endif
