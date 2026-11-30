// Copyright PADO. All Rights Reserved.

#include "Settings/PDGameEngine.h"

#include "Brushes/SlateColorBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Layout/ArrangedChildren.h"
#include "Rendering/DrawElements.h"
#include "Settings/PDDisplayResolution.h"
#include "Slate/SceneViewport.h"
#include "UnrealEngine.h"

namespace
{
	// The window registers its content during movie handoff. The layout exposes the scene's
	// render target for that handoff while its child remains the sole input viewport.
	class FPDLayoutViewport final : public ISlateViewport
	{
	public:
		explicit FPDLayoutViewport(const TSharedRef<FSceneViewport>& InScene) : Scene(InScene) {}
		virtual FIntPoint GetSize() const override
		{
			const TSharedPtr<FSceneViewport> Pinned = Scene.Pin();
			return Pinned ? Pinned->GetSize() : FIntPoint::ZeroValue;
		}
		virtual FSlateShaderResource* GetViewportRenderTargetTexture() const override
		{
			const TSharedPtr<FSceneViewport> Pinned = Scene.Pin();
			return Pinned ? Pinned->GetViewportRenderTargetTexture() : nullptr;
		}
		virtual bool RequiresVsync() const override
		{
			const TSharedPtr<FSceneViewport> Pinned = Scene.Pin();
			return Pinned && Pinned->RequiresVsync();
		}
		virtual bool UseSeparateRenderTarget() const override { return true; }
		virtual TWeakPtr<SWidget> GetWidget() override
		{
			const TSharedPtr<FSceneViewport> Pinned = Scene.Pin();
			return Pinned ? Pinned->GetWidget() : TWeakPtr<SWidget>();
		}
	private:
		TWeakPtr<FSceneViewport> Scene;
	};

	class SPDFixedAspectViewport : public SViewport
	{
	public:
		SLATE_BEGIN_ARGS(SPDFixedAspectViewport) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const TSharedRef<SViewport>& Viewport, const TSharedRef<FSceneViewport>& Scene)
		{
			SViewport::Construct(SViewport::FArguments().RenderDirectlyToWindow(true));
			SetVisibility(EVisibility::SelfHitTestInvisible);
			LayoutViewport = MakeShared<FPDLayoutViewport>(Scene);
			SetViewportInterface(LayoutViewport.ToSharedRef());
			SetContent(Viewport);
		}

		virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Arranged) const override
		{
			const TSharedRef<SWidget>& Child = ChildSlot.GetWidget();
			const FVector2D Size = GetViewportSize(Geometry);
			const FVector2D Position = (Geometry.GetLocalSize() - Size) * 0.5;
			if (Size.X > 0 && Size.Y > 0)
			{
				Arranged.AddWidget(Child->GetVisibility(), Geometry.MakeChild(Child, Size, FSlateLayoutTransform(Position)));
			}
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
			FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
		{
			if (GetViewportSize(Geometry) != Geometry.GetLocalSize())
			{
				static const FSlateColorBrush Black(FLinearColor::Black);
				FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(), &Black, ESlateDrawEffect::None, Black.GetTint(Style));
				++Layer;
			}
			return SCompoundWidget::OnPaint(Args, Geometry, CullingRect, Elements, Layer, Style, bParentEnabled);
		}

	private:
		TSharedPtr<FPDLayoutViewport> LayoutViewport;

		static FVector2D GetViewportSize(const FGeometry& Geometry)
		{
			const FVector2D Pixels = Geometry.GetDrawSize();
			const FIntPoint Bounds(FMath::RoundToInt(Pixels.X), FMath::RoundToInt(Pixels.Y));
			const FIntPoint Fitted = PDDisplayResolution::FitViewport(Bounds);
			return Fitted == Bounds ? Geometry.GetLocalSize() : FVector2D(Fitted) / Geometry.Scale;
		}
	};
}

