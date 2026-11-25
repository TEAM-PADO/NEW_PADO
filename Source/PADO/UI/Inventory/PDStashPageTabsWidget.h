// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUIChrome.h"
#include "UI/Common/PDUserWidget.h"
#include "PDStashPageTabsWidget.generated.h"

class UNamedSlot;
class UTextBlock;
class UEditableTextBox;
class UPDButtonBase;
DECLARE_MULTICAST_DELEGATE_OneParam(FPDStashSearchChanged, const FText& /*Query*/);

/** 인벤토리 창고 검색·정렬·빠른 보관을 WBP_StashControls에 연결한다. */
UCLASS(Blueprintable)
class PADO_API UPDStashPageTabsWidget : public UPDUserWidget
{
	GENERATED_BODY()
public:
	void ApplySharedAppearance() { SharedAppearance.Apply(*this); }
	void SetSearchEnabled(bool bEnabled);
	void SetSearchText(const FText& Text);
	void SetSearchCount(const FText& Text);
	void SetBulkStoreState(bool bVisible, bool bEnabled);
	bool IsSearchFocused() const;
	void SetGridContent(UWidget* Content);

	FPDStashSearchChanged OnSearchChanged;
	FSimpleMulticastDelegate OnSortRequested;
	FSimpleMulticastDelegate OnStoreAllRequested;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	FPDUIChromeBindings SharedAppearance;

	virtual void NativeOnInitialized() override;
	virtual void NativePreConstruct() override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> SearchRow;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UEditableTextBox> SearchBox;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> SearchCount;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPDButtonBase> SortButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPDButtonBase> StoreAllButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UNamedSlot> GridContent;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "PADO|Stash|Designer")
	bool bPreviewSearch = true;
#endif

private:
	UFUNCTION() void HandleSearchChanged(const FText& Text);
	void HandleSortClicked();
	void Apply();

	bool bSearchEnabled = false;
};
