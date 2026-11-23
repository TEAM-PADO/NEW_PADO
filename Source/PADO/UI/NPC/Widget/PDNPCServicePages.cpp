#include "UI/NPC/Widget/PDNPCServicePages.h"

#include "CommonTextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/PanelWidget.h"
#include "Components/Image.h"
#include "Components/WrapBoxSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/OverlaySlot.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/Inventory/PDItemPresentationData.h"

namespace
{
	// Reordering entries must preserve the slots authored/configured by the page.
	TFunction<void(UPanelSlot*)> KeepRowSlot(UPanelSlot* Slot)
	{
		if (auto* S = Cast<UVerticalBoxSlot>(Slot))
		{
			const auto Padding = S->GetPadding(); const auto Size = S->GetSize();
			const auto H = S->GetHorizontalAlignment(); const auto V = S->GetVerticalAlignment();
			return [=](UPanelSlot* New) { if (auto* N = Cast<UVerticalBoxSlot>(New)) { N->SetPadding(Padding); N->SetSize(Size); N->SetHorizontalAlignment(H); N->SetVerticalAlignment(V); } };
		}
		if (auto* S = Cast<UHorizontalBoxSlot>(Slot))
		{
			const auto Padding = S->GetPadding(); const auto Size = S->GetSize();
			const auto H = S->GetHorizontalAlignment(); const auto V = S->GetVerticalAlignment();
			return [=](UPanelSlot* New) { if (auto* N = Cast<UHorizontalBoxSlot>(New)) { N->SetPadding(Padding); N->SetSize(Size); N->SetHorizontalAlignment(H); N->SetVerticalAlignment(V); } };
		}
		if (auto* S = Cast<UWrapBoxSlot>(Slot))
		{
			const auto Padding = S->GetPadding(); const auto Span = S->GetFillSpanWhenLessThan();
			const auto H = S->GetHorizontalAlignment(); const auto V = S->GetVerticalAlignment();
			const bool Fill = S->DoesFillEmptySpace(), NewLine = S->DoesForceNewLine();
			return [=](UPanelSlot* New) { if (auto* N = Cast<UWrapBoxSlot>(New)) { N->SetPadding(Padding); N->SetFillSpanWhenLessThan(Span); N->SetHorizontalAlignment(H); N->SetVerticalAlignment(V); N->SetFillEmptySpace(Fill); N->SetNewLine(NewLine); } };
		}
		if (auto* S = Cast<UOverlaySlot>(Slot))
		{
			const auto Padding = S->GetPadding(); const auto H = S->GetHorizontalAlignment(); const auto V = S->GetVerticalAlignment();
			return [=](UPanelSlot* New) { if (auto* N = Cast<UOverlaySlot>(New)) { N->SetPadding(Padding); N->SetHorizontalAlignment(H); N->SetVerticalAlignment(V); } };
		}
		return [](UPanelSlot*) {};
	}
}

UPDNPCTradeWidget& UPDNPCServicePage::Screen() const
{
	return *CastChecked<UPDNPCTradeWidget>(GetOuter());
}

UPDServiceTradeBinding* UPDNPCServicePage::GetServiceBinding() const
{
	return Screen().ServiceBinding;
}

UPDServiceViewModel* UPDNPCServicePage::GetServiceViewModel() const
{
	return Screen().ServiceViewModel;
}

UUserWidget* UPDNPCServicePage::MountView(TSubclassOf<UUserWidget> Class)
{
	if (!Class) return nullptr;
	if (!PageView || PageView->GetClass() != Class)
	{
		CachedRows.Reset();
		RowActions.Reset();
		PageView = CreateWidget<UUserWidget>(&Screen(), Class);
	}
	AttachView();
	return PageView;
}

