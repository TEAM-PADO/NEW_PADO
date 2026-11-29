// Copyright PADO. All Rights Reserved.

#pragma once

#include "Engine/GameEngine.h"
#include "PDGameEngine.generated.h"

/** Fits the standalone game viewport and its Slate layers inside the OS window. */
UCLASS()
class UPDGameEngine : public UGameEngine
{
	GENERATED_BODY()

public:
	virtual void Init(IEngineLoop* InEngineLoop) override;
	virtual void Tick(float DeltaSeconds, bool bIdleMode) override;
	virtual TSharedRef<SViewport> CreateGameViewportWidget() override;
	virtual TSharedPtr<SViewport> GetGameViewportWidget() const override;

private:
	void HandleViewportResized(FViewport* Viewport, uint32 Unused);
	TSharedPtr<SViewport> SceneViewportWidget;
};
