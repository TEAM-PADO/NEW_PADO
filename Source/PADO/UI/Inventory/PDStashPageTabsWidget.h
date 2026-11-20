// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "InputCoreTypes.h"
#include "UI/Common/PDUIChrome.h"
#include "UI/Common/PDUserWidget.h"
#include "PDStashPageTabsWidget.generated.h"

class UHorizontalBox;
class UNamedSlot;
class UTextBlock;
class UEditableTextBox;
class UPDButtonBase;
class UPDInputKeyWidget;
class UPDInventoryComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FPDStashPageChosen, int32 /*Page*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDStashSearchChanged, const FText& /*Query*/);

/** WBP 안의 탭 원형. 숫자와 선택 상태만 바꾸고 글꼴·간격·모양은 원형에서 복제한다. */
UCLASS()
class PADO_API UPDStashPageTabButton : public UButton
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "PADO|Stash")
	FButtonStyle SelectedStyle;
	void SetPage(int32 InPage);
	void SetPageSelected(bool bSelected);
	FPDStashPageChosen OnPageClicked;

private:
	UFUNCTION() void HandleClicked();
	int32 Page = 0;
	FButtonStyle AuthoredStyle;
	bool bCapturedStyle = false;
};

/**
 * 메인/NPC가 공유하는 창고 검색·정렬·페이지 제어다. 기존 클래스명을 유지한다.
 * WBP_StashControls가 계층·배치·스타일을 소유하고 C++는 문구와 상태·입력만 연결한다.
 * 검색은 메인에서만 켜며, NPC는 같은 WBP의 탭 줄만 쓴다.
 */
UCLASS(Blueprintable)
class PADO_API UPDStashPageTabsWidget : public UPDUserWidget
{
	GENERATED_BODY()
public:
	void ApplySharedAppearance() { SharedAppearance.Apply(*this); }
	static int32 GetPageCount(const UPDInventoryComponent& Inventory);
	static void GetPageRange(const UPDInventoryComponent& Inventory, int32 Page, int32& OutFirstSlot, int32& OutCount);
	void SetKeyHints(const FKey& PreviousKey, const FKey& NextKey);
	void SetPages(int32 PageCount, int32 SelectedPage);
	void SetTabsEnabled(bool bEnabled);
	void SetSearchEnabled(bool bEnabled);
	void SetSearchText(const FText& Text);
	void SetSearchCount(const FText& Text);
	void SetBulkStoreState(bool bVisible, bool bEnabled);
	bool IsSearchFocused() const;
	void SetGridContent(UWidget* Content);

	int32 GetPageCountShown() const { return PageCount; }
	int32 GetSelectedPage() const { return SelectedPage; }
	bool AreTabsEnabled() const { return bTabsEnabled; }
	FPDStashPageChosen OnPageChosen;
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
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> PageRow;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> PageGridSpacing;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UHorizontalBox> TabRow;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPDStashPageTabButton> TabTemplate;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPDInputKeyWidget> PreviousHint;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPDInputKeyWidget> NextHint;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UNamedSlot> GridContent;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "PADO|Stash|Designer", meta = (ClampMin = "1"))
	int32 DesignerPreviewPages = 4;
	UPROPERTY(EditAnywhere, Category = "PADO|Stash|Designer")
	bool bPreviewSearch = true;
#endif

private:
	UFUNCTION() void HandleSearchChanged(const FText& Text);
	void HandleSortClicked();
	void HandlePageClicked(int32 Page);
	void Apply();

	UPROPERTY(Transient) TArray<TObjectPtr<UPDStashPageTabButton>> Tabs;
	FKey PreviousKey;
	FKey NextKey;
	int32 PageCount = 1;
	int32 SelectedPage = 0;
	bool bTabsEnabled = true;
	bool bSearchEnabled = false;
};
