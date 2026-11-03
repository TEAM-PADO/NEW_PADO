#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class UImage;
class ULocalPlayer;
class UMaterialInstanceDynamic;
class UTextureRenderTarget2D;
class UUserWidget;
class FPDHUDContrastView;

/** Display-only sampler. Three 4x4 regions, at most 5 Hz; never reads GPU pixels on the CPU. */
class FPDHUDContrast
{
public:
	static TSharedPtr<FPDHUDContrast> Create(UUserWidget& HUD);
	~FPDHUDContrast();
	void Update(float DeltaSeconds);

private:
	FPDHUDContrast() = default;
	TWeakObjectPtr<UUserWidget> Owner;
	TWeakObjectPtr<ULocalPlayer> Player;
	TWeakObjectPtr<UImage> Images[3];
	TWeakObjectPtr<UMaterialInstanceDynamic> Materials[3];
	TStrongObjectPtr<UTextureRenderTarget2D> Samples[2];
	TSharedPtr<FPDHUDContrastView, ESPMode::ThreadSafe> View;
	float Elapsed = .2f;
	int32 Current = 0;
	bool bEnabled = true;
};
