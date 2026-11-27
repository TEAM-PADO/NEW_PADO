#pragma once

#include "Character/Struct/PDClothingSelection.h"
#include "UI/PDActivatableWidget.h"
#include "PDStationOutfitWidget.generated.h"

class UPDClothingMaterialComponent;
class UPDButtonBase;
class ACameraActor;

/** Connects the authored station outfit screen to local preview and profile saving. */
UCLASS(Blueprintable)
class PADO_API UPDStationOutfitWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	explicit UPDStationOutfitWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;

private:
	friend class FPDStationOutfitSaveResultTest;

	UPDClothingMaterialComponent* GetClothing() const;
	void BuildSwatches();
	void RefreshSelection();
	void StartPreviewCamera();
	void FramePreview(FName Part);
	void StopPreview();

	UFUNCTION()
	void HandleSaveResult(FName Request, bool bSuccess, const FString& Reason);

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Station")
	TSubclassOf<UPDButtonBase> SwatchClass;

	struct FSwatch
	{
		TWeakObjectPtr<UPDButtonBase> Button;
		FName FPDClothingSelection::* Field;
		FName Id;
		bool bRepresentsDefault = false;
	};
	TArray<FSwatch> Swatches;
	FPDClothingSelection Selection;
	TWeakObjectPtr<ACameraActor> PreviewCamera;
	TWeakObjectPtr<AActor> PreviousViewTarget;
	TWeakObjectPtr<UWidget> HomeHUD;
	ESlateVisibility HomeHUDVisibility = ESlateVisibility::Visible;
	FName PreviewPart;
	bool bSaving = false;
	bool bSaveConfirmed = false;
};
