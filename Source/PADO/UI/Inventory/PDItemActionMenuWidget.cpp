// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDItemActionMenuWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/VerticalBox.h"
#include "PADO/AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDItemActionMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Button_Hold->OnClicked.AddDynamic(this, &ThisClass::HandleHoldClicked);
	Button_Equip->OnClicked.AddDynamic(this, &ThisClass::HandleEquipClicked);
	Button_Split->OnClicked.AddDynamic(this, &ThisClass::HandleSplitClicked);
	Button_Drop->OnClicked.AddDynamic(this, &ThisClass::HandleDropClicked);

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

	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(this, Item);
	const bool bWeapon = Definition && Definition->IsWeapon();
	const bool bSplittable = !bEquipment && Item.Quantity >= 2;

	auto ShowIf = [](UWidget* Widget, const bool bShow)
	{
		Widget->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	};
	ShowIf(Button_Hold, bEquipment && bWeapon && !bInHeld);
	if (Button_Use)
	{
		// 서버가 다시 검사한다. 여기서는 시간을 들여 쓰는 등록 가능 소모품에만 보인다.
		ShowIf(Button_Use, !bEquipment && Definition && Definition->CanRegisterQuickslot() &&
			Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()) != nullptr);
	}
	ShowIf(Button_Equip, Definition && Definition->IsEquippable());
	ShowIf(Button_Split, bSplittable);
	ShowIf(Button_Drop, true);
	PDInventoryUI::SetButtonLabel(Button_Equip, bEquipment ? PDInventoryUI::GetText(TEXT("Action.Unequip")) : PDInventoryUI::GetText(TEXT("Action.Equip")));

	// 이미 등록된 종류도 번호를 바로 바꿀 수 있고, 등록 해제도 따로 제공한다.
	const bool bCanRegister = !bEquipment && Definition && Definition->CanRegisterQuickslot();
	if (Button_Quickslot)
	{
		ShowIf(Button_Quickslot, bCanRegister);
		PDInventoryUI::SetButtonLabel(Button_Quickslot, RegisteredQuickslot == INDEX_NONE
			? PDInventoryUI::GetText(TEXT("Action.Quickslot"))
			: PDInventoryUI::GetText(TEXT("Action.QuickslotChange")));
	}
	if (Button_QuickslotRemove)
	{
		ShowIf(Button_QuickslotRemove, !bEquipment && RegisteredQuickslot != INDEX_NONE);
		PDInventoryUI::SetButtonLabel(Button_QuickslotRemove, FText::Format(
			PDInventoryUI::GetText(TEXT("Action.QuickslotRemoveNumber")), PDInventoryUI::GetQuickslotKeyText(RegisteredQuickslot, this)));
	}
	if (Panel_QuickslotNumbers)
	{
		Panel_QuickslotNumbers->SetVisibility(ESlateVisibility::Collapsed);
	}
	// 키를 재지정했을 수 있어 열 때마다 번호 버튼 글자를 지금 키로 맞춘다.
	for (int32 Quickslot = 0; Quickslot < QuickslotNumberButtons.Num(); ++Quickslot)
	{
		PDInventoryUI::SetButtonLabel(QuickslotNumberButtons[Quickslot], PDInventoryUI::GetQuickslotKeyText(Quickslot, this));
	}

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

	// 창고 아이템은 정리만 한다. 장착·버리기·퀵슬롯은 인벤토리로 꺼낸 뒤 한다.
	for (UWidget* Widget : { static_cast<UWidget*>(Button_Use.Get()), static_cast<UWidget*>(Button_Hold.Get()), static_cast<UWidget*>(Button_Equip.Get()),
		static_cast<UWidget*>(Button_Drop.Get()), static_cast<UWidget*>(Button_Quickslot.Get()),
		static_cast<UWidget*>(Button_QuickslotRemove.Get()), static_cast<UWidget*>(Panel_QuickslotNumbers.Get()) })
	{
		if (Widget)
		{
			Widget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	Button_Split->SetVisibility(Item.Quantity >= 2 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);

	PositionMenu(MenuPosition);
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
		OwnerScreen->RequestDrop(Item, SlotIndex, bEquipment);
	}
}

