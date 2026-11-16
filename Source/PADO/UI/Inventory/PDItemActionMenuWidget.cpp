// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDItemActionMenuWidget.h"
#include "UI/Common/PDAuthoredButtonAccent.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Engine/World.h"
#include "Core/Station/PDStationGameState.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDItemActionMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UPDAuthoredButtonAccent::BindAll(*this,ActionAccents);
}
void UPDItemActionMenuWidget::NativeDestruct()
{
	for(const auto& Binding:ActionAccents)if(Binding)Binding->Shutdown();
	ActionAccents.Reset();Super::NativeDestruct();
}
int32 UPDItemActionMenuWidget::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,const bool bParentEnabled) const
{
	Layer=Super::NativePaint(Args,Geometry,CullingRect,Elements,Layer,Style,bParentEnabled);
	for(const auto& Binding:ActionAccents)if(Binding)Layer=Binding->Paint(Geometry,Elements,Layer,Style,bParentEnabled);
	return Layer;
}
void UPDItemActionMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Button_Hold->OnClicked.AddDynamic(this, &ThisClass::HandleHoldClicked);
	Button_Equip->OnClicked.AddDynamic(this, &ThisClass::HandleEquipClicked);
	Button_Split->OnClicked.AddDynamic(this, &ThisClass::HandleSplitClicked);
	Button_Drop->OnClicked.AddDynamic(this, &ThisClass::HandleDropClicked);
	if (Button_Sell) Button_Sell->OnClicked.AddDynamic(this, &ThisClass::HandleSellClicked);
	if(Button_UnloadAmmo) Button_UnloadAmmo->OnClicked.AddDynamic(this,&ThisClass::HandleUnloadAmmoClicked);

	PDInventoryUI::SetButtonLabel(Button_Hold, PDInventoryUI::GetText(TEXT("Action.Hold")));
	PDInventoryUI::SetButtonLabel(Button_Split, PDInventoryUI::GetText(TEXT("Action.Split")));
	PDInventoryUI::SetButtonLabel(Button_Drop, PDInventoryUI::GetText(TEXT("Action.Drop")));

	if (Button_Use)
	{
		Button_Use->OnClicked.AddDynamic(this, &ThisClass::HandleUseClicked);
		PDInventoryUI::SetButtonLabel(Button_Use, PDInventoryUI::GetText(TEXT("Action.Use")));
	}

	if (Button_Quickslot)
	{
		Button_Quickslot->OnClicked.AddDynamic(this, &ThisClass::HandleQuickslotClicked);
	}
	if (Button_QuickslotRemove)
	{
		Button_QuickslotRemove->OnClicked.AddDynamic(this, &ThisClass::HandleQuickslotRemoveClicked);
	}

	QuickslotNumberButtons = {Button_Quickslot3, Button_Quickslot4, Button_Quickslot5, Button_Quickslot6};
	if (QuickslotNumberButtons.Num() == 4)
	{
		QuickslotNumberButtons[0]->OnClicked.AddDynamic(this, &ThisClass::HandleQuickslotNumber0Clicked);
		QuickslotNumberButtons[1]->OnClicked.AddDynamic(this, &ThisClass::HandleQuickslotNumber1Clicked);
		QuickslotNumberButtons[2]->OnClicked.AddDynamic(this, &ThisClass::HandleQuickslotNumber2Clicked);
		QuickslotNumberButtons[3]->OnClicked.AddDynamic(this, &ThisClass::HandleQuickslotNumber3Clicked);
	}
}

void UPDItemActionMenuWidget::HandleUseClicked()
{
	OnDismissed.Broadcast();
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->RequestUse(Item, SlotIndex);
	}
}

void UPDItemActionMenuWidget::Configure(
	UPDInventoryScreenWidget* InScreen,
	const FPDItemInstance& InItem,
	const int32 InSlot,
	const bool bInEquipment,
	const bool bInHeld,
	const int32 InRegisteredQuickslot,
	const FVector2D& Position)
{
	Screen = InScreen;
	Item = InItem;
	SlotIndex = InSlot;
	bEquipment = bInEquipment;
	bStash = false;
	RegisteredQuickslot = InRegisteredQuickslot;
	bPickingQuickslot = false;
	MenuPosition = Position;
	RefreshItemHeader();

	ApplyActions(PDItemPresentation::MakeActions(this, Item, bEquipment, bInHeld, false,
		RegisteredQuickslot, GetOwningLocalPlayer()));

	if (Panel_QuickslotNumbers)
	{
		Panel_QuickslotNumbers->SetVisibility(ESlateVisibility::Collapsed);
	}
	// 키를 재지정했을 수 있어 열 때마다 번호 버튼 글자를 지금 키로 맞춘다.
	for (int32 Quickslot = 0; Quickslot < QuickslotNumberButtons.Num(); ++Quickslot)
	{
		PDInventoryUI::SetButtonLabel(QuickslotNumberButtons[Quickslot], PDInventoryUI::GetQuickslotKeyText(Quickslot, this));
	}

	RefreshSaleAction();
	PositionMenu(MenuPosition);
}

