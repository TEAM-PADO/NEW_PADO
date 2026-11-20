// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryItemWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Widgets/SWidget.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "GameFramework/PlayerController.h"

void UPDInventoryItemWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	// A declared base brush must not erase selection/hover already set before first construction.
	if (bCapturedBackgroundBrush) RefreshBackground();
	PDUIAccent::UseSurfaceGeometry(*this, TEXT("FX_Interaction"));
}

int32 UPDInventoryItemWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry,
	const FSlateRect& CullingRect, FSlateWindowElementList& Elements, const int32 Layer,
	const FWidgetStyle& Style, const bool bParentEnabled) const
{
	const int32 Painted = Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, Style, bParentEnabled);
	return Border_Background && !bUnrevealed ? PDUIAccent::PaintSurface(*this, TEXT("FX_Interaction"), Geometry,
		Border_Background->GetPaintSpaceGeometry(), Border_Background->Background, Elements, Painted, Style,
		bParentEnabled && GetIsEnabled()) : Painted;
}

void UPDInventoryItemWidget::ResetPresentation()
{
	if (auto* OwnerScreen = Screen.Get()) OwnerScreen->CancelItemPress(*this);
	Screen.Reset();
	// Removing a hovered Slate widget need not deliver mouse leave. Clear it before pooling.
	if (IsHovered()) if (auto Slate = GetCachedWidget()) Slate->OnMouseLeave(FPointerEvent());
	ResetLootMotion();
	AccentMotion.Reset(*this);
	bBound = false;
	bSelected = false;
	bPreviewHovered = false;
	bFromContainer = bStashTile = bFromSafePocket = bUnrevealed = bHighlighted = false;
	BoundLocation.Reset();
	DisplayedQuickslot = MIN_int32;
	bPreviewConfigured = false;
	OnExternalDrag.Unbind();
	OnExternalDoubleClick.Unbind();
	OnExternalClick.Unbind();
	SetToolTip(nullptr);
}

void UPDInventoryItemWidget::ApplyViewData(UPDInventoryScreenWidget* InScreen, const FPDInventoryItemViewData& Row, const float InCellSize)
{
	if (BoundLocation.IsSet() && BoundLocation.GetValue() != static_cast<uint8>(Row.Location)) ResetPresentation();
	UpdateBinding(InScreen, Row.GetDisplayItem(), Row.SlotIndex, InCellSize, true);
	BoundLocation = static_cast<uint8>(Row.Location);
	if (Row.Location == EPDInventoryLocation::LootContainer) SetContainerState(Row.bUnrevealed, Row.bRevealing, Row.bHighlight);
	else if (Row.Location == EPDInventoryLocation::Stash) SetStashState();
	else if (Row.Location == EPDInventoryLocation::SafePocket) SetSafePocketState();
	else SetQuickslot(Row.Quickslot, Row.bHeld);
}

void UPDInventoryItemWidget::Setup(
	UPDInventoryScreenWidget* InScreen, const FPDItemInstance& InItem, const int32 InSlotIndex,
	const float InCellSize, const bool bShowTooltip)
{
	// Explicit setup also reapplies designer/presentation changes; data refreshes use UpdateBinding.
	bBound = false;
	UpdateBinding(InScreen, InItem, InSlotIndex, InCellSize, bShowTooltip);
}

void UPDInventoryItemWidget::UpdateBinding(
	UPDInventoryScreenWidget* InScreen,
	const FPDItemInstance& InItem,
	const int32 InSlotIndex,
	const float InCellSize, const bool bShowTooltip)
{
	const bool bNewBinding = !bBound || Screen.Get() != InScreen || Item.InstanceId != InItem.InstanceId || Item.ItemId != InItem.ItemId;
	const bool bItemChanged = Item != InItem;
	const bool bTooltipChanged = bShowStandaloneTooltip != (!InScreen && bShowTooltip);
	if (bNewBinding) ResetPresentation();
	Screen = InScreen;
	Item = InItem;
	SlotIndex = InSlotIndex;
	bBound = true;
	bShowStandaloneTooltip = !InScreen && bShowTooltip;

	// 끄는 모양에는 캔버스 슬롯이 없으므로 루트 크기가 유일한 크기 근거다.
	if (SizeBox_Root->GetWidthOverride() != InCellSize) SizeBox_Root->SetWidthOverride(InCellSize);
	if (SizeBox_Root->GetHeightOverride() != InCellSize) SizeBox_Root->SetHeightOverride(InCellSize);
	if (bTooltipChanged && !bShowStandaloneTooltip) SetToolTip(nullptr);
	if (bNewBinding || bItemChanged || bTooltipChanged) RefreshItemContents(bNewBinding);
	if (bNewBinding) SetQuickslot(INDEX_NONE, false);
}

