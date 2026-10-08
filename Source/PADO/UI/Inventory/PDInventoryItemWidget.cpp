// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryItemWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDInventoryItemWidget::Setup(
	UPDInventoryScreenWidget* InScreen,
	const FPDItemInstance& InItem,
	const int32 InSlotIndex,
	const float InCellSize)
{
	Screen = InScreen;
	Item = InItem;
	SlotIndex = InSlotIndex;

	// 끄는 모양에는 캔버스 슬롯이 없으므로 루트 크기가 유일한 크기 근거다.
	SizeBox_Root->SetWidthOverride(InCellSize);
	SizeBox_Root->SetHeightOverride(InCellSize);
	if (SizeBox_Icon)
	{
		SizeBox_Icon->SetWidthOverride(InCellSize);
		SizeBox_Icon->SetHeightOverride(InCellSize);
	}

	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);

	// 디자이너가 만든 브러시 모양은 두고 틴트만 바꾼다.
	ItemColor = PDInventoryUI::GetItemColor(Definition);
	bSelected = false;
	RefreshBackground();
	SetQuickslot(INDEX_NONE, false);

	if (UTexture2D* Icon = Definition ? Definition->Icon.Get() : nullptr)
	{
		Image_Icon->SetBrushFromTexture(Icon);
		Image_Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		Image_Icon->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (Text_Label)
	{
		Text_Label->SetText(PDInventoryUI::GetDisplayName(Definition, Item));
	}

	if (Text_Count)
	{
		const FText CornerText = PDInventoryUI::GetCornerText(Definition, Item);
		Text_Count->SetText(CornerText);
		Text_Count->SetVisibility(CornerText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UPDInventoryItemWidget::SetQuickslot(const int32 Quickslot, const bool bHeld)
{
	if (Quickslot == INDEX_NONE && !Text_Quickslot)
	{
		return;
	}

	EnsureQuickslotText();
	if (!Text_Quickslot)
	{
		return;
	}

	Text_Quickslot->SetText(Quickslot == INDEX_NONE ? FText::GetEmpty() : PDInventoryUI::GetQuickslotKeyText(Quickslot));
	Text_Quickslot->SetColorAndOpacity(FSlateColor(bHeld ? GetDefault<UPDInventoryUISettings>()->SelectedSlotColor : FLinearColor::White));
	Text_Quickslot->SetVisibility(Quickslot == INDEX_NONE ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UPDInventoryItemWidget::SetSelected(const bool bInSelected)
{
	bSelected = bInSelected;
	RefreshBackground();
}

void UPDInventoryItemWidget::RefreshBackground()
{
	// 선택한 타일은 손에 든 칸과 같은 강조 색 쪽으로 밝힌다.
	const FLinearColor SelectedColor = GetDefault<UPDInventoryUISettings>()->SelectedSlotColor;
	Border_Background->SetBrushColor(bSelected ? FLinearColor::LerpUsingHSV(ItemColor, SelectedColor, 0.5f) : ItemColor);
}

void UPDInventoryItemWidget::EnsureQuickslotText()
{
	if (Text_Quickslot || !WidgetTree)
	{
		return;
	}

	// WBP에 번호 칸이 없으면 수량 글자를 본떠 오른쪽 위에 만든다.
	UOverlay* Overlay = Cast<UOverlay>(SizeBox_Root->GetContent());
	if (!Overlay)
	{
		return;
	}

	Text_Quickslot = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_QuickslotRuntime"));
	if (Text_Count)
	{
		Text_Quickslot->SetFont(Text_Count->GetFont());
		Text_Quickslot->SetShadowColorAndOpacity(Text_Count->GetShadowColorAndOpacity());
		Text_Quickslot->SetShadowOffset(Text_Count->GetShadowOffset());
	}
	if (UOverlaySlot* QuickslotSlot = Overlay->AddChildToOverlay(Text_Quickslot))
	{
		QuickslotSlot->SetHorizontalAlignment(HAlign_Right);
		QuickslotSlot->SetVerticalAlignment(VAlign_Top);
		QuickslotSlot->SetPadding(FMargin(0.0f, 2.0f, 3.0f, 0.0f));
	}
}

void UPDInventoryItemWidget::MakeHitTestInvisibleRecursive()
{
	// 트리를 먼저 만들어야 자식 위젯을 훑을 수 있다.
	TakeWidget();
	SetVisibility(ESlateVisibility::HitTestInvisible);

	// 이미 숨긴 위젯(빈 숫자 등)은 건드리지 않는다. 바꾸면 다시 보인다.
	WidgetTree->ForEachWidget([](UWidget* Widget)
	{
		if (Widget && Widget->GetVisibility() == ESlateVisibility::Visible)
		{
			Widget->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
	});
}

FReply UPDInventoryItemWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (!OwnerScreen)
	{
		return FReply::Unhandled();
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		// 누르면 선택한다. 선택한 채 3~6번 키를 누르면 퀵슬롯에 등록한다. 끌기도 여기서 시작한다.
		OwnerScreen->HideItemMenu();
		OwnerScreen->SelectItem(Item, SlotIndex);
		return FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton);
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		OwnerScreen->ShowItemMenu(Item, SlotIndex, false, InMouseEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

void UPDInventoryItemWidget::NativeOnDragDetected(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent,
	UDragDropOperation*& OutOperation)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	OutOperation = OwnerScreen ? OwnerScreen->BeginDrag(Item, SlotIndex, false) : nullptr;
}

void UPDInventoryItemWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->ShowTooltip(Item);
	}
}

void UPDInventoryItemWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->HideTooltip();
	}
}
