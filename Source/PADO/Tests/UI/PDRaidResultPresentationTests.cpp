#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/Raid/PDRaidResultWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "Components/CanvasPanel.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "CommonTextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/Border.h"
#include "Animation/WidgetAnimation.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size); }
struct FResultMotionAccess : UPDRaidResultWidget { using UUserWidget::TickActionsAndAnimation; };

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidResultPresentationTimingTest, "PADO.UI.RaidResult.PresentationTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidResultPresentationTimingTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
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
	auto Class = UPDRaidResultWidget::GetPresentationClass();
	if (TestNotNull(TEXT("Authored result class"), Class.Get()))
	{
		auto* Widget = CreateWidget<UPDRaidResultWidget>(Instance, Class);
		Widget->AddToRoot();
		ON_SCOPE_EXIT { Widget->RemoveFromRoot(); };
		const auto Slate = Widget->TakeWidget();
		if (!TestNotNull(TEXT("Saved outcome timeline"), Widget->OutcomeSweep.Get()) ||
			!TestNotNull(TEXT("Saved details entrance timeline"), Widget->ResultReveal.Get()) ||
			!TestNotNull(TEXT("Saved details exit timeline"), Widget->ResultDismiss.Get())) return false;
		const auto Seek = [&](UWidgetAnimation* Animation, float Time)
		{
			Widget->FlushAnimations();
			Widget->SetAnimationCurrentTime(Animation, Time);
			(Widget->* &FResultMotionAccess::TickActionsAndAnimation)(0.f);
			Widget->FlushAnimations();
		};
		TestEqual(TEXT("Result uses the saved root instead of generating fixed panels"),Widget->GetRootWidget()->GetFName(),FName(TEXT("ResultHost")));
		const auto SavedFont=Widget->DetailsTitle->GetFont();
		auto EditedFont=SavedFont;EditedFont.Size=37;
		Widget->DetailsTitle->SetFont(EditedFont);
		const FSlateColor EditedColor(FLinearColor(.23f,.61f,.41f));Widget->SuccessTitleColor=EditedColor;
		Widget->DisplayedResult.RaidId=FGuid::NewGuid();Widget->DisplayedResult.bExtracted=true;
		Widget->DisplayedResult.SurvivalSeconds=125;Widget->DisplayedResult.bHasKillCount=true;Widget->DisplayedResult.KillCount=3;
		for(int32 Index=0;Index<25;++Index){auto& Item=Widget->DisplayedResult.ReturnedItems.AddDefaulted_GetRef();Item.ItemId=FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));Item.Quantity=3;}
		Widget->Setup(true,true,false);Widget->RefreshReturnedItems();
		TestEqual(TEXT("Data refresh preserves edited title font"),Widget->DetailsTitle->GetFont().Size,37.f);
		TestTrue(TEXT("Result state uses its editable success palette"),Widget->DetailsTitle->GetColorAndOpacity()==EditedColor);
		TestEqual(TEXT("All returned records are represented"),Widget->ReturnedGrid->GetChildrenCount(),25);
		TestTrue(TEXT("Actual survival and kill values reach the view"),Widget->DetailsStats->GetText().ToString().Contains(TEXT("02:05")) && Widget->DetailsStats->GetText().ToString().Contains(TEXT("3")));
		Widget->DetailsTitle->SetFont(SavedFont);Widget->SuccessTitleColor=Class->GetDefaultObject<UPDRaidResultWidget>()->SuccessTitleColor;
		for (bool bSuccess : {true, false})
		{
			Widget->Setup(bSuccess, true);
			Widget->DisplayedResult.bExtracted=bSuccess;Widget->RefreshReturnedItems();
			TestTrue(TEXT("Switching outcome refreshes the saved title palette"),Widget->DetailsTitle->GetColorAndOpacity()==(bSuccess?Widget->SuccessTitleColor:Widget->FailureTitleColor));
			TestTrue(TEXT("First response is the outcome banner"), Widget->bShowingTransition && Widget->TransitionRoot->IsVisible());
			TestFalse(TEXT("Card stays hidden during the brief transition"), Widget->DetailsRoot->IsVisible());
			Seek(Widget->OutcomeSweep,.08f);
			const float EarlyScale=Widget->TransitionBars[0]->GetRenderTransform().Scale.X;
			Seek(Widget->OutcomeSweep,.32f);
			TestTrue(TEXT("The saved timeline animates the band width"),Widget->TransitionBars[0]->GetRenderTransform().Scale.X>EarlyScale+.1f);
			PDInventoryControlsTests::Capture(Slate,bSuccess?TEXT("Result-Success-Banner.png"):TEXT("Result-Failure-Banner.png"),FVector2D(1920,1080));
			Widget->HandleContinue();
			TestFalse(TEXT("Input cannot confirm through the transition"), Widget->bResultConfirmed);
			const float Duration = Widget->OutcomeDuration();
			Widget->AdvanceOutcomeTransition(Duration * .75f);
			TestTrue(TEXT("Banner stays until its authored duration"), Widget->bShowingTransition);
			Widget->AdvanceOutcomeTransition(Duration * .25f + .01f);
			TestTrue(TEXT("The authored transition ends at the confirmation card"), !Widget->bShowingTransition && Widget->DetailsRoot->IsVisible());
			Seek(Widget->ResultReveal,.08f);
			const float EarlyOpacity=Widget->DetailsRoot->GetRenderOpacity();
			Seek(Widget->ResultReveal,.249f);
			TestTrue(TEXT("The saved timeline fades in the statistics page"),Widget->DetailsRoot->GetRenderOpacity()>EarlyOpacity+.1f);
			PDInventoryControlsTests::Capture(Slate,bSuccess?TEXT("Result-Success-Details.png"):TEXT("Result-Failure-Details.png"),FVector2D(1920,1080));
			const auto* Backdrop=CastChecked<UBorder>(Widget->GetWidgetFromName(TEXT("DetailsBackdrop")));
			TestTrue(TEXT("The result backdrop covers the full viewport"),Backdrop->GetCachedGeometry().GetLocalSize().Equals(FVector2D(1920,1080),1.f) && Backdrop->GetBrushColor().A==1.f);
			TestEqual(TEXT("The dedicated statistics column receives actual kills"),CastChecked<UCommonTextBlock>(Widget->GetWidgetFromName(TEXT("ResultKillValue")))->GetText().ToString(),FString(TEXT("3")));
			TestTrue(TEXT("Resolved party can explicitly confirm return"), Widget->DetailsContinue && Widget->DetailsContinue->GetIsEnabled());
			Widget->AdvanceOutcomeTransition(20.f);
			TestFalse(TEXT("Card never auto-confirms or auto-closes"), Widget->bResultConfirmed || Widget->bClosing);
			Widget->HandleContinue();
			TestTrue(TEXT("Confirmation remains visible while party is waiting"), Widget->bResultConfirmed && !Widget->bClosing);
			Widget->HandleContinue();
			TestFalse(TEXT("Duplicate confirm does not start a second close"), Widget->bClosing);
		}
		Widget->Setup(false, false);
		Widget->AdvanceOutcomeTransition(Widget->OutcomeDuration() + .01f);
		Widget->HandleContinue();
		TestTrue(TEXT("Failure with teammates still follows the spectating close"), Widget->bResultConfirmed && Widget->bClosing);
		Widget->SetupForStation(true);
		TestFalse(TEXT("Station fallback does not replay the transition"), Widget->bShowingTransition);
		Widget->SetupForLoading(true);
		TestTrue(TEXT("Existing loading surface remains available"),Widget->LoadingRoot && Widget->LoadingRoot->IsVisible());
		TestFalse(TEXT("Loading does not display a duplicate details surface"),Widget->DetailsRoot->IsVisible());
	}
	return true;
}
#endif
