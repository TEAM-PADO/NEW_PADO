#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Blueprint/UserWidget.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAccentMotion.h"
#include "UI/NPC/Enum/PDQuestMarker.h"
#include "Widgets/SWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestItemFeedbackTest, "PADO.UI.Station.QuestItemFeedback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDQuestItemFeedbackTest::RunTest(const FString&)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	ON_SCOPE_EXIT
	{
		UWorld* World = Instance->GetWorld();
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	for (const TCHAR* Name : {TEXT("Navigation"), TEXT("Trader")})
	{
		const FString Path = FString::Printf(TEXT("/Game/PADO/UI/Station/Controls/WBP_Station%s.WBP_Station%s_C"), Name, Name);
		UClass* Class = LoadClass<UPDButtonBase>(nullptr, *Path);
		if (!TestNotNull(TEXT("Authored notification control"), Class)) return false;
		auto* Button = CreateWidget<UPDButtonBase>(Instance, Class);
		if (!TestNotNull(TEXT("Control instance"), Button)) return false;
		const auto Slate = Button->TakeWidget();
		Slate->SlatePrepass(1.f);
		const FVector2D OriginalSize = Slate->GetDesiredSize();
		const FText OriginalTip = FText::FromString(TEXT("Original control hint"));
		Button->SetToolTipText(OriginalTip);
		auto* Image = Cast<UImage>(Button->GetWidgetFromName(TEXT("FX_QuestNotification")));
		if (!TestNotNull(TEXT("Notification image is authored in the shared WBP"), Image)) return false;
		TestEqual(TEXT("No initial notification"), Image->GetVisibility(), ESlateVisibility::Collapsed);
		Button->SetQuestNotification(EPDQuestMarker::Available);
		TestEqual(TEXT("Notification never captures input"), Image->GetVisibility(), ESlateVisibility::HitTestInvisible);
		auto* Material = Image->GetDynamicMaterial();
		if (!TestNotNull(TEXT("Notification material"), Material)) return false;
		TestEqual(TEXT("Available uses the dot"), Material->K2_GetScalarParameterValue(TEXT("Ready")), 0.f);
		Button->SetQuestNotification(EPDQuestMarker::Ready);
		TestEqual(TEXT("Ready uses the checked ring"), Material->K2_GetScalarParameterValue(TEXT("Ready")), 1.f);
		Slate->SlatePrepass(1.f);
		TestTrue(TEXT("Quest state never changes control layout"), FVector2D(Slate->GetDesiredSize()).Equals(OriginalSize));
		Button->SetQuestNotification(EPDQuestMarker::None);
		TestEqual(TEXT("Accept/submit can clear the notification"), Image->GetVisibility(), ESlateVisibility::Collapsed);
		TestTrue(TEXT("Original tooltip is restored"), Button->GetToolTipText().EqualTo(OriginalTip));
	}
	UClass* RecipeClass = LoadClass<UPDButtonBase>(nullptr,
		TEXT("/Game/PADO/UI/NPC/WBP_NPCCraftRecipe_Station.WBP_NPCCraftRecipe_Station_C"));
	if (!TestNotNull(TEXT("Authored recipe card"), RecipeClass)) return false;
	auto* Recipe = CreateWidget<UPDButtonBase>(Instance, RecipeClass);
	Recipe->TakeWidget();
	auto* Border = Cast<UImage>(Recipe->GetWidgetFromName(TEXT("FX_Interaction")));
	if (!TestNotNull(TEXT("Recipe uses perimeter feedback"), Border)) return false;
	FPDUIAccentMotion Motion;
	ON_SCOPE_EXIT { Motion.Reset(*Recipe); };
	Motion.SetItemState(*Recipe, true, false, false);
	Motion.Advance(*Recipe, 1.f);
	auto* Material = Border->GetDynamicMaterial();
	if (!TestNotNull(TEXT("Perimeter material"), Material)) return false;
	TestEqual(TEXT("Selection stays visible without hover"), Material->K2_GetScalarParameterValue(TEXT("Selected")), 1.f);
	TestEqual(TEXT("Selection is distinct from hover/focus"), Material->K2_GetScalarParameterValue(TEXT("Attention")), 0.f);
	Motion.SetItemState(*Recipe, false, true, false);
	Motion.Advance(*Recipe, 1.f);
	TestEqual(TEXT("Hover does not select an item"), Material->K2_GetScalarParameterValue(TEXT("Selected")), 0.f);
	TestEqual(TEXT("Hover/focus enables the travelling highlight"), Material->K2_GetScalarParameterValue(TEXT("Attention")), 1.f);
	Motion.SetItemState(*Recipe, false, false, false);
	Motion.Advance(*Recipe, 1.f);
	TestEqual(TEXT("Idle cards stop drawing the effect"), Border->GetVisibility(), ESlateVisibility::Collapsed);
	return true;
}
#endif