void UPDNPCServicePage::AttachView()
{
	UVerticalBox* Host = Screen().PendingPage;
	if (Host && PageView && PageView->GetParent() != Host)
	{
		Host->ClearChildren();
		// Bound the page to the host so its authored scroll area can keep actions visible.
		if (UVerticalBoxSlot* Slot = Host->AddChildToVerticalBox(PageView))
		{
			Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			Slot->SetHorizontalAlignment(HAlign_Fill);
			Slot->SetVerticalAlignment(VAlign_Fill);
		}
	}
}

void UPDNPCServicePage::NotifyPresentationChanged()
{
	Screen().OnPresentationChanged();
}

void UPDNPCServicePage::BeginRows(std::initializer_list<UPanelWidget*> Panels)
{
	DesiredRows.Reset();
	for (UPanelWidget* Panel : Panels) RegisterRows(Panel);
}

void UPDNPCServicePage::RegisterRows(UPanelWidget* Panel)
{
	if (Panel) DesiredRows.FindOrAdd(Panel);
}

UUserWidget* UPDNPCServicePage::UseRow(UPanelWidget* Parent, TSubclassOf<UUserWidget> Class, FName Key, bool* bCreated)
{
	if (bCreated) *bCreated = false;
	if (!Parent || !Class) return nullptr;
	TArray<UUserWidget*>& Desired = DesiredRows.FindOrAdd(Parent);
	const FName CacheKey(*FString::Printf(TEXT("%s/%s"), *Parent->GetName(),
		Key.IsNone() ? *FString::FromInt(Desired.Num()) : *Key.ToString()));
	TObjectPtr<UUserWidget>& Row = CachedRows.FindOrAdd(CacheKey);
	if (!Row || Row->GetClass() != Class)
	{
		if (Row) Row->RemoveFromParent();
		Row = CreateWidget<UUserWidget>(&Screen(), Class);
		if (bCreated) *bCreated = Row != nullptr;
	}
	if (!Row) return nullptr;
	Desired.Add(Row);
	if (Row->GetParent() != Parent) Parent->AddChild(Row);
	return Row;
}

void UPDNPCServicePage::EndRows()
{
	for (const auto& Entry : DesiredRows)
	{
		UPanelWidget* Panel = Entry.Key;
		const TArray<UUserWidget*>& Desired = Entry.Value;
		for (int32 I = Panel->GetChildrenCount() - 1; I >= 0; --I)
			if (!Desired.Contains(Panel->GetChildAt(I))) Panel->RemoveChildAt(I);
		bool bSameOrder = Panel->GetChildrenCount() == Desired.Num();
		for (int32 I = 0; bSameOrder && I < Desired.Num(); ++I) bSameOrder = Panel->GetChildAt(I) == Desired[I];
		if (bSameOrder) continue;
		TArray<TFunction<void(UPanelSlot*)>> Slots;
		for (UUserWidget* Row : Desired) Slots.Add(KeepRowSlot(Row->Slot));
		Panel->ClearChildren();
		for (int32 I = 0; I < Desired.Num(); ++I) Slots[I](Panel->AddChild(Desired[I]));
	}
	DesiredRows.Reset();
}

void UPDNPCServicePage::BindRowAction(UCommonButtonBase& Button, TFunction<void()> Action)
{
	const TWeakObjectPtr<UCommonButtonBase> Key(&Button);
	const bool bAlreadyBound = RowActions.Contains(Key);
	RowActions.Add(Key, MoveTemp(Action));
	if (bAlreadyBound) return;
	Button.OnClicked().AddWeakLambda(this, [this, Key]
	{
		if (const auto* Current = RowActions.Find(Key))
		{
			// Refresh may replace the map entry while this action is executing.
			// Never remove/rebind the delegate currently dispatching the click.
			TFunction<void()> Invoke = *Current;
			Invoke();
		}
	});
}