void UPDItemActionMenuWidget::ConfigureForStash(
	UPDInventoryScreenWidget* InScreen,
	const FPDItemInstance& InItem,
	const int32 InStashSlot,
	const FVector2D& Position)
{
	Screen = InScreen;
	Item = InItem;
	SlotIndex = InStashSlot;
	bEquipment = false;
	bStash = true;
	RegisteredQuickslot = INDEX_NONE;
	bPickingQuickslot = false;
	MenuPosition = Position;
	RefreshItemHeader();

	ApplyActions(PDItemPresentation::MakeActions(this, Item, false, false, true));
	if (Panel_QuickslotNumbers) Panel_QuickslotNumbers->SetVisibility(ESlateVisibility::Collapsed);

	RefreshSaleAction();
	PositionMenu(MenuPosition);
}

void UPDItemActionMenuWidget::RefreshItemHeader()
{
	const auto* Definition = PDInventoryUI::FindDefinition(this, Item);
	if (auto* Name = Cast<UTextBlock>(GetWidgetFromName(TEXT("Text_ItemName"))))
		Name->SetText(PDInventoryUI::GetDisplayName(Definition, Item));
	if (auto* Category = Cast<UTextBlock>(GetWidgetFromName(TEXT("Text_ItemCategory"))))
		Category->SetText(PDItemPresentation::MakeCategory(Definition));
	if (auto* Icon = Cast<UImage>(GetWidgetFromName(TEXT("Image_ItemIcon"))))
		PDItemPresentation::SetItemIcon(*Icon, PDItemPresentation::ResolveItemIcon(Definition));
}

void UPDItemActionMenuWidget::RefreshSaleAction()
{
	if(Button_UnloadAmmo)
	{
		Button_UnloadAmmo->SetVisibility(!bEquipment && Item.LoadedAmmo>0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		PDInventoryUI::SetButtonLabel(Button_UnloadAmmo,NSLOCTEXT("PADO.Inventory","UnloadAmmo","탄약 비우기"));
	}
	if (!Button_Sell) return;
	const auto* OwnerScreen = Screen.Get();
	const int64 Price = !bEquipment && OwnerScreen ? OwnerScreen->GetInventorySaleUnitPrice(Item) : 0;
	const bool bStation = GetWorld() && GetWorld()->GetGameState<APDStationGameState>();
	Button_Sell->SetVisibility(!bEquipment && bStation ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (auto* Sale = GetWidgetFromName(TEXT("Panel_Sale"))) Sale->SetVisibility(Button_Sell->GetVisibility());
	Button_Sell->SetIsEnabled(Price > 0);
	Button_Sell->SetToolTipText(Price > 0 ? FText::GetEmpty() : NSLOCTEXT("PADO.Inventory", "CannotSellReason", "판매할 수 없는 물품이거나 지금은 거래할 수 없습니다. 장전된 무기는 탄약을 먼저 비워 주세요."));
	PDInventoryUI::SetButtonLabel(Button_Sell, Price > 0 ? FText::Format(NSLOCTEXT("PADO.Inventory", "SellMenu", "판매 (+{0})    S"),
		FText::AsNumber(Price * static_cast<int64>(FMath::Max(Item.Quantity, 1)))) : NSLOCTEXT("PADO.Inventory", "CannotSell", "판매 불가"));
}

void UPDItemActionMenuWidget::HandleUnloadAmmoClicked()
{
	const auto Copy=Item;const int32 SourceIndex=SlotIndex;const bool Stash=bStash;
	OnDismissed.Broadcast();
	if(auto* Owner=Screen.Get()) Owner->RequestUnloadAmmo(Copy,SourceIndex,Stash);
}

void UPDItemActionMenuWidget::RequestSale()
{
	if (!Button_Sell || !Button_Sell->IsVisible() || !Button_Sell->GetIsEnabled()) return;
	HandleSellClicked();
}

void UPDItemActionMenuWidget::HandleSellClicked()
{
	if (auto* OwnerScreen = Screen.Get(); OwnerScreen && !bEquipment)
	{
		// Dismissal changes focus only; copy the item before presenting the modal.
		const auto SaleItem = Item;
		const int32 SaleSlot = SlotIndex;
		const bool bSaleStash = bStash;
		OnDismissed.Broadcast();
		OwnerScreen->RequestInventorySale(SaleItem, SaleSlot, bSaleStash);
	}
}

void UPDItemActionMenuWidget::ApplyActions(const FPDItemActionData& Data)
{
	const auto Show = [](UWidget* Widget, bool bVisible)
	{
		if (Widget) Widget->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	};
	Show(Button_Hold, Data.bHold); Show(Button_Use, Data.bUse); Show(Button_Equip, Data.bEquip);
	Show(Button_Split, Data.bSplit); Show(Button_Drop, Data.bDrop);
	Show(Button_Quickslot, Data.bQuickslot); Show(Button_QuickslotRemove, Data.bQuickslotRemove);
	PDInventoryUI::SetButtonLabel(Button_Equip, Data.EquipLabel);
	if (Button_Quickslot) PDInventoryUI::SetButtonLabel(Button_Quickslot, Data.QuickslotLabel);
	if (Button_QuickslotRemove) PDInventoryUI::SetButtonLabel(Button_QuickslotRemove, Data.QuickslotRemoveLabel);
}

void UPDItemActionMenuWidget::PositionMenu(const FVector2D& Position)
{
	// 화면 밖으로 넘어가지 않게 메뉴 크기만큼 안쪽으로 당긴다.
	UCanvasPanelSlot* MenuSlot = Cast<UCanvasPanelSlot>(Panel_Menu->Slot);
	if (!MenuSlot)
	{
		return;
	}

	Panel_Menu->ForceLayoutPrepass();
	const FVector2D MenuSize = Panel_Menu->GetDesiredSize();
	const FVector2D ViewportSize = UWidgetLayoutLibrary::GetViewportSize(this) / FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), KINDA_SMALL_NUMBER);
	FVector2D Clamped = Position;
	Clamped.X = FMath::Clamp(Clamped.X, 0.0f, FMath::Max(ViewportSize.X - MenuSize.X, 0.0f));
	Clamped.Y = FMath::Clamp(Clamped.Y, 0.0f, FMath::Max(ViewportSize.Y - MenuSize.Y, 0.0f));
	MenuSlot->SetPosition(Clamped);
}

