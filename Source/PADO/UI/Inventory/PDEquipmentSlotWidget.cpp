// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryDropIndicator.h"
#include "PADO/Inventory/PDInventoryComponent.h"

#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemPresentationData.h"

void UPDEquipmentSlotWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	CaptureAuthoredAppearance();
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout)
	{
		SetItem(nullptr, false);
		return;
	}
	if (auto* AuthoredSize = Cast<USizeBox>(GetWidgetFromName(TEXT("EquipmentSlotSize"))))
	{
		SlotSize = AuthoredSize;
		SetCellSize(PDInventoryUI::GetPresentation(this).CellSize);
		SetItem(nullptr, false);
		return;
	}
	Text_SlotName->RemoveFromParent();
	Border_Slot->RemoveFromParent();
	Image_Icon->RemoveFromParent();
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	Layout->AddChildToVerticalBox(Text_SlotName)->SetPadding(FMargin(0, 0, 0, 6));
	SlotSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("EquipmentSlotSize"));
	Layout->AddChildToVerticalBox(SlotSize)->SetHorizontalAlignment(HAlign_Left);
	SlotSize->SetContent(Border_Slot);
	Border_Slot->SetPadding(FMargin(0));
	Border_Slot->SetVisibility(ESlateVisibility::Visible);
	UOverlay* Occupied = WidgetTree->ConstructWidget<UOverlay>();
	Border_Slot->SetContent(Occupied);
	Panel_Occupied = Occupied;
	UScaleBox* IconScale = WidgetTree->ConstructWidget<UScaleBox>();
	IconScale->SetStretch(EStretch::ScaleToFit);
	Occupied->AddChildToOverlay(IconScale)->SetPadding(FMargin(6));
	IconScale->SetContent(Image_Icon);
	if (Text_ItemName)
	{
		Text_ItemName->RemoveFromParent();
		Text_ItemName->SetAutoWrapText(true);
		UOverlaySlot* NameSlot = Occupied->AddChildToOverlay(Text_ItemName);
		NameSlot->SetVerticalAlignment(VAlign_Bottom);
		NameSlot->SetPadding(FMargin(4));
	}
	WidgetTree->RootWidget = Layout;
	SetCellSize(PDInventoryUI::GetPresentation(this).CellSize);
	SetItem(nullptr, false);
}

void UPDEquipmentSlotWidget::NativePreConstruct()
{
	CaptureAuthoredAppearance();
	Super::NativePreConstruct();
	if (!bApplyUITheme)
	{
		RefreshLabelColor();
		return;
	}
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout)
	{
		Border_Slot->SetBrushColor(PDInventoryUI::GetBodyColor(Theme));
	}
	else
	{
		FSlateBrush CellBrush;
		CellBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
		CellBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		CellBrush.OutlineSettings.CornerRadii = FVector4(2);
		CellBrush.OutlineSettings.Width = 1;
		CellBrush.OutlineSettings.Color = Theme.Line;
		Border_Slot->SetBrush(CellBrush);
		Border_Slot->SetBrushColor(PDInventoryUI::GetCellColor(Theme));
		if (Text_SlotName)
		{
			auto Font = Text_SlotName->GetFont();
			Font.Size = Theme.BodyFontSize;
			Text_SlotName->SetFont(Font);
			Text_SlotName->SetColorAndOpacity(Theme.Foreground);
		}
	}
	if (Border_Label) Border_Label->SetBrushColor(PDInventoryUI::GetHeaderColor(Theme));
	// Capture the effective base after the generic theme, before transient state colors.
	bCapturedAuthoredAppearance = false;
	CaptureAuthoredAppearance();
	RestoreSlotColor();
	RefreshLabelColor();
}

void UPDEquipmentSlotWidget::SetCellSize(const float CellSize)
{
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) return;
	LayoutCellSize = CellSize;
	if (SlotSize)
	{
		SlotSize->SetWidthOverride(PDInventoryUI::GetSlotPaintSize(CellSize, this));
		SlotSize->SetHeightOverride(PDInventoryUI::GetSlotPaintSize(CellSize, this));
		if (Text_ItemName)
		{
			Text_ItemName->SetWrapTextAt(PDInventoryUI::GetSlotPaintSize(CellSize, this) - 8.f);
		}
	}
}

void UPDEquipmentSlotWidget::SetScreen(UPDInventoryScreenWidget* InScreen)
{
	Screen = InScreen;
}

void UPDEquipmentSlotWidget::Configure(const int32 InEquipmentSlot, const FText& InSlotName)
{
	EquipmentSlot = InEquipmentSlot;
	SlotName = InSlotName;
	SetCellSize(LayoutCellSize);
	RefreshLabel();
}

