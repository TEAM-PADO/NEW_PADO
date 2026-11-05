#include "UI/NPC/Widget/PDNPCServicePages.h"

#include "CommonTextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/PanelWidget.h"
#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"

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
	if (!PageView || PageView->GetClass() != Class) PageView = CreateWidget<UUserWidget>(&Screen(), Class);
	AttachView();
	return PageView;
}

void UPDNPCServicePage::AttachView()
{
	UVerticalBox* Host = Screen().PendingPage;
	if (Host && PageView && PageView->GetParent() != Host)
	{
		Host->ClearChildren();
		Host->AddChildToVerticalBox(PageView);
	}
}

void UPDNPCServicePage::NotifyPresentationChanged()
{
	Screen().OnPresentationChanged();
}

UCommonTextBlock* UPDNPCServicePage::AddText(UVerticalBox* Parent, FText Label, bool bMuted, bool bTitle, FName Variant)
{
	return Screen().AddText(Parent, MoveTemp(Label), bMuted, bTitle, Variant);
}

UPDButtonBase* UPDNPCServicePage::AddListEntry(UVerticalBox* Parent, FText Label, FText Hint, TFunction<void()> Action, bool bLocked, bool bCompleted)
{
	UUserWidget* Row = Screen().ListEntryClass ? CreateWidget<UUserWidget>(&Screen(), Screen().ListEntryClass) : nullptr;
	if (!Row || !Parent) return nullptr;
	auto* Button = Cast<UPDButtonBase>(Row->GetWidgetFromName(TEXT("EntryButton")));
	auto* HintText = Cast<UCommonTextBlock>(Row->GetWidgetFromName(TEXT("EntryHint")));
	if (!Button || !HintText) return nullptr;
	Button->SetButtonText(Label);
	Button->OnClicked().AddWeakLambda(this, [Action = MoveTemp(Action)] { Action(); });
	HintText->SetText(Hint);
	HintText->SetVisibility(Hint.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (UWidget* Icon = Row->GetWidgetFromName(TEXT("EntryLockIcon"))) Icon->SetVisibility(bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* Icon = Row->GetWidgetFromName(TEXT("EntryCompleteIcon"))) Icon->SetVisibility(bCompleted ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	Parent->AddChildToVerticalBox(Row);
	return Button;
}

UPDNPCServiceItemWidget* UPDNPCServicePage::AddItemSlot(UPanelWidget* Parent, const UPDItemDefinition* Definition,
	FText Count, FText Status, bool bMissing, bool bLocked)
{
	if (!Parent || !Definition || !Screen().ServiceItemClass) return nullptr;
	auto* Slot = CreateWidget<UPDNPCServiceItemWidget>(&Screen(), Screen().ServiceItemClass);
	if (!Slot) return nullptr;
	Slot->Configure(*Definition, MoveTemp(Count), MoveTemp(Status), bMissing, bLocked);
	Parent->AddChild(Slot);
	return Slot;
}
