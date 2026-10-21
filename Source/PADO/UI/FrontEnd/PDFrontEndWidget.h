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
	/** 처음 보여 줄 페이지다. 메인 메뉴는 Main, 거점 NPC의 멀티플레이 창은 Multi를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") FName RootPage = TEXT("Main");
	/** 메인 메뉴 배경 이미지를 쓸지 여부다. 끄면 게임 화면 위에 어두운 막을 깐다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|FrontEnd") bool bUseMenuBackground = true;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	/** A redesigned WBP can implement its own view and call the same viewmodel. */
	UFUNCTION(BlueprintImplementableEvent) void OnPresentationChanged();
private:
	friend class FPDFrontEndMenuSelectionTest;
	friend class FPDFrontEndSessionSearchTest;
	void Render();
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
	UPDButtonBase* AddButton(UVerticalBox* Parent, FText Label, TFunction<void()> Action, bool bEnabled=true);
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bTitle=false);
	UEditableTextBox* AddInput(UVerticalBox* Parent, const TCHAR* LabelKey, bool bPassword=false);
	void Submit(EPDFrontEndOperation Operation);
	void ConfirmDelete();
	/** 삭제 확인창이다. 첫 창을 확인하면 모든 데이터가 사라진다는 마지막 경고창을 띄우고, 그것까지 확인해야 삭제한다. */
	void ShowDeleteDialog(int32 DeleteIndex, bool bFinalWarning);
	void OpenSettings();
	void Query(EPDFrontEndOperation Operation);
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> Content;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> StatusArea;
	UPROPERTY(Transient) TObjectPtr<class UBorder> WindowBorder;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> WindowSize;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> FocusButton;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> RoomName;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> Password;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> SessionSearch;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> SessionResults;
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
