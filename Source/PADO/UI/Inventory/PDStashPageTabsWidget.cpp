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
#include "UObject/UnrealType.h"

namespace
{
	// Copy authored values without copying parent/child references or input delegates.
	// Duplicating a UWidget graph can reparent the original WidgetTree through its instanced slots.
	void CopyAuthoredProperties(const UWidget& Source, UWidget& Target)
	{
		for (TFieldIterator<FProperty> Property(Source.GetClass()); Property; ++Property)
		{
			if (Property->HasAnyPropertyFlags(CPF_Edit)
				&& !Property->HasAnyPropertyFlags(CPF_InstancedReference | CPF_ContainsInstancedReference))
				Property->CopyCompleteValue_InContainer(&Target, &Source);
		}
	}
}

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
	const int32 PageSize = FMath::Max(GetDefault<UPDInventoryUISettings>()->StashPageSize, 1);
	return FMath::Max(FMath::DivideAndRoundUp(Inventory.GetStashSlotCapacity(), PageSize), 1);
}

void UPDStashPageTabsWidget::GetPageRange(const UPDInventoryComponent& Inventory, const int32 Page, int32& OutFirstSlot, int32& OutCount)
{
	const int32 PageSize = FMath::Max(GetDefault<UPDInventoryUISettings>()->StashPageSize, 1);
	const int32 Clamped = FMath::Clamp(Page, 0, GetPageCount(Inventory) - 1);
	OutFirstSlot = Clamped * PageSize;
	OutCount = FMath::Clamp(Inventory.GetStashSlotCapacity() - OutFirstSlot, 1, PageSize);
}

void UPDStashPageTabsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SearchBox->OnTextChanged.AddUniqueDynamic(this, &ThisClass::HandleSearchChanged);
	SortButton->OnClicked().AddUObject(this, &ThisClass::HandleSortClicked);
	Apply();
}

void UPDStashPageTabsWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
#if WITH_EDITOR
	if (IsDesignTime())
	{
		PageCount = DesignerPreviewPages;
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
	PageCount = FMath::Max(InPageCount, 1);
	SelectedPage = FMath::Clamp(InSelectedPage, 0, PageCount - 1);
	Apply();
}

void UPDStashPageTabsWidget::SetTabsEnabled(const bool bEnabled) { bTabsEnabled = bEnabled; Apply(); }
void UPDStashPageTabsWidget::SetSearchEnabled(const bool bEnabled) { bSearchEnabled = bEnabled; Apply(); }
void UPDStashPageTabsWidget::SetSearchText(const FText& Text) { if (SearchBox) SearchBox->SetText(Text); }
void UPDStashPageTabsWidget::SetSearchCount(const FText& Text) { if (SearchCount) SearchCount->SetText(Text); }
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
	if (!TabRow || !TabTemplate) return;
	SearchRow->SetVisibility(bSearchEnabled ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	PageRow->SetVisibility(PageCount > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	PageGridSpacing->SetVisibility(PageCount > 1 && GridContent->HasAnyChildren() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	TabTemplate->SetVisibility(ESlateVisibility::Collapsed);
	if (Tabs.Num() != PageCount)
	{
		for (UPDStashPageTabButton* Tab : Tabs) Tab->RemoveFromParent();
		Tabs.Reset();
		const auto* TemplateSlot = CastChecked<UHorizontalBoxSlot>(TabTemplate->Slot);
		for (int32 Index = 0; Index < PageCount; ++Index)
		{
			auto* Tab = WidgetTree->ConstructWidget<UPDStashPageTabButton>(TabTemplate->GetClass());
			CopyAuthoredProperties(*TabTemplate, *Tab);
			const auto* SourceLabel = CastChecked<UTextBlock>(TabTemplate->GetContent());
			auto* Label = WidgetTree->ConstructWidget<UTextBlock>(SourceLabel->GetClass());
			CopyAuthoredProperties(*SourceLabel, *Label);
			auto* LabelSlot = CastChecked<UButtonSlot>(Tab->AddChild(Label));
			const auto* SourceSlot = CastChecked<UButtonSlot>(SourceLabel->Slot);
			LabelSlot->SetPadding(SourceSlot->GetPadding());
			LabelSlot->SetHorizontalAlignment(SourceSlot->GetHorizontalAlignment());
			LabelSlot->SetVerticalAlignment(SourceSlot->GetVerticalAlignment());
			Tab->SetVisibility(ESlateVisibility::Visible);
			Tab->SetPage(Index);
			Tab->OnPageClicked.AddUObject(this, &ThisClass::HandlePageClicked);
			auto* TabSlot = TabRow->AddChildToHorizontalBox(Tab);
			TabSlot->SetPadding(TemplateSlot->GetPadding());
			TabSlot->SetSize(TemplateSlot->GetSize());
			TabSlot->SetHorizontalAlignment(TemplateSlot->GetHorizontalAlignment());
			TabSlot->SetVerticalAlignment(TemplateSlot->GetVerticalAlignment());
			Tabs.Add(Tab);
		}
	}
	for (int32 Index = 0; Index < Tabs.Num(); ++Index)
	{
		Tabs[Index]->SetIsEnabled(bTabsEnabled);
		Tabs[Index]->SetPageSelected(bTabsEnabled && Index == SelectedPage);
	}
	const auto ShowHint = [](UPDInputKeyWidget* Hint, const FKey& Key)
	{
		Hint->SetKey(Key);
		Hint->SetVisibility(Key.IsValid() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	};
	ShowHint(PreviousHint, PreviousKey);
	ShowHint(NextHint, NextKey);
}
