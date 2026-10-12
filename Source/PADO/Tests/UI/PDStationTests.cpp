// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Station/Struct/PDStationSnapshot.h"
#include "Internationalization/Text.h"
#include "Misc/AutomationTest.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"

namespace PDStationTests
{
	FString KeyOf(const FText& Text)
	{
		FName TableId;
		FString Key;
		FTextInspector::GetTableIdAndKey(Text, TableId, Key);
		return Key;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationReasonTextTest, "PADO.UI.Station.ReasonText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationReasonTextTest::RunTest(const FString& Parameters)
{
	using PDStationTests::KeyOf;

	// 네트워크 코어의 실제 거절 문장과 화면 문구 키가 짝지어지는지 확인한다.
	TestEqual(TEXT("Not a station"), KeyOf(UPDStationViewModel::ReasonText(TEXT("The current world is not a station."))), FString(TEXT("Station.Reason.NotStation")));
	TestEqual(TEXT("Station closed"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Ready requests are only allowed in an open station."))), FString(TEXT("Station.Reason.NotOpen")));
	TestEqual(TEXT("Not participant"), KeyOf(UPDStationViewModel::ReasonText(TEXT("The requester is not a station participant."))), FString(TEXT("Station.Reason.NotParticipant")));
	TestEqual(TEXT("Not host"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Only the station host can start the raid."))), FString(TEXT("Station.Reason.NotHost")));
	TestEqual(TEXT("Not all ready"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Every station participant must be ready before starting."))), FString(TEXT("Station.Reason.NotAllReady")));
	TestEqual(TEXT("Still entering"), KeyOf(UPDStationViewModel::ReasonText(TEXT("A participant is still entering the station."))), FString(TEXT("Station.Reason.Entering")));
	TestEqual(TEXT("Profile not submitted"), KeyOf(UPDStationViewModel::ReasonText(TEXT("개인 프로필을 제출하고 서버 초기화를 완료한 뒤 준비할 수 있습니다."))), FString(TEXT("Station.Reason.ProfileNotReady")));
	TestEqual(TEXT("Party profile missing"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가자의 서버 프로필 초기화가 필요합니다."))), FString(TEXT("Station.Reason.PartyProfileNotReady")));
	TestEqual(TEXT("Unknown reason"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Something new happened."))), FString(TEXT("Station.Reason.Unknown")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationMembersTest, "PADO.UI.Station.Members",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationMembersTest::RunTest(const FString& Parameters)
{
	FPDStationSnapshot Snapshot;
	FPDStationParticipant& Guest = Snapshot.Participants.AddDefaulted_GetRef();
	Guest.bReady = true;
	FPDStationParticipant& Host = Snapshot.Participants.AddDefaulted_GetRef();
	Host.bHost = true;

	const TArray<FPDStationMemberView> Members = UPDStationViewModel::BuildMembers(Snapshot, nullptr);
	if (!TestEqual(TEXT("Member count"), Members.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("Host is listed first"), Members[0].bHost);
	TestFalse(TEXT("Host is not ready"), Members[0].bReady);
	TestTrue(TEXT("Guest keeps ready state"), Members[1].bReady);
	TestFalse(TEXT("No local member without a local player state"), Members[0].bLocal || Members[1].bLocal);
	TestEqual(TEXT("Missing player state uses the fallback name"), PDStationTests::KeyOf(Members[1].Name), FString(TEXT("Station.Member.Unknown")));
	return true;
}

#endif