FReply UPDItemActionMenuWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 버튼은 자기 클릭을 먹으므로 여기 오는 클릭은 바깥 판이나 메뉴 상자 배경이다. 바깥일 때만 닫는다.
	const FGeometry MenuGeometry = Panel_Menu->GetCachedGeometry();
	const FVector2D Local = MenuGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	const FVector2D Size = MenuGeometry.GetLocalSize();
	if (Local.X >= 0.0f && Local.Y >= 0.0f && Local.X <= Size.X && Local.Y <= Size.Y)
	{
		return FReply::Unhandled();
	}

	OnDismissed.Broadcast();
	return FReply::Handled();
}

void UPDItemActionMenuWidget::HandleHoldClicked()
{
	OnDismissed.Broadcast();
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->RequestHold(SlotIndex);
	}
}

void UPDItemActionMenuWidget::HandleEquipClicked()
{
	OnDismissed.Broadcast();
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		if (bEquipment)
		{
			OwnerScreen->RequestUnequip(Item, SlotIndex);
		}
		else
		{
			OwnerScreen->RequestEquip(Item, SlotIndex);
		}
	}
}

void UPDItemActionMenuWidget::HandleSplitClicked()
{
	OnDismissed.Broadcast();
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		if (bStash)
		{
			OwnerScreen->RequestStashSplit(Item, SlotIndex);
		}
		else
		{
			OwnerScreen->RequestSplit(Item, SlotIndex);
		}
	}
}

void UPDItemActionMenuWidget::HandleQuickslotClicked()
{
	// 번호 버튼을 펼친다. 번호 버튼이나 3~6번 키로 등록한다.
	bPickingQuickslot = true;
	if (Panel_QuickslotNumbers)
	{
		Panel_QuickslotNumbers->SetVisibility(ESlateVisibility::Visible);
	}
	PositionMenu(MenuPosition);

	// 버튼이 가져간 키보드 초점을 화면에 돌려준다. 그래야 3~6번 키가 화면에 닿는다.
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->SetFocus();
	}
}

void UPDItemActionMenuWidget::HandleQuickslotRemoveClicked()
{
	OnDismissed.Broadcast();
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->RequestUnregisterQuickslot(RegisteredQuickslot);
	}
}

void UPDItemActionMenuWidget::HandleQuickslotNumber0Clicked()
{
	RegisterQuickslot(0);
}

void UPDItemActionMenuWidget::HandleQuickslotNumber1Clicked()
{
	RegisterQuickslot(1);
}

void UPDItemActionMenuWidget::HandleQuickslotNumber2Clicked()
{
	RegisterQuickslot(2);
}

void UPDItemActionMenuWidget::HandleQuickslotNumber3Clicked()
{
	RegisterQuickslot(3);
}

void UPDItemActionMenuWidget::RegisterQuickslot(const int32 Quickslot)
{
	OnDismissed.Broadcast();
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->RequestRegisterQuickslot(Item, SlotIndex, Quickslot);
	}
}

void UPDItemActionMenuWidget::HandleDropClicked()
{
	OnDismissed.Broadcast();
	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		if (bStash) OwnerScreen->RequestStashDrop(Item, SlotIndex);
		else OwnerScreen->RequestDrop(Item, SlotIndex, bEquipment);
	}
}

