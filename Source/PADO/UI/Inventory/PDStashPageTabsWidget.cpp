// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDStashPageTabsWidget.h"

#include "Components/EditableTextBox.h"
#include "Components/NamedSlot.h"
#include "Components/TextBlock.h"
#include "UI/Common/PDButtonBase.h"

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
		bSearchEnabled = bPreviewSearch;
	}
#endif
	Apply();
}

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

void UPDStashPageTabsWidget::Apply()
{
	if (SearchRow) SearchRow->SetVisibility(bSearchEnabled ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}
