// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NPC/PDNPCPromptComponent.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"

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

#endif
