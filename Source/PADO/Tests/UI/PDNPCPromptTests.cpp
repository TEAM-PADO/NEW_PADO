// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/CapsuleComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "NPC/PDMultiplayerNPC.h"
#include "NPC/PDNPCPromptComponent.h"
#include "NPC/PDServiceNPC.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Quest/PDQuestSnapshot.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/PDUISettings.h"

namespace PDNPCPromptTests
{
	/** 캠프 NPC 셋의 데이터 행과 BP다. 행은 `Plan/데이터/NPCs.csv`에서 가져온다. */
	struct FCampNPC
	{
		const TCHAR* Row;
		EPDServiceNPCRole Role;
		const TCHAR* BlueprintPath;
	};

	const FCampNPC CampNPCs[] = {
		{TEXT("NPC_Blacksmith"), EPDServiceNPCRole::Blacksmith, TEXT("/Game/PADO/NPC/BP_BlacksmithNPC.BP_BlacksmithNPC_C")},
		{TEXT("NPC_Supplier"), EPDServiceNPCRole::Supplier, TEXT("/Game/PADO/NPC/BP_SupplierNPC.BP_SupplierNPC_C")},
		{TEXT("NPC_CoreSpecialist"), EPDServiceNPCRole::CoreSpecialist, TEXT("/Game/PADO/NPC/BP_CoreSpecialistNPC.BP_CoreSpecialistNPC_C")},
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCPromptRulesTest, "PADO.UI.NPC.PromptRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDNPCPromptRulesTest::RunTest(const FString& Parameters)
{
	// "[E] 대화"는 실제 E 대상이고, 창이 닫혀 있고, 화면에 보일 때만 띄운다.
	TestTrue(TEXT("Shown for the interaction target"), UPDNPCPromptComponent::ShouldShow(true, false, true));
	TestFalse(TEXT("Hidden when another NPC is the target"), UPDNPCPromptComponent::ShouldShow(false, false, true));
	TestFalse(TEXT("Hidden while a window is open"), UPDNPCPromptComponent::ShouldShow(true, true, true));
	TestFalse(TEXT("Hidden when blocked or off screen"), UPDNPCPromptComponent::ShouldShow(true, false, false));

	// 이름표는 상호작용 대상이 아니어도 표시 거리 안이면 보인다.
	const float NameDistance = GetDefault<UPDUISettings>()->NPCNameTagDistance;
	TestTrue(TEXT("Name tag within range"), UPDNPCPromptComponent::ShouldShowName(NameDistance - 1.f, NameDistance, false, true));
	TestFalse(TEXT("Name tag hidden beyond range"), UPDNPCPromptComponent::ShouldShowName(NameDistance + 1.f, NameDistance, false, true));
	TestFalse(TEXT("Name tag hidden while a window is open"), UPDNPCPromptComponent::ShouldShowName(0.f, NameDistance, true, true));
	TestFalse(TEXT("Name tag hidden when blocked"), UPDNPCPromptComponent::ShouldShowName(0.f, NameDistance, false, false));

	// 안내 문구는 String Table에서 온다.
	TestEqual(TEXT("Key label"), UPDInteractionPromptWidget::Text(TEXT("Prompt.Key")).ToString(), FString(TEXT("[E]")));
	TestEqual(TEXT("Departure NPC name"), UPDInteractionPromptWidget::Text(TEXT("NPC.Departure.Name")).ToString(), FString(TEXT("출격 NPC")));
	for (const TCHAR* Key : {TEXT("Prompt.Pickup"), TEXT("Prompt.Open"), TEXT("Prompt.LootBoxName")})
	{
		FName TableId; FString EntryKey;
		TestTrue(TEXT("Loot prompt uses an existing string-table entry"), FTextInspector::GetTableIdAndKey(UPDInteractionPromptWidget::Text(Key), TableId, EntryKey));
		TestEqual(TEXT("Loot entry comes from ST_NPC"), TableId, UPDInteractionPromptWidget::GetTableId());
		TestEqual(TEXT("Loot entry preserves localization key"), EntryKey, FString(Key));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCampNPCDataTest, "PADO.UI.NPC.CampNPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCampNPCDataTest::RunTest(const FString& Parameters)
{
	using namespace PDNPCPromptTests;

	// 캠프 NPC는 데이터 표의 세 행이고, 각 BP가 자기 행을 고른다. 창고지기·가구 상인은 없다.
	const UDataTable* Table = GetDefault<UPDUISettings>()->LoadNPCDataTable();
	if (!TestNotNull(TEXT("NPC data table loads"), Table))
	{
		return false;
	}
	TestEqual(TEXT("Camp has three NPCs"), Table->GetRowNames().Num(), static_cast<int32>(UE_ARRAY_COUNT(CampNPCs)));
	for (const FCampNPC& Expected : CampNPCs)
	{
		const FPDNPCData* Row = Table->FindRow<FPDNPCData>(Expected.Row, TEXT("CampNPC"), false);
		if (!TestNotNull(FString::Printf(TEXT("%s row exists"), Expected.Row), Row))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s role"), Expected.Row), Row->Role == Expected.Role);
		TestFalse(FString::Printf(TEXT("%s has a name"), Expected.Row), Row->DisplayName.IsEmpty());
		TestTrue(FString::Printf(TEXT("%s offers a service"), Expected.Row), Row->Services.Num() > 0);

		UClass* Class = LoadClass<APDServiceNPC>(nullptr, Expected.BlueprintPath);
		const APDServiceNPC* Defaults = Class ? GetDefault<APDServiceNPC>(Class) : nullptr;
		TestTrue(FString::Printf(TEXT("%s blueprint uses its row"), Expected.BlueprintPath),
			Defaults && Defaults->GetDataHandle().RowName == FName(Expected.Row) && Defaults->GetData() != nullptr);
	}
	for (const TCHAR* Removed : {TEXT("/Game/PADO/NPC/BP_StashKeeperNPC.BP_StashKeeperNPC_C"), TEXT("/Game/PADO/NPC/BP_FurnitureMerchantNPC.BP_FurnitureMerchantNPC_C")})
	{
		TestNull(FString::Printf(TEXT("%s is removed"), Removed), FindObject<UClass>(nullptr, Removed));
		TestFalse(FString::Printf(TEXT("%s package is gone"), Removed), FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(Removed))));
	}

	// 출격 NPC는 메인 메뉴 방 참가가 생길 때까지 남는다. 같은 몸을 쓰며 이름표·안내는 그대로다.
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (TestNotNull(TEXT("Test world"), World))
	{
		const APDMultiplayerNPC* Departure = World->SpawnActor<APDMultiplayerNPC>();
		if (TestNotNull(TEXT("Departure NPC spawns"), Departure))
		{
			TestEqual(TEXT("Departure NPC name tag"), Departure->GetPrompt()->ResolveName().ToString(), FString(TEXT("출격 NPC")));
			TestEqual(TEXT("Departure NPC keeps the talk action"), Departure->GetPrompt()->ResolveAction().ToString(), FString(TEXT("대화")));
			const UCapsuleComponent* Body = Departure->FindComponentByClass<UCapsuleComponent>();
			TestTrue(TEXT("Body blocks the interaction trace"), Body && Body->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block);
		}
		PDTestWorldUtils::DestroyTestWorld(World);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCNameTagInitializationTest, "PADO.UI.NPC.NameTagInitialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDNPCNameTagInitializationTest::RunTest(const FString& Parameters)
{
	const UDataTable* Table = GetDefault<UPDUISettings>()->LoadNPCDataTable();
	if (!TestNotNull(TEXT("NPC data table loads"), Table)) return false;

	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("Test world"), World)) return false;

	TArray<APDServiceNPC*> NPCs;
	for (const PDNPCPromptTests::FCampNPC& Expected : PDNPCPromptTests::CampNPCs)
	{
		APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>();
		if (!TestNotNull(TEXT("Service NPC spawns"), NPC)) continue;
		NPC->SetData(Table, Expected.Row);
		// 맵에서 읽은 이름이 누락 표시로 남은 상황이다. 생성 스크립트를 다시 실행하지 않는다.
		NPC->GetPrompt()->DisplayName = FText::FromString(TEXT("<MISSING STRING TABLE ENTRY>"));
		NPCs.Add(NPC);
	}

	World->InitializeActorsForPlay(FURL());
	const TCHAR* ExpectedNames[] = {TEXT("브루노 · 대장장이"), TEXT("리비아 · 보급상인"), TEXT("엘리오 박사 · 코어 전문가")};
	TestEqual(TEXT("All three NPCs spawned"), NPCs.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedNames)));
	for (int32 Index = 0; Index < NPCs.Num(); ++Index)
	{
		const APDServiceNPC* NPC = NPCs[Index];
		TestFalse(TEXT("Name is repaired before BeginPlay creates the widget"), NPC->HasActorBegunPlay());
		TestEqual(TEXT("Stored name is rebuilt from the NPC row"), NPC->GetPrompt()->DisplayName.ToString(), FString(ExpectedNames[Index]));
		TestEqual(TEXT("Prompt resolves the repaired name"), NPC->GetPrompt()->ResolveName().ToString(), FString(ExpectedNames[Index]));
		TestEqual(TEXT("Role key is preserved"), NPC->GetPrompt()->NameKey, FString(APDServiceNPC::GetRoleNameKey(NPC->GetServiceRole())));
		TestEqual(TEXT("Talk prompt is preserved"), NPC->GetPrompt()->ResolveAction().ToString(), FString(TEXT("대화")));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceNPCTest, "PADO.UI.NPC.ServiceNPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDServiceNPCTest::RunTest(const FString& Parameters)
{
	using namespace PDNPCPromptTests;

	// 이름표는 "{이름} · {역할}"이다. 이름이 없으면 역할만 보인다.
	FPDNPCData Sample;
	Sample.Role = EPDServiceNPCRole::Supplier;
	Sample.DisplayName = FText::FromString(TEXT("테스트"));
	TestEqual(TEXT("Name tag format"), APDServiceNPC::MakeNameTag(Sample).ToString(), FString(TEXT("테스트 · 보급상인")));
	Sample.DisplayName = FText::GetEmpty();
	TestEqual(TEXT("Name tag without a name"), APDServiceNPC::MakeNameTag(Sample).ToString(), FString(TEXT("보급상인")));

	// 탭은 데이터의 서비스 순서를 따르고, 맡은 의뢰가 있으면 의뢰 탭이 끝에 붙는다. 구매·판매는 거래 탭 하나다.
	using Tabs = TArray<EPDServiceTab>;
	FPDNPCData Craft;
	Craft.Services = {EPDNPCService::Craft};
	Craft.Quests = {TEXT("Quest_Any")};
	TestTrue(TEXT("Craft + quests"), PDServiceNPCUI::GetTabs(Craft) == Tabs({EPDServiceTab::Craft, EPDServiceTab::Quest}));
	FPDNPCData Trade;
	Trade.Services = {EPDNPCService::Buy, EPDNPCService::Sell};
	TestTrue(TEXT("Buy and sell share the trade tab"), PDServiceNPCUI::GetTabs(Trade) == Tabs({EPDServiceTab::Trade}));
	FPDNPCData Core;
	Core.Services = {EPDNPCService::CoreCraft, EPDNPCService::Research};
	Core.Quests = {TEXT("Quest_Any")};
	TestTrue(TEXT("Core craft, research, quests"), PDServiceNPCUI::GetTabs(Core) == Tabs({EPDServiceTab::CoreCraft, EPDServiceTab::Upgrade, EPDServiceTab::Quest}));

	// 탭 이름(ST_NPCTrade)과 의뢰 외 탭 설명(ST_NPC)은 문자열 표에 있다. 키가 빠지면 키 이름이 화면에 보인다.
	for (const TCHAR* Key : {TEXT("Tab.Craft"), TEXT("Tab.CoreCraft"), TEXT("Tab.Upgrade"), TEXT("Service.Pending")})
	{
		TestNotEqual(TEXT("Tab label exists"), UPDTradeViewModel::Text(Key).ToString(), FString(Key));
	}
	TestEqual(TEXT("Research tab label"), UPDTradeViewModel::Text(TEXT("Tab.Upgrade")).ToString(), FString(TEXT("복제 패턴 강화")));

	// 실제 캠프 NPC: 행을 고르면 이름표가 따라가고, 서비스 탭마다 설명이 있다.
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	const UDataTable* Table = GetDefault<UPDUISettings>()->LoadNPCDataTable();
	APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>();
	if (TestNotNull(TEXT("Service NPC spawns"), NPC) && TestNotNull(TEXT("NPC data table loads"), Table))
	{
		for (const FCampNPC& Expected : CampNPCs)
		{
			NPC->SetData(Table, Expected.Row);
			const FPDNPCData* Row = NPC->GetData();
			if (!TestNotNull(FString::Printf(TEXT("%s row"), Expected.Row), Row))
			{
				continue;
			}
			TestEqual(TEXT("Name tag follows the row"), NPC->GetPrompt()->ResolveName().ToString(), APDServiceNPC::MakeNameTag(*Row).ToString());
			TestTrue(TEXT("Role follows the row"), NPC->GetServiceRole() == Expected.Role);
			for (const EPDServiceTab Tab : PDServiceNPCUI::GetTabs(*NPC))
			{
				const TArray<const TCHAR*> Keys = PDServiceNPCUI::GetTabLineKeys(Expected.Role, Tab);
				TestTrue(TEXT("Each non-quest tab has text"), Tab == EPDServiceTab::Quest ? Keys.IsEmpty() : Keys.Num() > 0);
				for (const TCHAR* Key : Keys)
				{
					TestNotEqual(TEXT("Tab text exists"), UPDInteractionPromptWidget::Text(Key).ToString(), FString(Key));
				}
			}
		}
		TestEqual(TEXT("Service NPC talks"), NPC->GetPrompt()->ResolveAction().ToString(), FString(TEXT("대화")));
	}

	// 대장장이·코어 전문가의 첫 의뢰는 의뢰 표에 있다. 진행 저장 전이라 항상 수락 전이다.
	for (const FCampNPC& Expected : {CampNPCs[0], CampNPCs[2]})
	{
		UClass* Class = LoadClass<APDServiceNPC>(nullptr, Expected.BlueprintPath);
		const APDServiceNPC* Defaults = Class ? GetDefault<APDServiceNPC>(Class) : nullptr;
		FPDQuestSnapshot Quest;
		TestTrue(FString::Printf(TEXT("%s has a valid first quest"), Expected.Row),
			Defaults && PDServiceNPCUI::MakeQuestSnapshot(*Defaults, Quest) && UPDQuestViewModel::IsValidSnapshot(Quest) && !Quest.bAccepted);
	}
	// 대화 화면 인사: 캠프 NPC마다 자기 인사가 있고, 행이 없으면 공통 인사다.
	if (NPC && Table)
	{
		const FString Default = UPDInteractionPromptWidget::Text(TEXT("Greeting.Default")).ToString();
		TestFalse(TEXT("Default greeting exists"), Default.IsEmpty() || Default.Contains(TEXT("MISSING")));
		for (const FCampNPC& Expected : CampNPCs)
		{
			NPC->SetData(Table, Expected.Row);
			const FString Greeting = PDServiceNPCUI::GetGreeting(*NPC).ToString();
			TestTrue(FString::Printf(TEXT("%s has its own greeting"), Expected.Row), !Greeting.IsEmpty() && Greeting != Default);
		}
		NPC->SetData(nullptr, NAME_None);
		TestEqual(TEXT("NPC without data uses the default greeting"), PDServiceNPCUI::GetGreeting(*NPC).ToString(), Default);
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
