#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "UI/FrontEnd/Struct/PDFrontEndTypes.h"
#include "PDFrontEndWidget.generated.h"

class UPDFrontEndViewModel;
class UPDButtonBase;
class UVerticalBox;
class UEditableTextBox;
class UCommonTextBlock;

/** Default frontend composition. Override WBP events/layout without changing request handling. */
UCLASS(Blueprintable)
class PADO_API UPDFrontEndWidget : public UPDActivatableWidget
{
	GENERATED_BODY()
public:
	UPDFrontEndWidget(const FObjectInitializer& Initializer);
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") TSubclassOf<UPDFrontEndViewModel> ViewModelClass;
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") TSubclassOf<UPDButtonBase> ButtonClass;
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") TSubclassOf<UCommonActivatableWidget> SettingsClass;
	UPROPERTY(BlueprintReadOnly, Transient, Category="PADO|FrontEnd") TObjectPtr<UPDFrontEndViewModel> ViewModel;
	UFUNCTION(BlueprintCallable) void ShowMainMenu();
	UFUNCTION(BlueprintCallable) void ShowStartGame();
	UFUNCTION(BlueprintCallable) void ShowJoinGame();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	/** A redesigned WBP can implement its own view and call the same viewmodel. */
	UFUNCTION(BlueprintImplementableEvent) void OnPresentationChanged();
private:
	void Render();
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
	UPDButtonBase* AddButton(UVerticalBox* Parent, FText Label, TFunction<void()> Action, bool bEnabled=true);
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bTitle=false);
	UEditableTextBox* AddInput(UVerticalBox* Parent, const TCHAR* LabelKey, bool bPassword=false);
	void Submit(EPDFrontEndOperation Operation);
	void ConfirmDelete();
	void OpenSettings();
	void Query(EPDFrontEndOperation Operation);
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Content;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> StatusArea;
	UPROPERTY(Transient) TObjectPtr<class UBorder> WindowBorder;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> WindowSize;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> FocusButton;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> RoomName;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> Password;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> Address;
	FName Page = TEXT("Main");
	int32 SelectedSlot = 0;
	FString SelectedSession;
	bool bFriendsOnly = false;
	FString DraftRoomName;
	FString DraftPassword;
	FString DraftAddress;
	void RememberInputs();
};
