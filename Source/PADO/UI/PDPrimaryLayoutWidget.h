#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "UI/Enum/PDUILayer.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "PDPrimaryLayoutWidget.generated.h"

class UCommonActivatableWidget;
class UCommonActivatableWidgetStack;
class UPDServiceRequestSubsystem;
class USoundBase;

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
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	/** Local service feedback is presented by this view; references and volume belong to its WBP. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Audio") TObjectPtr<USoundBase> QuestAcceptSound;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Audio") TObjectPtr<USoundBase> QuestCompleteSound;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Audio", meta = (ClampMin = "0", ClampMax = "1")) float QuestSoundVolume = 0.f;

private:
	UFUNCTION() void HandleServiceFeedback(const FPDServiceResult& Result);
	TWeakObjectPtr<UPDServiceRequestSubsystem> ServiceRequests;
	TSet<TWeakObjectPtr<UCommonActivatableWidget>> SoundedWindows;
	/** CommonUI keeps the last screen's input config when every screen closes, so restore game input ourselves. */
	void HandleDisplayedWidgetChanged(UCommonActivatableWidget* DisplayedWidget);

	TArray<UCommonActivatableWidgetStack*, TInlineAllocator<5>> GetLayerStacks() const;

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
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonActivatableWidgetStack> OverlayLayer;
};
