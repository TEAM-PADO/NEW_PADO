// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/GameEngine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Settings/PDGameEngine.h"
#include "Slate/SceneViewport.h"
#include "Slate/SGameLayerManager.h"

namespace
{
	const FIntPoint NonStandardWindow(960, 640);
	const FIntPoint ExpectedViewport(960, 540);

	class FPDWaitForAspectViewport final : public IAutomationLatentCommand
	{
	public:
		FPDWaitForAspectViewport(FAutomationTestBase& InTest, UPDGameEngine& InEngine, const FVector2D OriginalSize)
			: Test(InTest), Engine(InEngine), OriginalWindowSize(OriginalSize), Deadline(FPlatformTime::Seconds() + 10.) {}

		virtual bool Update() override
		{
			const TSharedPtr<SWindow> Window = Engine.GameViewportWindow.Pin();
			const TSharedPtr<SViewport> SceneWidget = Engine.GetGameViewportWidget();
			if (!Window || !Engine.SceneViewport || !SceneWidget || !Engine.GameViewport)
			{
				Test.AddError(TEXT("The standalone game viewport closed during the test."));
				return true;
			}
			const TSharedPtr<IGameLayerManager> Layers = Engine.GameViewport->GetGameLayerManager();
			const FVector2D WindowSize = Window->GetClientSizeInScreen();
			const FGeometry SceneGeometry = SceneWidget->GetTickSpaceGeometry();
			const FGeometry UIGeometry = Layers ? Layers->GetViewportWidgetHostGeometry() : FGeometry();
			const FVector2D WindowOrigin = Window->GetPositionInScreen();
			const FVector2D ExpectedWindowSize(NonStandardWindow);
			const FVector2D ExpectedSize(ExpectedViewport);
			const bool bWindowRetained = WindowSize.Equals(ExpectedWindowSize, 1.0);
			const bool bSceneFitted = Engine.SceneViewport->GetSizeXY() == ExpectedViewport && FVector2D(SceneGeometry.GetDrawSize()).Equals(ExpectedSize, 1.0);
			const bool bUIFitted = FVector2D(UIGeometry.GetDrawSize()).Equals(ExpectedSize, 1.0)
				&& FVector2D(UIGeometry.GetAbsolutePosition()).Equals(SceneGeometry.GetAbsolutePosition(), 1.0);
			if (!(bWindowRetained && bSceneFitted && bUIFitted) && FPlatformTime::Seconds() < Deadline) return false;

			Test.AddInfo(FString::Printf(TEXT("Window %s, scene %s, UI draw size %s"),
				*WindowSize.ToString(), *Engine.SceneViewport->GetSizeXY().ToString(), *FVector2D(UIGeometry.GetDrawSize()).ToString()));
			Test.TestTrue(TEXT("Fitting the viewport leaves the OS window at its requested size."), bWindowRetained);
			Test.TestTrue(TEXT("The scene renders at the 16:9 resolution inside the window."), bSceneFitted);
			Test.TestTrue(TEXT("The game UI occupies the same pixel bounds as the scene."), bUIFitted);
			Test.TestTrue(TEXT("The scene is vertically centered in the client area."),
				FMath::IsNearlyEqual(SceneGeometry.GetAbsolutePosition().Y - WindowOrigin.Y, 50.0, 1.0));
			Window->Resize(OriginalWindowSize);
			return true;
		}

	private:
		FAutomationTestBase& Test;
		UPDGameEngine& Engine;
		FVector2D OriginalWindowSize;
		double Deadline;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDisplayViewportTest, "PADO.UI.Settings.FixedAspect.StandaloneViewport",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPDDisplayViewportTest::RunTest(const FString& Parameters)
{
	auto* Engine = Cast<UPDGameEngine>(GEngine);
	if (!TestNotNull(TEXT("Standalone uses the PADO game engine."), Engine)) return false;
	const TSharedPtr<SWindow> Window = Engine->GameViewportWindow.Pin();
	if (!TestTrue(TEXT("Standalone has a game window to resize."), Window.IsValid())) return false;
	const FVector2D OriginalSize = Window->GetClientSizeInScreen();
	// Simulate a non-16:9 OS window without changing the monitor's display mode.
	Window->Resize(FVector2D(NonStandardWindow));
	ADD_LATENT_AUTOMATION_COMMAND(FPDWaitForAspectViewport(*this, *Engine, OriginalSize));
	return true;
}

#endif