UCommonTextBlock* UPDNPCServicePage::AddText(UVerticalBox* Parent, FText Label, bool bMuted, bool bTitle, FName Variant)
{
	auto Class=Screen().TextRowClass;
	if(Parent && (Parent->GetFName()==TEXT("QuestMaterials") || Parent->GetFName()==TEXT("QuestRewards")))
		if(auto* Prototype=Cast<UUserWidget>(PDNPCDesigner::FindWidget(&Screen(),TEXT("QuestTextRowPrototype")))) Class=Prototype->GetClass();
	UUserWidget* Row = UseRow(Parent, Class);
	return Row ? PDNPCDesigner::ConfigureTextRow(*Row, Label, bMuted, bTitle, Variant) : nullptr;
}

UPDButtonBase* UPDNPCServicePage::AddListEntry(UVerticalBox* Parent, FText Label, FText Hint, TFunction<void()> Action, bool bLocked, bool bCompleted)
{
	auto Class=Screen().ListEntryClass;
	if (Parent && (Parent->GetFName() == TEXT("QuestList") || Parent->GetFName() == TEXT("QuestAvailableList")))
		if(auto* Prototype=Cast<UUserWidget>(PDNPCDesigner::FindWidget(&Screen(),TEXT("QuestEntryPrototype")))) Class=Prototype->GetClass();
	UUserWidget* Row = UseRow(Parent, Class);
	if (!Row || !Parent) return nullptr;
	auto* Button = Cast<UPDButtonBase>(Row->GetWidgetFromName(TEXT("EntryButton")));
	auto* HintText = Cast<UCommonTextBlock>(Row->GetWidgetFromName(TEXT("EntryHint")));
	if (!Button || !HintText) return nullptr;
	Button->SetButtonText(Label);
	BindRowAction(*Button, MoveTemp(Action));
	HintText->SetText(Hint);
	HintText->SetVisibility(Hint.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (UWidget* Icon = Row->GetWidgetFromName(TEXT("EntryLockIcon"))) Icon->SetVisibility(bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* Icon = Row->GetWidgetFromName(TEXT("EntryCompleteIcon"))) Icon->SetVisibility(bCompleted ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	return Button;
}

UPDNPCServiceItemWidget* UPDNPCServicePage::AddItemSlot(UPanelWidget* Parent, const UPDItemDefinition* Definition,
	FText Count, FText Status, bool bMissing, bool bLocked)
{
	if (!Parent || !Definition || !Screen().ServiceItemClass) return nullptr;
	auto* Slot = Cast<UPDNPCServiceItemWidget>(UseRow(Parent, Screen().ServiceItemClass));
	if (!Slot) return nullptr;
	Slot->Configure(*Definition, MoveTemp(Count), MoveTemp(Status), bMissing, bLocked);
	return Slot;
}

UUserWidget* UPDNPCServicePage::AddMaterialRow(UPanelWidget* Parent, UUserWidget* Prototype, const UPDItemDefinition* Definition, FText Count, bool bMissing)
{
	if (!Parent || !Prototype || !Definition) return nullptr;
	auto* Row = UseRow(Parent, Prototype->GetClass());
	if (!Row) return nullptr;
	if (auto* Icon = Cast<UImage>(Row->GetWidgetFromName(TEXT("MaterialIcon")))) PDItemPresentation::SetItemIcon(*Icon, PDItemPresentation::ResolveItemIcon(Definition));
	if (auto* Name = Cast<UCommonTextBlock>(Row->GetWidgetFromName(TEXT("MaterialName")))) Name->SetText(Definition->DisplayName);
	for (const TCHAR* Key : {TEXT("MaterialCount"), TEXT("MaterialMissing")})
		if (auto* Text = Cast<UCommonTextBlock>(Row->GetWidgetFromName(Key)))
		{
			Text->SetText(Count);
			Text->SetVisibility((FCString::Strcmp(Key, TEXT("MaterialMissing")) == 0) == bMissing ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	if (auto* Slot = Cast<UWrapBoxSlot>(Row->Slot)) { Slot->SetNewLine(true); Slot->SetFillEmptySpace(true); }
	return Row;
}
