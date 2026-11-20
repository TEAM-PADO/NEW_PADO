// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDStashPageTabsWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/EditableTextBox.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/NamedSlot.h"
#include "Components/TextBlock.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UObject/UnrealType.h"

void UPDStashPageTabButton::SetPage(const int32 InPage)
{
	Page = InPage;
	if (auto* Label = Cast<UTextBlock>(GetContent())) Label->SetText(FText::AsNumber(Page + 1));
	OnClicked.AddUniqueDynamic(this, &ThisClass::HandleClicked);
}

void UPDStashPageTabButton::SetPageSelected(const bool bSelected)
{
	if (!bCapturedStyle)
	{
		AuthoredStyle = GetStyle();
		bCapturedStyle = true;
	}
	SetStyle(bSelected ? SelectedStyle : AuthoredStyle);
}

void UPDStashPageTabButton::HandleClicked() { OnPageClicked.Broadcast(Page); }

int32 UPDStashPageTabsWidget::GetPageCount(const UPDInventoryComponent& Inventory)
{
	return 1;
}

void UPDStashPageTabsWidget::GetPageRange(const UPDInventoryComponent& Inventory, const int32 Page, int32& OutFirstSlot, int32& OutCount)
{
	OutFirstSlot = 0;
	OutCount = FMath::Max(Inventory.GetStashSlotCapacity(), 1);
}

void UPDStashPageTabsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SearchBox->OnTextChanged.AddUniqueDynamic(this, &ThisClass::HandleSearchChanged);
	SortButton->OnClicked().AddUObject(this, &ThisClass::HandleSortClicked);
	if (StoreAllButton)
	{
		StoreAllButton->SetButtonText(NSLOCTEXT("PADO.Inventory", "StoreAllToStash", "빠른 보관"));
		StoreAllButton->OnClicked().AddWeakLambda(this, [this] { OnStoreAllRequested.Broadcast(); });
		StoreAllButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	Apply();
}

void UPDStashPageTabsWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
#if WITH_EDITOR
	if (IsDesignTime())
	{
		ApplySharedAppearance();
		PageCount = 1;
		bSearchEnabled = bPreviewSearch;
	}
#endif
	Apply();
}

void UPDStashPageTabsWidget::SetKeyHints(const FKey& InPreviousKey, const FKey& InNextKey)
{
	PreviousKey = InPreviousKey;
	NextKey = InNextKey;
	Apply();
}

void UPDStashPageTabsWidget::SetPages(const int32 InPageCount, const int32 InSelectedPage)
{
	PageCount = 1;
	SelectedPage = 0;
	Apply();
}

void UPDStashPageTabsWidget::SetTabsEnabled(const bool bEnabled) { bTabsEnabled = bEnabled; Apply(); }
void UPDStashPageTabsWidget::SetSearchEnabled(const bool bEnabled) { bSearchEnabled = bEnabled; Apply(); }
void UPDStashPageTabsWidget::SetSearchText(const FText& Text) { if (SearchBox) SearchBox->SetText(Text); }
void UPDStashPageTabsWidget::SetSearchCount(const FText& Text) { if (SearchCount) SearchCount->SetText(Text); }
void UPDStashPageTabsWidget::SetBulkStoreState(bool bVisible, bool bEnabled)
{
	if (!StoreAllButton) return;
	StoreAllButton->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	StoreAllButton->SetIsEnabled(bEnabled);
}
bool UPDStashPageTabsWidget::IsSearchFocused() const { return SearchBox && (SearchBox->HasKeyboardFocus() || SearchBox->HasFocusedDescendants()); }

void UPDStashPageTabsWidget::SetGridContent(UWidget* Content)
{
	if (GridContent)
	{
		GridContent->SetContent(Content);
		GridContent->SetVisibility(Content ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		Apply();
	}
}

void UPDStashPageTabsWidget::HandleSearchChanged(const FText& Text) { OnSearchChanged.Broadcast(Text); }
void UPDStashPageTabsWidget::HandleSortClicked() { OnSortRequested.Broadcast(); }
void UPDStashPageTabsWidget::HandlePageClicked(const int32 Page) { if (bTabsEnabled) OnPageChosen.Broadcast(Page); }

void UPDStashPageTabsWidget::Apply()
{
	if (SearchRow) SearchRow->SetVisibility(bSearchEnabled ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	// Keep serialized legacy fields loadable, without creating page buttons or consuming Q/E.
	if (PageRow) PageRow->SetVisibility(ESlateVisibility::Collapsed);
	if (PageGridSpacing) PageGridSpacing->SetVisibility(ESlateVisibility::Collapsed);
	if (TabTemplate) TabTemplate->SetVisibility(ESlateVisibility::Collapsed);
	if (PreviousHint) PreviousHint->SetVisibility(ESlateVisibility::Collapsed);
	if (NextHint) NextHint->SetVisibility(ESlateVisibility::Collapsed);
}