void UPDInventoryItemWidget::RefreshItemContents(const bool bFull)
{
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);
	if (bFull)
	{
		if (auto* InfoStrip = GetWidgetFromName(TEXT("InfoStripSize"))) InfoStrip->SetVisibility(ESlateVisibility::HitTestInvisible);

		CaptureAuthoredAppearance();
		ItemColor = PDInventoryUI::GetPresentation(this).bUseItemTypeBackground
			? PDInventoryUI::GetItemColor(Definition, this) : AuthoredBackgroundColor;
		RefreshBackground();

		if (UTexture2D* Icon = PDItemPresentation::ResolveItemIcon(Definition))
		{
			PDItemPresentation::SetItemIcon(*Image_Icon, Icon);
			Image_Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Image_Icon->SetVisibility(ESlateVisibility::Collapsed);
		}

		if (Text_Label)
		{
			Text_Label->SetText(PDInventoryUI::GetDisplayName(Definition, Item));
			Text_Label->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		if (Text_Category)
		{
			Text_Category->SetText(PDItemPresentation::MakeCategory(Definition));
			Text_Category->SetVisibility(GetWidgetFromName(TEXT("Image_Category")) ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
		if (auto* NamePlate = GetWidgetFromName(TEXT("NamePlate")))
			NamePlate->SetVisibility(PDItemPresentation::ResolveItemIcon(Definition) ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		if (auto* CategoryIcon = Cast<UImage>(GetWidgetFromName(TEXT("Image_Category"))))
		{
			UTexture2D* Texture = PDItemPresentation::ResolveCategoryIcon(this, Definition);
			if (Texture) CategoryIcon->SetBrushFromTexture(Texture);
			CategoryIcon->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			CategoryIcon->SetToolTipText(PDItemPresentation::MakeCategory(Definition));
		}
	}

	if (Text_Count && !bUnrevealed)
	{
		const FText CornerText = PDInventoryUI::GetCornerText(Definition, Item);
		Text_Count->SetText(CornerText);
		Text_Count->SetVisibility(CornerText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (bShowStandaloneTooltip && !bUnrevealed)
	{
		if (auto* Info = Cast<UPDItemTooltipWidget>(GetToolTip()))
		{
			Info->Configure(Item, INDEX_NONE, false);
			return;
		}
		if (const auto TooltipClass = PDInventoryUI::GetPresentation(this).TooltipClass.LoadSynchronous())
		{
			if (auto* Info = CreateWidget<UPDItemTooltipWidget>(this, TooltipClass))
			{
				Info->Configure(Item, INDEX_NONE, false);
				SetToolTip(Info);
			}
		}
	}
}

void UPDInventoryItemWidget::SetupPreview(const FPDItemInstance& InItem, const FText& Name, UTexture2D* Icon, const float InCellSize)
{
	if (bPreviewConfigured && Item == InItem && PreviewName.EqualTo(Name) && PreviewIcon.Get() == Icon
		&& SizeBox_Root->GetWidthOverride() == InCellSize && SizeBox_Root->GetHeightOverride() == InCellSize) return;
	UpdateBinding(nullptr, InItem, INDEX_NONE, InCellSize, false);
	bPreviewConfigured = true;
	PreviewName = Name;
	PreviewIcon = Icon;
	if (Text_Label) Text_Label->SetText(Name);
	if (Text_Count) Text_Count->SetVisibility(ESlateVisibility::Collapsed);
	if (Icon) PDItemPresentation::SetItemIcon(*Image_Icon, Icon);
	Image_Icon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	SetToolTip(nullptr);
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UPDInventoryItemWidget::SetQuickslot(const int32 Quickslot, const bool bHeld)
{
	if (!Key_Quickslot) return;
	const FKey Key = PDInventoryUI::GetQuickslotKey(Quickslot, this);
	if (Key_Quickslot->Key != Key) Key_Quickslot->SetKey(Key);
	if (DisplayedQuickslot == Quickslot) return;
	DisplayedQuickslot = Quickslot;
	Key_Quickslot->SetVisibility(Quickslot == INDEX_NONE ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UPDInventoryItemWidget::SetSelected(const bool bInSelected)
{
	if (bSelected == bInSelected) return;
	const bool bNewSelection = bInSelected && !bSelected;
	bSelected = bInSelected;
	RefreshBackground();
	AccentMotion.SetItemState(*this, bSelected && !bUnrevealed, (IsHovered() || bPreviewHovered) && !bUnrevealed, bNewSelection && !bUnrevealed);
}

void UPDInventoryItemWidget::SetPreviewHovered(const bool bHovered)
{
	const bool bEntered = bHovered && !bPreviewHovered;
	bPreviewHovered = bHovered;
	RefreshBackground();
	AccentMotion.SetItemState(*this, bSelected && !bUnrevealed, (IsHovered() || bHovered) && !bUnrevealed, bEntered && !bUnrevealed);
}

void UPDInventoryItemWidget::NativeDestruct()
{
	ResetLootMotion();
	AccentMotion.Reset(*this);
	Super::NativeDestruct();
}

void UPDInventoryItemWidget::SetContainerState(const bool bInUnrevealed, const bool bInRevealing, const bool bHighlight)
{
	const bool bNextSearching = bInUnrevealed && bInRevealing;
	if (bFromContainer && !bStashTile && bUnrevealed == bInUnrevealed && bSearching == bNextSearching && bHighlighted == bHighlight) return;
	const bool bWasUnrevealed = bUnrevealed;
	if (bUnrevealed != bInUnrevealed || bSearching != bNextSearching) ResetLootMotion();
	bFromContainer = true;
	bUnrevealed = bInUnrevealed;
	bSearching = bNextSearching;
	bHighlighted = bHighlight;
	if (bWasUnrevealed && !bUnrevealed) RefreshItemContents(true);
	if (auto* InfoStrip = GetWidgetFromName(TEXT("InfoStripSize"))) InfoStrip->SetVisibility(bUnrevealed ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (auto* Search = GetWidgetFromName(TEXT("Panel_Searching"))) Search->SetVisibility(bSearching ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (auto* Unknown = GetWidgetFromName(TEXT("Text_Unidentified"))) Unknown->SetVisibility(bUnrevealed && !bSearching ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	if (bUnrevealed)
	{
		AccentMotion.Reset(*this);
		SetToolTip(nullptr);
		if (UWidget* CategoryIcon = GetWidgetFromName(TEXT("Image_Category"))) CategoryIcon->SetVisibility(ESlateVisibility::Collapsed);
		if (Text_Category) Text_Category->SetVisibility(ESlateVisibility::Collapsed);
		// 정체를 모르면 이름·아이콘·수량을 모두 가린다.
		ItemColor = PDInventoryUI::GetUnrevealedItemColor(this);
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
	else
	{
		ItemColor = PDInventoryUI::GetPresentation(this).bUseItemTypeBackground
			? PDInventoryUI::GetItemColor(PDInventoryUI::FindDefinition(this, Item), this) : AuthoredBackgroundColor;
		if (bHighlight) ItemColor = FLinearColor::LerpUsingHSV(ItemColor, PDInventoryUI::GetRevealHighlightColor(this),
			PDInventoryUI::GetPresentation(this).RevealHighlightBlend);
	}
	RefreshBackground();
	if (bSearching) { UpdateLootVisuals(FPlatformTime::Seconds()); EnsureLootMotionTimer(); }
}

void UPDInventoryItemWidget::SetStashState()
{
	bFromContainer = true;
	bStashTile = true;
}

void UPDInventoryItemWidget::RefreshBackground()
{
	CaptureAuthoredAppearance();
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
	FSlateBrush Brush = AuthoredBackgroundBrush;
	if (bSelected || (Presentation.bShowItemHoverOutline && (IsHovered() || bPreviewHovered)))
	{
		const bool bStaticHover = Presentation.bShowItemHoverOutline && (IsHovered() || bPreviewHovered) && !bUnrevealed;
		Brush.OutlineSettings.Width = bSelected || bStaticHover
			? Presentation.ItemStateOutlineWidth : Presentation.ItemBaseOutlineWidth;
		if (bSelected)
		{
			const FLinearColor Fallback = Presentation.GetSelectionOutlineColor(Theme.Accent);
			Brush.OutlineSettings.Color = Presentation.bUseSharedAppearance ? SelectionOutline.Resolve(*this, Fallback) : Fallback;
		}
		else Brush.OutlineSettings.Color = bStaticHover ? Theme.Foreground : Theme.Line;
	}
	Border_Background->SetBrush(Brush);
	const bool bAttention = (IsHovered() || bPreviewHovered) && !bUnrevealed;
	Border_Background->SetBrushColor(bSelected ? Selection : bAttention ? FMath::Lerp(ItemColor, Theme.Foreground, Presentation.HoverTintBlend) : ItemColor);
}

void UPDInventoryItemWidget::CaptureAuthoredAppearance()
{
	if (bCapturedBackgroundBrush) return;
	// Preview widgets may not receive OnInitialized without a player context.
	ApplyPresentationAppearance();
	AuthoredBackgroundBrush = Border_Background->Background;
	AuthoredBackgroundColor = Border_Background->GetBrushColor();
	AuthoredIconScale = Image_Icon->GetRenderTransform().Scale;
	AuthoredIconOpacity = Image_Icon->GetRenderOpacity();
	bCapturedBackgroundBrush = true;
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

EPDInventoryLocation UPDInventoryItemWidget::GetItemLocation() const
{
	if (bFromSafePocket) return EPDInventoryLocation::SafePocket;
	if (bStashTile) return EPDInventoryLocation::Stash;
	return bFromContainer ? EPDInventoryLocation::LootContainer : EPDInventoryLocation::Inventory;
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
		return OwnerScreen->HandleItemLeftPress(*this, Item, SlotIndex, GetItemLocation(), InMouseEvent);
	}

	// Revealed items use one menu with their real source location. Safe-pocket withdrawal keeps its shortcut.
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton && bFromSafePocket)
	{
		OwnerScreen->WithdrawSafePocket(Item, true);
		return FReply::Handled();
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		OwnerScreen->ShowItemMenuAtLocation(Item, SlotIndex, GetItemLocation(), InMouseEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

FReply UPDInventoryItemWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (auto* OwnerScreen = Screen.Get(); OwnerScreen && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return OwnerScreen->HandleItemLeftRelease(*this, Item, SlotIndex, GetItemLocation(), InGeometry, InMouseEvent);
	}
	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UPDInventoryItemWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	if (auto* OwnerScreen = Screen.Get()) OwnerScreen->CancelItemPress(*this);
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

FReply UPDInventoryItemWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (OwnerScreen && !bUnrevealed && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return OwnerScreen->HandleItemLeftPress(*this, Item, SlotIndex, GetItemLocation(), InMouseEvent, true);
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
	AccentMotion.SetItemState(*this, bSelected && !bUnrevealed, !bUnrevealed, !bUnrevealed);

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get(); OwnerScreen && !bUnrevealed)
	{
		OwnerScreen->ShowTooltip(Item, GetItemLocation());
	}
}

void UPDInventoryItemWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	RefreshBackground();
	AccentMotion.SetItemState(*this, bSelected && !bUnrevealed, bPreviewHovered && !bUnrevealed, false);

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->HideTooltip();
	}
}

void UPDInventoryItemWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UpdateLootVisuals(FPlatformTime::Seconds());
	EnsureLootMotionTimer();
}

void UPDInventoryItemWidget::ResetLootMotion()
{
	if (auto Handle = LootMotionTimer.Pin())
		if (auto Slate = GetCachedWidget()) Slate->UnRegisterActiveTimer(Handle.ToSharedRef());
	LootMotionTimer.Reset();
	bSearching = false;
	DiscoveryStartedAt = -1.;
	for (const FName Name : {FName(TEXT("FX_Discovery")), FName(TEXT("Panel_Searching")), FName(TEXT("Text_Unidentified"))})
		if (auto* Part = GetWidgetFromName(Name)) Part->SetVisibility(ESlateVisibility::Collapsed);
	if (bCapturedBackgroundBrush && Image_Icon)
	{
		Image_Icon->SetRenderOpacity(AuthoredIconOpacity);
		Image_Icon->SetRenderScale(AuthoredIconScale);
	}
}

void UPDInventoryItemWidget::PlayDiscovery(const double StartedAt, const FLinearColor ColorOverride)
{
	if (bUnrevealed || !bFromContainer || bStashTile) return;
	DiscoveryStartedAt = StartedAt;
	ActiveDiscoveryColor = ColorOverride.A > 0.f ? ColorOverride : DiscoveryColor;
	UpdateLootVisuals(FPlatformTime::Seconds());
	EnsureLootMotionTimer();
}

void UPDInventoryItemWidget::EnsureLootMotionTimer()
{
	if ((!bSearching && DiscoveryStartedAt < 0.) || LootMotionTimer.IsValid()) return;
	if (auto Slate = GetCachedWidget())
	{
		TWeakObjectPtr<UPDInventoryItemWidget> WeakThis(this);
		LootMotionTimer = Slate->RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda(
			[WeakThis](double, float)
			{
				auto* Tile = WeakThis.Get();
				if (!Tile) return EActiveTimerReturnType::Stop;
				Tile->UpdateLootVisuals(FPlatformTime::Seconds());
				return Tile->bSearching || Tile->DiscoveryStartedAt >= 0.
					? EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
			}));
	}
}

void UPDInventoryItemWidget::UpdateLootVisuals(const double Now)
{
	if (bSearching)
	{
		if (auto* Sweep = Cast<UImage>(GetWidgetFromName(TEXT("Panel_Searching"))))
		{
			const auto* OwnerScreen = Screen.Get();
			const auto* Container = OwnerScreen ? OwnerScreen->GetOpenedContainer() : nullptr;
			const auto* Controller = GetOwningPlayer();
			FGuid RevealingId; float Remaining = 0.f;
			if (Container && Container->GetRevealProgress(Controller ? Controller->PlayerState : nullptr, RevealingId, Remaining)
				&& RevealingId == Item.InstanceId)
				if (auto* Material = Sweep->GetDynamicMaterial())
					Material->SetScalarParameterValue(TEXT("Phase"), FMath::Clamp(1.f - Remaining / FMath::Max(.01f, Container->GetRevealSecondsPerItem()), 0.f, 1.f));
		}
	}
	if (DiscoveryStartedAt < 0.) return;
	const float Phase = FMath::Clamp(float((Now - DiscoveryStartedAt) / FMath::Max(.05f, DiscoverySeconds)), 0.f, 1.f);
	auto* Image = Cast<UImage>(GetWidgetFromName(TEXT("FX_Discovery")));
	if (Phase >= 1.f)
	{
		DiscoveryStartedAt = -1.;
		if (Image) Image->SetVisibility(ESlateVisibility::Collapsed);
		Image_Icon->SetRenderOpacity(AuthoredIconOpacity);
		Image_Icon->SetRenderScale(AuthoredIconScale);
		return;
	}
	const float Appear = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Phase / FMath::Max(UE_SMALL_NUMBER,DiscoveryRevealFraction), 0.f, 1.f));
	Image_Icon->SetRenderOpacity(AuthoredIconOpacity * FMath::Lerp(DiscoveryStartOpacity, 1.f, Appear));
	Image_Icon->SetRenderScale(AuthoredIconScale * FMath::Lerp(DiscoveryStartScale, 1.f, Appear));
	if (Image)
	{
		Image->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (auto* Material = Image->GetDynamicMaterial())
		{
			Material->SetScalarParameterValue(TEXT("Phase"), Phase);
			Material->SetScalarParameterValue(TEXT("Strength"), DiscoveryStrength);
			Material->SetVectorParameterValue(TEXT("Accent"), ActiveDiscoveryColor);
		}
	}
}

