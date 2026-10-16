// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "NPC/PDMultiplayerNPC.h"
#include "NPC/PDNPCPromptComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/PDStashKeeperNPC.h"
#include "PADO/Inventory/Stash/PDStashAccessComponent.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Quest/PDQuestSnapshot.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCPromptRulesTest, "PADO.UI.NPC.PromptRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDNPCPromptRulesTest::RunTest(const FString& Parameters)
{
	// 실제 E 대상이고, 창이 닫혀 있고, 화면에 보일 때만 안내를 띄운다.
	TestTrue(TEXT("Shown for the interaction target"), UPDNPCPromptComponent::ShouldShow(true, false, true));
	TestFalse(TEXT("Hidden when another NPC is the target"), UPDNPCPromptComponent::ShouldShow(false, false, true));
	TestFalse(TEXT("Hidden while a window is open"), UPDNPCPromptComponent::ShouldShow(true, true, true));
	TestFalse(TEXT("Hidden when blocked or off screen"), UPDNPCPromptComponent::ShouldShow(true, false, false));

	// 안내 문구는 String Table에서 온다.
	TestEqual(TEXT("Key label"), UPDInteractionPromptWidget::Text(TEXT("Prompt.Key")).ToString(), FString(TEXT("[E]")));
	TestEqual(TEXT("Departure NPC name"), UPDInteractionPromptWidget::Text(TEXT("NPC.Departure.Name")).ToString(), FString(TEXT("출격 NPC")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationNPCTest, "PADO.UI.NPC.StationNPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationNPCTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("Test world"), World)) return false;

	// 창고지기는 공통 NPC 몸에 창고 컴포넌트를 붙인다. 창고 열기 판정은 창고 컴포넌트가 서버에서 한다.
	const APDStashKeeperNPC* Keeper = World->SpawnActor<APDStashKeeperNPC>();
	if (TestNotNull(TEXT("Stash keeper spawns"), Keeper))
	{
		TestNotNull(TEXT("Stash keeper opens the personal stash"), Keeper->GetStashAccess());
		TestEqual(TEXT("Stash keeper name tag"), Keeper->GetPrompt()->ResolveName().ToString(), FString(TEXT("창고지기")));
		TestEqual(TEXT("Stash keeper action"), Keeper->GetPrompt()->ResolveAction().ToString(), FString(TEXT("창고")));
		const UCapsuleComponent* Body = Keeper->FindComponentByClass<UCapsuleComponent>();
		TestTrue(TEXT("Body blocks the interaction trace"), Body && Body->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block);
	}

	// 출격 NPC도 같은 몸을 쓰며 이름표·안내는 그대로다.
	const APDMultiplayerNPC* Departure = World->SpawnActor<APDMultiplayerNPC>();
	if (TestNotNull(TEXT("Departure NPC spawns"), Departure))
	{
		TestEqual(TEXT("Departure NPC name tag"), Departure->GetPrompt()->ResolveName().ToString(), FString(TEXT("출격 NPC")));
		TestEqual(TEXT("Departure NPC keeps the talk action"), Departure->GetPrompt()->ResolveAction().ToString(), FString(TEXT("대화")));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceNPCTest, "PADO.UI.NPC.ServiceNPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDServiceNPCTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("Test world"), World)) return false;

	// 서비스 NPC 넷은 한 클래스이고 역할만 다르다. 이름표는 역할을 따른다.
	const TPair<EPDServiceNPCRole, const TCHAR*> Names[] = {
		{EPDServiceNPCRole::Blacksmith, TEXT("대장장이")},
		{EPDServiceNPCRole::Supplier, TEXT("보급상인")},
		{EPDServiceNPCRole::CoreSpecialist, TEXT("코어 전문가")},
		{EPDServiceNPCRole::FurnitureMerchant, TEXT("가구 상인")},
	};
	APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>();
	if (TestNotNull(TEXT("Service NPC spawns"), NPC))
	{
		for (const TPair<EPDServiceNPCRole, const TCHAR*>& Name : Names)
		{
			NPC->SetServiceRole(Name.Key);
			TestEqual(TEXT("Name tag follows the role"), NPC->GetPrompt()->ResolveName().ToString(), FString(Name.Value));
		}
		TestEqual(TEXT("Service NPC talks"), NPC->GetPrompt()->ResolveAction().ToString(), FString(TEXT("대화")));
	}

	// 역할별 탭: 대장장이 거래·제작·의뢰, 코어 전문가 의뢰·코어 제작·강화, 보급상인·가구 상인 거래.
	using Tabs = TArray<EPDServiceTab>;
	TestTrue(TEXT("Blacksmith tabs"), PDServiceNPCUI::GetTabs(EPDServiceNPCRole::Blacksmith) ==
		Tabs({EPDServiceTab::Trade, EPDServiceTab::Craft, EPDServiceTab::Quest}));
	TestTrue(TEXT("Core specialist tabs"), PDServiceNPCUI::GetTabs(EPDServiceNPCRole::CoreSpecialist) ==
		Tabs({EPDServiceTab::Quest, EPDServiceTab::CoreCraft, EPDServiceTab::Upgrade}));
	TestTrue(TEXT("Supplier tabs"), PDServiceNPCUI::GetTabs(EPDServiceNPCRole::Supplier) == Tabs({EPDServiceTab::Trade}));
	TestTrue(TEXT("Furniture tabs"), PDServiceNPCUI::GetTabs(EPDServiceNPCRole::FurnitureMerchant) == Tabs({EPDServiceTab::Trade}));

	// 탭 이름(ST_NPCTrade)과 의뢰 외 탭 설명(ST_NPC)은 문자열 표에 있다. 키가 빠지면 키 이름이 화면에 보인다.
	for (const TCHAR* Key : {TEXT("Tab.Craft"), TEXT("Tab.CoreCraft"), TEXT("Tab.Upgrade"), TEXT("Service.Pending")})
	{
		TestNotEqual(TEXT("Tab label exists"), UPDTradeViewModel::Text(Key).ToString(), FString(Key));
	}
	for (const TPair<EPDServiceNPCRole, const TCHAR*>& Name : Names)
	{
		for (const EPDServiceTab Tab : PDServiceNPCUI::GetTabs(Name.Key))
		{
			const TArray<const TCHAR*> Keys = PDServiceNPCUI::GetTabLineKeys(Name.Key, Tab);
			TestTrue(TEXT("Each non-quest tab has text"), Tab == EPDServiceTab::Quest ? Keys.IsEmpty() : Keys.Num() > 0);
			for (const TCHAR* Key : Keys)
			{
				TestNotEqual(TEXT("Tab text exists"), UPDInteractionPromptWidget::Text(Key).ToString(), FString(Key));
			}
		}
	}

	// 의뢰 탭이 있는 NPC는 BP 기본값에 의뢰 행을 가진다. 진행 저장 전이라 항상 수락 전이다.
	for (const TCHAR* Path : {TEXT("/Game/PADO/NPC/BP_BlacksmithNPC.BP_BlacksmithNPC_C"), TEXT("/Game/PADO/NPC/BP_CoreSpecialistNPC.BP_CoreSpecialistNPC_C")})
	{
		UClass* Class = LoadClass<APDServiceNPC>(nullptr, Path);
		const APDServiceNPC* Defaults = Class ? GetDefault<APDServiceNPC>(Class) : nullptr;
		FPDQuestSnapshot Quest;
		TestTrue(FString::Printf(TEXT("%s has a valid quest"), Path),
			Defaults && PDServiceNPCUI::MakeQuestSnapshot(*Defaults, Quest) && UPDQuestViewModel::IsValidSnapshot(Quest) && !Quest.bAccepted);
	}
	TestEqual(TEXT("Ready lock prompt"), UPDInteractionPromptWidget::Text(TEXT("Prompt.ReadyLocked")).ToString(),
		FString(TEXT("출격 준비 중 · 이용 불가")));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
