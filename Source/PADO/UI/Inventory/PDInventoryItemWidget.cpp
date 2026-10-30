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
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemTooltipWidget.h"

void UPDInventoryItemWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	// A declared base brush must not erase selection/hover already set before first construction.
	if (bCapturedBackgroundBrush) RefreshBackground();
}

void UPDInventoryItemWidget::Setup(
	UPDInventoryScreenWidget* InScreen,
	const FPDItemInstance& InItem,
	const int32 InSlotIndex,
	const float InCellSize, const bool bShowTooltip)
{
	Screen = InScreen;
	Item = InItem;
	SlotIndex = InSlotIndex;
	bFromContainer = false;
	bStashTile = false;
	bUnrevealed = false;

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
	if (!InScreen && bShowTooltip)
	{
		if (const auto TooltipClass = PDInventoryUI::GetPresentation(this).TooltipClass.LoadSynchronous())
		{
			if (auto* Info = CreateWidget<UPDItemTooltipWidget>(this, TooltipClass))
			{
				Info->Configure(Item);
				SetToolTip(Info);
			}
		}
	}
}

void UPDInventoryItemWidget::SetupPreview(const FPDItemInstance& InItem, const FText& Name, UTexture2D* Icon, const float InCellSize)
{
	Setup(nullptr, InItem, INDEX_NONE, InCellSize, false);
	if (Text_Label) Text_Label->SetText(Name);
	if (Text_Count) Text_Count->SetVisibility(ESlateVisibility::Collapsed);
	if (Icon) Image_Icon->SetBrushFromTexture(Icon);
	Image_Icon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	SetToolTip(nullptr);
	SetVisibility(ESlateVisibility::HitTestInvisible);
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

	Text_Quickslot->SetText(Quickslot == INDEX_NONE ? FText::GetEmpty() : PDInventoryUI::GetQuickslotKeyText(Quickslot, this));
	Text_Quickslot->SetVisibility(ESlateVisibility::Collapsed);
	if (!QuickslotKeyIcon)
	{
		if (UOverlay* Overlay = Cast<UOverlay>(SizeBox_Root->GetContent()))
		{
			QuickslotKeyIcon = WidgetTree->ConstructWidget<UPDInputKeyWidget>();
			QuickslotKeyIcon->IconHeight = 22.f;
			UOverlaySlot* KeySlot = Overlay->AddChildToOverlay(QuickslotKeyIcon);
			KeySlot->SetHorizontalAlignment(HAlign_Right);
			KeySlot->SetVerticalAlignment(VAlign_Top);
			KeySlot->SetPadding(FMargin(3.f));
		}
	}
	if (QuickslotKeyIcon)
	{
		QuickslotKeyIcon->SetKey(PDInventoryUI::GetQuickslotKey(Quickslot, this));
		QuickslotKeyIcon->SetVisibility(Quickslot == INDEX_NONE ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UPDInventoryItemWidget::SetSelected(const bool bInSelected)
{
	bSelected = bInSelected;
	RefreshBackground();
}

void UPDInventoryItemWidget::SetContainerState(const bool bInUnrevealed, const bool bInRevealing, const bool bHighlight)
{
	bFromContainer = true;
	bUnrevealed = bInUnrevealed;

	const UPDInventoryUISettings* Settings = GetDefault<UPDInventoryUISettings>();
	if (bUnrevealed)
	{
		// 정체를 모르면 이름·아이콘·수량을 모두 가린다.
		ItemColor = Settings->UnrevealedItemColor;
		Image_Icon->SetVisibility(ESlateVisibility::Collapsed);
		if (Text_Count)
		{
			Text_Count->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Text_Label)
		{
			Text_Label->SetText(bInRevealing ? PDInventoryUI::GetText(TEXT("Item.Revealing")) : PDInventoryUI::GetText(TEXT("Item.Unrevealed")));
		}
	}
	else if (bHighlight)
	{
		ItemColor = FLinearColor::LerpUsingHSV(ItemColor, Settings->HighlightItemColor, 0.6f);
	}
	RefreshBackground();
}

void UPDInventoryItemWidget::SetStashState()
{
	bFromContainer = true;
	bStashTile = true;
}

void UPDInventoryItemWidget::RefreshBackground()
{
	if (!bCapturedBackgroundBrush)
	{
		// Designer/preview widgets may not receive OnInitialized without a player context.
		PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
		AuthoredBackgroundBrush = Border_Background->Background;
		bCapturedBackgroundBrush = true;
	}
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	const UPDInventoryPresentation& Presentation = PDInventoryUI::GetPresentation(this);
	const FLinearColor Selection = Presentation.bUseHSVSelectionTint
		? FLinearColor::LerpUsingHSV(ItemColor, Theme.Accent, Presentation.SelectedTintBlend)
		: FMath::Lerp(ItemColor, Theme.Accent, Presentation.SelectedTintBlend);
	if (!Presentation.bShowItemOutlineStates)
	{
		Border_Background->SetBrushColor(bSelected ? Selection : ItemColor);
		return;
	}
	FSlateBrush Brush = bApplyUITheme ? Border_Background->Background : AuthoredBackgroundBrush;
	if (bApplyUITheme || bSelected || IsHovered() || bPreviewHovered)
	{
		Brush.OutlineSettings.Width = bSelected || IsHovered() || bPreviewHovered ? 2.f : 1.f;
		Brush.OutlineSettings.Color = bSelected ? Theme.Accent : IsHovered() || bPreviewHovered ? Theme.Foreground : Theme.Line;
	}
	Border_Background->SetBrush(Brush);
	Border_Background->SetBrushColor(bSelected ? Selection : ItemColor);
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
		// 화면 밖(NPC 창)의 타일은 바깥에서 준 선택·끌기만 한다.
		if (!bUnrevealed && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton &&
			(OnExternalDrag.IsBound() || OnExternalClick.IsBound()))
		{
			OnExternalClick.ExecuteIfBound(Item, SlotIndex);
			return OnExternalDrag.IsBound() ? FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton) : FReply::Handled();
		}
		return FReply::Unhandled();
	}

	// 정체를 모르는 아이템은 만질 수 없다.
	if (bUnrevealed)
	{
		return FReply::Handled();
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		// 누르면 선택한다. 선택한 채 3~6번 키를 누르면 퀵슬롯에 등록한다. 끌기도 여기서 시작한다.
		// 상자·시체의 아이템은 등록 대상이 아니라 끌기만 한다.
		OwnerScreen->HideItemMenu();
		if (!bFromContainer && !bFromSafePocket)
		{
			OwnerScreen->SelectItem(Item, SlotIndex);
		}
		return FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton);
	}

	// 상자·시체의 아이템에는 메뉴가 없다. 가져와서 정리한다. 창고의 아이템은 나누기만 있다.
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton && bFromSafePocket)
	{
		OwnerScreen->WithdrawSafePocket(Item, true);
		return FReply::Handled();
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton && (!bFromContainer || bStashTile))
	{
		if (bStashTile)
		{
			OwnerScreen->ShowStashItemMenu(Item, SlotIndex, InMouseEvent.GetScreenSpacePosition());
		}
		else
		{
			OwnerScreen->ShowItemMenu(Item, SlotIndex, false, InMouseEvent.GetScreenSpacePosition());
		}
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

FReply UPDInventoryItemWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 더블클릭은 반대쪽 보관함으로 스택 전체를 빠르게 옮긴다. 반대쪽이 열려 있지 않으면 아무것도 하지 않는다.
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (OwnerScreen && !bUnrevealed && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (bFromSafePocket)
		{
			OwnerScreen->WithdrawSafePocket(Item, InMouseEvent.IsShiftDown());
			return FReply::Handled();
		}
		OwnerScreen->QuickMove(Item, SlotIndex, bFromContainer);
		return FReply::Handled();
	}
	if (!OwnerScreen && OnExternalDoubleClick.IsBound() && !bUnrevealed && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		OnExternalDoubleClick.Execute(Item, SlotIndex);
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDoubleClick(InGeometry, InMouseEvent);
}

void UPDInventoryItemWidget::NativeOnDragDetected(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent,
	UDragDropOperation*& OutOperation)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (bUnrevealed)
	{
		OutOperation = nullptr;
		return;
	}
	OutOperation = OwnerScreen ? OwnerScreen->BeginDrag(Item, SlotIndex, false, bFromContainer)
		: OnExternalDrag.IsBound() ? OnExternalDrag.Execute(Item, SlotIndex) : nullptr;
	if (UPDInventoryDragDropOperation* Drag = Cast<UPDInventoryDragDropOperation>(OutOperation))
	{
		Drag->bFromSafePocket = bFromSafePocket;
		Drag->bChooseQuantity = InMouseEvent.IsShiftDown();
	}
}

void UPDInventoryItemWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	RefreshBackground();

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get(); OwnerScreen && !bUnrevealed)
	{
		OwnerScreen->ShowTooltip(Item);
	}
}

void UPDInventoryItemWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	RefreshBackground();

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->HideTooltip();
	}
}