void UPDGameEngine::Init(IEngineLoop* InEngineLoop)
{
	Super::Init(InEngineLoop);
	if (SceneViewport && GameViewportWidget)
	{
		// The movie player restores GameViewportWidget as window content. Keep the outer layout there
		// while the existing inner viewport owns the scene, Slate input, and game layers.
		SceneViewportWidget = GameViewportWidget;
		GameViewportWidget = SNew(SPDFixedAspectViewport, SceneViewportWidget.ToSharedRef(), SceneViewport.ToSharedRef());
		if (const TSharedPtr<SWindow> Window = GameViewportWindow.Pin(); Window && Window->GetContent() == SceneViewportWidget)
		{
			Window->SetContent(GameViewportWidget.ToSharedRef());
		}
		FViewport::ViewportResizedEvent.RemoveAll(this);
		FViewport::ViewportResizedEvent.AddUObject(this, &ThisClass::HandleViewportResized);
	}
}

TSharedRef<SViewport> UPDGameEngine::CreateGameViewportWidget()
{
	// Startup preloads the saved window dimensions before the game settings object can validate them.
	const EWindowMode::Type Mode = GSystemResolution.WindowMode;
	const FIntPoint StartupResolution(GSystemResolution.ResX, GSystemResolution.ResY);
	if (Mode != EWindowMode::WindowedFullscreen && !PDDisplayResolution::Is16By9(StartupResolution))
	{
		const FIntPoint Desktop = GetGameUserSettings()->GetDesktopResolution();
		const TArray<FIntPoint> Options = PDDisplayResolution::GetOptions(Mode, Desktop, GSystemResolution.MonitorIndex);
		const FIntPoint Resolution = PDDisplayResolution::Resolve(Mode, StartupResolution, Desktop, Options);
		UGameUserSettings::RequestResolutionChange(Resolution.X, Resolution.Y, Mode, false, GSystemResolution.MonitorIndex);
		IConsoleManager::Get().CallAllConsoleVariableSinks();
	}

	TSharedRef<SViewport> Viewport = Super::CreateGameViewportWidget();
	// Slate needs a composited viewport to position the scene and all of its UI inside the window.
	Viewport->SetRenderDirectlyToWindow(false);
	Viewport->SetClipping(EWidgetClipping::ClipToBoundsAlways);
	return Viewport;
}

TSharedPtr<SViewport> UPDGameEngine::GetGameViewportWidget() const
{
	return SceneViewportWidget ? SceneViewportWidget : Super::GetGameViewportWidget();
}

void UPDGameEngine::Tick(float DeltaSeconds, bool bIdleMode)
{
	// Restore the inner input viewport after the engine registers the outer layout during movie handoff.
	if (SceneViewportWidget && FSlateApplication::IsInitialized())
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		if (Slate.GetGameViewport() == GameViewportWidget)
		{
			Slate.RegisterGameViewport(SceneViewportWidget.ToSharedRef());
			Slate.SetAllUserFocusToGameViewport(EFocusCause::SetDirectly);
		}
	}
	Super::Tick(DeltaSeconds, bIdleMode);
}

void UPDGameEngine::HandleViewportResized(FViewport* Viewport, uint32 Unused)
{
	const TSharedPtr<SWindow> Window = GameViewportWindow.Pin();
	if (!Window || !Viewport || Viewport != SceneViewport.Get() || Window->GetWindowMode() != EWindowMode::Windowed) return;

	// Save ordinary window drags, but do not feed the fitted size of an OS-snapped window back into ResizeFrame.
	const FVector2D WindowSize = Window->GetViewportSize();
	const FIntPoint Pixels(FMath::RoundToInt(WindowSize.X), FMath::RoundToInt(WindowSize.Y));
	if (Viewport->GetSizeXY() == Pixels && PDDisplayResolution::Is16By9(Pixels))
	{
		Super::OnViewportResized(Viewport, Unused);
	}
}
