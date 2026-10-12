// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Misc/AutomationTest.h"
#include "UI/Loading/PDLoadingScreenSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLoadingScreenDestinationTest, "PADO.UI.Loading.Destination",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDLoadingScreenDestinationTest::RunTest(const FString& Parameters)
{
	const UPDGameFlowSettings* Flow = GetDefault<UPDGameFlowSettings>();
	const auto KeyOf = [](const FString& MapName, bool bReturning = false)
	{
		return FString(UPDLoadingScreenSubsystem::DestinationKey(MapName, bReturning));
	};

	// 코어 설정의 맵 경로를 그대로 쓰므로 맵이 바뀌어도 테스트를 고치지 않는다.
	if (!Flow->StationMap.IsNull())
	{
		const FString Station = Flow->StationMap.ToSoftObjectPath().GetLongPackageName();
		TestEqual(TEXT("Station map"), KeyOf(Station), FString(TEXT("Loading.ToStation")));
		TestEqual(TEXT("Return to station"), KeyOf(Station, true), FString(TEXT("Loading.ReturnToStation")));
		TestEqual(TEXT("PIE prefix is ignored"), KeyOf(FString::Printf(TEXT("UEDPIE_1_%s"), *Flow->StationMap.GetAssetName())), FString(TEXT("Loading.ToStation")));
		TestEqual(TEXT("Travel options are ignored"), KeyOf(Station + TEXT("?listen")), FString(TEXT("Loading.ToStation")));
	}
	if (!Flow->RaidMap.IsNull())
	{
		TestEqual(TEXT("Raid map"), KeyOf(Flow->RaidMap.ToSoftObjectPath().GetLongPackageName()), FString(TEXT("Loading.ToRaid")));
	}
	if (!Flow->PersonalBaseMap.IsNull())
	{
		TestEqual(TEXT("Personal base map"), KeyOf(Flow->PersonalBaseMap.ToSoftObjectPath().GetLongPackageName()), FString(TEXT("Loading.ToBase")));
	}
	TestEqual(TEXT("Main menu map"), KeyOf(TEXT("/Game/PADO/Levels/L_MainMenu")), FString(TEXT("Loading.ToMainMenu")));
	TestEqual(TEXT("Unknown map uses the default text"), KeyOf(TEXT("/Game/Unknown/L_Somewhere")), FString(TEXT("Loading.Default")));
	TestEqual(TEXT("Empty map uses the default text"), KeyOf(FString()), FString(TEXT("Loading.Default")));

	// 게임을 처음 켤 때는 메인 메뉴로 가더라도 "돌아가는 중"이 아니라 시작 문구를 쓴다.
	TestEqual(TEXT("Startup load uses the startup text"),
		FString(UPDLoadingScreenSubsystem::TextKey(true, TEXT("/Game/PADO/Levels/L_MainMenu"))), FString(TEXT("Loading.Startup")));
	TestEqual(TEXT("Later loads use the destination text"),
		FString(UPDLoadingScreenSubsystem::TextKey(false, TEXT("/Game/PADO/Levels/L_MainMenu"))), FString(TEXT("Loading.ToMainMenu")));
	return true;
}

#endif
