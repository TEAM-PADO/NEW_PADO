#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "UI/Enum/PDUILayer.h"
#include "PDPrimaryLayoutWidget.generated.h"

class UCommonActivatableWidget;
class UCommonActivatableWidgetStack;

/** Root widget of a local player's UI; owns one activatable widget stack per layer. */
UCLASS(Abstract)
class PADO_API UPDPrimaryLayoutWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	/** Creates a widget of the class on top of the layer's stack. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI", meta = (DeterminesOutputType = "WidgetClass"))
	UCommonActivatableWidget* PushWidgetToLayer(EPDUILayer Layer, TSubclassOf<UCommonActivatableWidget> WidgetClass);

	/** Removes the widget from whichever layer holds it. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	void RemoveWidget(UCommonActivatableWidget* Widget);

	UFUNCTION(BlueprintPure, Category = "PADO|UI")
	UCommonActivatableWidgetStack* GetLayerStack(EPDUILayer Layer) const;

protected:
	virtual void NativeOnInitialized() override;

private:
	/** CommonUI keeps the last screen's input config when every screen closes, so restore game input ourselves. */
	void HandleDisplayedWidgetChanged(UCommonActivatableWidget* DisplayedWidget);

	TArray<UCommonActivatableWidgetStack*, TInlineAllocator<4>> GetLayerStacks() const;

	/** True while any layer shows a screen; game input is restored only when this turns false. */
	bool bAnyLayerDisplayed = false;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonActivatableWidgetStack> HUDLayer;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonActivatableWidgetStack> GameMenuLayer;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonActivatableWidgetStack> MenuLayer;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonActivatableWidgetStack> ModalLayer;
};
