#pragma once

#include "CoreMinimal.h"
#include "Types/SlateEnums.h"
#include "UI/PDActivatableWidget.h"
#include "UI/FrontEnd/Struct/PDFrontEndTypes.h"
#include "PDFrontEndWidget.generated.h"

class UPDFrontEndViewModel;
class UPDButtonBase;
class UVerticalBox;
class UEditableTextBox;
class UCommonTextBlock;
class UWidgetSwitcher;
class UImage;

/** WBP_FrontEnd owns the six pages and row prototype. This class connects state and requests. */
UCLASS(Blueprintable)
class PADO_API UPDFrontEndWidget : public UPDActivatableWidget
{
	GENERATED_BODY()
public:
	UPDFrontEndWidget(const FObjectInitializer& Initializer);
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") TSubclassOf<UPDFrontEndViewModel> ViewModelClass;
	/** Compatibility property; authored buttons and SessionRowTemplate now select their own class/style. */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category="PADO|FrontEnd") TSubclassOf<UPDButtonBase> ButtonClass;
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") TSubclassOf<UCommonActivatableWidget> SettingsClass;
	UPROPERTY(BlueprintReadOnly, Transient, Category="PADO|FrontEnd") TObjectPtr<UPDFrontEndViewModel> ViewModel;
	UFUNCTION(BlueprintCallable) void ShowMainMenu();
	UFUNCTION(BlueprintCallable) void ShowStartGame();
	UFUNCTION(BlueprintCallable) void ShowJoinGame();
protected:
	/** 처음 보여 줄 페이지다. 메인 메뉴는 Main, 거점 NPC의 멀티플레이 창은 Multi를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") FName RootPage = TEXT("Main");
	/** 메인 메뉴 배경 이미지를 쓸지 여부다. 끄면 게임 화면 위에 어두운 막을 깐다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") bool bUseMenuBackground = true;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
	virtual void NativeDestruct() override;
	virtual bool HandleScreenBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	/** A redesigned WBP can implement its own view and call the same viewmodel. */
	UFUNCTION(BlueprintImplementableEvent) void OnPresentationChanged();
private:
	friend class FPDFrontEndMenuSelectionTest;
	friend class FPDFrontEndSessionSearchTest;
	friend class FPDFrontEndAuthoredViewTest;
	void Render();
	/** Optional named fields in the authored station-panel view; no save/session policy. */
	void RenderPresentation();
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
	void BindControls();
	void BindButton(FName Name, TFunction<void()> Action);
	UPDButtonBase* FindButton(FName Name) const;
	void SetButtonEnabled(FName Name, bool bEnabled);
	void ClearPasswords();
	void Submit(EPDFrontEndOperation Operation);
	void ConfirmDelete();
	/** 삭제 확인창이다. 첫 창을 확인하면 모든 데이터가 사라진다는 마지막 경고창을 띄우고, 그것까지 확인해야 삭제한다. */
	void ShowDeleteDialog(int32 DeleteIndex, bool bFinalWarning);
	void ShowTutorialDialog();
	void OpenSettings();
	void Query(EPDFrontEndOperation Operation);
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidgetSwitcher> Switcher_Pages;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Image_Background;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Image_InGameDim;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_SlotDetails;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_SlotOccupied;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_SlotEmpty;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_SlotTitle;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_SlotDescription;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_SlotLastSaved;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_MultiActions;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_PendingJoin;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_CreatePassword;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_JoinNormal;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_JoinRecovery;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_SessionEmpty;
	/** Hidden under Panel_Prototypes. Repeated rows copy its class, properties and slot. */
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UPDButtonBase> SessionRowTemplate;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UEditableTextBox> CreatePassword;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UEditableTextBox> JoinPassword;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> FocusButton;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UEditableTextBox> RoomName;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> Password;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UEditableTextBox> SessionSearch;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UVerticalBox> SessionResults;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> BoundButtons;
	bool bControlsBound = false;
	FName RenderedPage;
	bool bRenderedCleanup = false;
	FString DraftSessionSearch;
	UFUNCTION() void HandleSessionSearchChanged(const FText& Text);
	UFUNCTION() void HandleSessionSearchCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	void RenderSessionResults();
	FName Page = TEXT("Main");
	int32 SelectedSlot = 0;
	FString SelectedSession;
	bool bFriendsOnly = false;
	FString DraftRoomName;
	FString DraftPassword;
	void RememberInputs();
	void RenderSlots();
	void RenderMultiplayer();
	void Close();
};