void UPDEquipmentSlotWidget::SetItem(const FPDItemInstance* InItem, const bool bInHeld)
{
	const FPDItemInstance NextItem = InItem ? *InItem : FPDItemInstance();
	const bool bIdentityChanged = !bPresentationApplied || bHasItem != (InItem != nullptr)
		|| Item.InstanceId != NextItem.InstanceId || Item.ItemId != NextItem.ItemId;
	const bool bHeldChanged = bHeld != (InItem && bInHeld);
	if (!bIdentityChanged && Item == NextItem && !bHeldChanged) return;
	bPresentationApplied = true;
	bHasItem = InItem != nullptr;
	Item = NextItem;
	bHeld = bHasItem && bInHeld;

	const UPDItemDefinition* Definition = bHasItem ? PDInventoryUI::FindDefinition(this, Item) : nullptr;
	if (bIdentityChanged)
	{
		if (auto* NamePlate = GetWidgetFromName(TEXT("NamePlate")))
			NamePlate->SetVisibility(PDItemPresentation::ResolveItemIcon(Definition) ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		if (auto* CategoryIcon = Cast<UImage>(GetWidgetFromName(TEXT("Image_Category"))))
		{
			UTexture2D* Texture = bHasItem ? PDItemPresentation::ResolveCategoryIcon(this, Definition) : nullptr;
			if (Texture) CategoryIcon->SetBrushFromTexture(Texture);
			CategoryIcon->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			CategoryIcon->SetToolTipText(bHasItem ? PDItemPresentation::MakeCategory(Definition) : FText::GetEmpty());
			Text_SlotName->SetVisibility(bHasItem ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
		if (UTexture2D* Icon = PDItemPresentation::ResolveItemIcon(Definition))
		{
			PDItemPresentation::SetItemIcon(*Image_Icon, Icon);
			Image_Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Image_Icon->SetVisibility(ESlateVisibility::Collapsed);
		}

	}
	if (Text_ItemName)
	{
		auto* CountLabel = Cast<UTextBlock>(GetWidgetFromName(TEXT("Text_Count")));
		FText ItemText;
		if (bHasItem)
		{
			const FText CornerText = PDInventoryUI::GetCornerText(Definition, Item);
			ItemText = CornerText.IsEmpty() || CountLabel
				? PDInventoryUI::GetDisplayName(Definition, Item)
				: FText::Format(PDInventoryUI::GetText(TEXT("Equipment.ItemFormat")), PDInventoryUI::GetDisplayName(Definition, Item), CornerText);
		}
		Text_ItemName->SetText(ItemText);
		if (CountLabel)
		{
			CountLabel->SetText(bHasItem ? PDInventoryUI::GetCornerText(Definition, Item) : FText::GetEmpty());
			CountLabel->SetVisibility(bHasItem ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		// 아이콘이 아직 없는 장비도 이름으로 착용 상태를 읽을 수 있다.
		if (!PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) Text_ItemName->SetVisibility(UPDInventoryComponent::IsWeaponSlot(EquipmentSlot) || !Definition || !Definition->Icon.Get()
			? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (bIdentityChanged && Panel_Occupied)
	{
		Panel_Occupied->SetVisibility(bHasItem ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}

	if (bIdentityChanged || bHeldChanged)
	{
		RefreshLabelColor();
		RefreshLabel();
		RestoreSlotColor();
	}
}

void UPDEquipmentSlotWidget::RefreshLabelColor()
{
	if (Border_Label)
	{
		const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
		Border_Label->SetBrushColor(bHeld ? Theme.Accent.CopyWithNewOpacity(.16f) : AuthoredLabelColor);
	}
}

void UPDEquipmentSlotWidget::RefreshLabel()
{
	// 패널이 이 칸보다 먼저 초기화되면 Configure 시점에는 아직 위젯이 묶이지 않았다.
	// 그때는 이 칸의 NativeOnInitialized가 다시 부른다.
	if (!Text_SlotName)
	{
		return;
	}

	Text_SlotName->SetText(bHeld ? FText::Format(PDInventoryUI::GetText(TEXT("Equipment.HeldFormat")), SlotName) : SlotName);
	if (auto* EmptyIcon = Cast<UImage>(GetWidgetFromName(TEXT("Image_EmptySlot"))))
	{
		const FName IconKey = EquipmentSlot == 2 ? TEXT("Headwear") : EquipmentSlot == 3 ? TEXT("Armor")
			: EquipmentSlot == 4 ? TEXT("Backpack") : TEXT("Weapon");
		const auto* Texture = PDInventoryUI::GetPresentation(this).CategoryIcons.Find(IconKey);
		UTexture2D* Icon = Texture ? Texture->LoadSynchronous() : nullptr;
		if (Icon) EmptyIcon->SetBrushFromTexture(Icon, true);
		EmptyIcon->SetVisibility(!bHasItem && Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Text_SlotName->SetVisibility(Icon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		SetToolTipText(bHasItem ? FText::GetEmpty() : SlotName);
	}
}

void UPDEquipmentSlotWidget::RestoreSlotColor()
{
	bInvalidDropPreview = false;
	if (auto* Preview = GetWidgetFromName(TEXT("Image_Preview"))) Preview->SetVisibility(ESlateVisibility::Collapsed);
	CaptureAuthoredAppearance();
	Border_Slot->SetBrush(AuthoredSlotBrush);
	Border_Slot->SetBrushColor(AuthoredSlotColor);
	// Idle slots retain their authored contour and quiet stroke; only interaction adds emphasis.
	if (!bApplyUITheme && !bHeld && !IsHovered()) return;
	if (!bApplyUITheme && !PDInventoryUI::GetPresentation(this).bShowItemOutlineStates) return;
	const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout && !PDInventoryUI::GetPresentation(this).bShowItemOutlineStates)
	{
		return;
	}
	FSlateBrush Brush = Border_Slot->Background;
	const auto& Presentation = PDInventoryUI::GetPresentation(this);
	Brush.OutlineSettings.Width = bHeld || IsHovered() ? Presentation.ItemStateOutlineWidth : Presentation.ItemBaseOutlineWidth;
	Brush.OutlineSettings.Color = bHeld ? Presentation.GetSelectionOutlineColor(Theme.Accent)
		: IsHovered() ? Theme.Foreground : Theme.Line;
	Border_Slot->SetBrush(Brush);
}

void UPDEquipmentSlotWidget::CaptureAuthoredAppearance()
{
	if (bCapturedAuthoredAppearance || !Border_Slot) return;
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
	AuthoredSlotBrush = Border_Slot->Background;
	AuthoredSlotColor = Border_Slot->GetBrushColor();
	if (Border_Label) AuthoredLabelColor = Border_Label->GetBrushColor();
	bCapturedAuthoredAppearance = true;
}

FReply UPDEquipmentSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (!OwnerScreen || !bHasItem)
	{
		return FReply::Unhandled();
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return OwnerScreen->HandleItemLeftPress(*this, Item, EquipmentSlot, EPDInventoryLocation::Equipment, InMouseEvent);
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		OwnerScreen->ShowItemMenu(Item, EquipmentSlot, true, InMouseEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

FReply UPDEquipmentSlotWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (auto* OwnerScreen = Screen.Get(); OwnerScreen && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return OwnerScreen->HandleItemLeftRelease(*this, Item, EquipmentSlot, EPDInventoryLocation::Equipment, InGeometry, InMouseEvent);
	}
	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UPDEquipmentSlotWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	if (auto* OwnerScreen = Screen.Get()) OwnerScreen->CancelItemPress(*this);
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

FReply UPDEquipmentSlotWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (auto* OwnerScreen = Screen.Get(); OwnerScreen && bHasItem && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return OwnerScreen->HandleItemLeftPress(*this, Item, EquipmentSlot, EPDInventoryLocation::Equipment, InMouseEvent, true);
	}
	return Super::NativeOnMouseButtonDoubleClick(InGeometry, InMouseEvent);
}

void UPDEquipmentSlotWidget::NativeOnDragDetected(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent,
	UDragDropOperation*& OutOperation)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	OutOperation = OwnerScreen && bHasItem ? OwnerScreen->BeginDrag(Item, EquipmentSlot, true) : nullptr;
}

void UPDEquipmentSlotWidget::NativeOnDragEnter(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	Super::NativeOnDragEnter(InGeometry, InDragDropEvent, InOperation);

	const UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	const UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (Operation && OwnerScreen)
	{
		const bool bValid = OwnerScreen->CanDropOnEquipmentSlot(*Operation, EquipmentSlot);
		bInvalidDropPreview = !bValid;
		const FLinearColor Color = PDInventoryUI::GetDropColor(PDInventoryUI::GetTheme(this), bValid);
		if (auto* Preview = Cast<UImage>(GetWidgetFromName(TEXT("Image_Preview"))))
		{
			if (auto* Material = Preview->GetDynamicMaterial()) Material->SetScalarParameterValue(TEXT("Invalid"), bValid ? 0.f : 1.f);
			Preview->SetColorAndOpacity(Color);
			Preview->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else Border_Slot->SetBrushColor(Color);
	}
}

void UPDEquipmentSlotWidget::NativeOnDragLeave(const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	Super::NativeOnDragLeave(InDragDropEvent, InOperation);
	RestoreSlotColor();
}

int32 UPDEquipmentSlotWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, const bool bParentEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, Style, bParentEnabled);
	return bInvalidDropPreview && Border_Slot
		? PDInventoryDropIndicator::Paint(Geometry, Border_Slot->GetCachedGeometry(), Elements, Layer) : Layer;
}

bool UPDEquipmentSlotWidget::NativeOnDrop(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	RestoreSlotColor();

	UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (!Operation || !OwnerScreen)
	{
		return false;
	}

	Operation->bDroppedInsideScreen = true;
	return OwnerScreen->DropOnEquipmentSlot(*Operation, EquipmentSlot);
}

void UPDEquipmentSlotWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	RestoreSlotColor();

	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (OwnerScreen && bHasItem)
	{
		OwnerScreen->ShowTooltip(Item, EPDInventoryLocation::Equipment);
	}
}

void UPDEquipmentSlotWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	RestoreSlotColor();

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->HideTooltip();
	}
}

