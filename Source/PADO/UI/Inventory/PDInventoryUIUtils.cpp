// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryUIUtils.h"

#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "UI/Inventory/PDInventoryUISettings.h"

#define LOCTEXT_NAMESPACE "PDInventoryUI"

namespace PDInventoryUI
{
	namespace
	{
		UTextBlock* FindFirstTextBlock(UWidget* Widget)
		{
			if (UTextBlock* Text = Cast<UTextBlock>(Widget))
			{
				return Text;
			}

			if (const UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
				{
					if (UTextBlock* Text = FindFirstTextBlock(Panel->GetChildAt(Index)))
					{
						return Text;
					}
				}
			}
			return nullptr;
		}
	}

	const UPDItemDefinition* FindDefinition(const UObject* WorldContext, const FPDItemInstance& Item)
	{
		const UPDItemCatalog* Catalog = UPDItemCatalogSubsystem::GetCatalog(WorldContext);
		return Catalog ? Catalog->FindDefinition(Item.ItemId) : nullptr;
	}

	FText GetDisplayName(const UPDItemDefinition* Definition, const FPDItemInstance& Item)
	{
		if (Definition && !Definition->DisplayName.IsEmpty())
		{
			return Definition->DisplayName;
		}
		return FText::FromName(Item.ItemId.GetTagName());
	}

	FText GetAmmoDisplayName(const UObject* WorldContext, const FGameplayTag& AmmoItemId)
	{
		const UPDItemCatalog* Catalog = UPDItemCatalogSubsystem::GetCatalog(WorldContext);
		const UPDItemDefinition* Definition = Catalog ? Catalog->FindDefinition(AmmoItemId) : nullptr;
		if (Definition && !Definition->DisplayName.IsEmpty())
		{
			return Definition->DisplayName;
		}
		return FText::FromName(AmmoItemId.GetTagName());
	}

	FLinearColor GetItemColor(const UPDItemDefinition* Definition)
	{
		const UPDInventoryUISettings* Settings = GetDefault<UPDInventoryUISettings>();
		if (Definition && Definition->IsWeapon())
		{
			return Settings->WeaponColor;
		}
		if (Definition && Definition->FindTrait<UPDItemAmmoTrait>())
		{
			return Settings->AmmoColor;
		}
		return Settings->DefaultItemColor;
	}

	const UPDItemMagazineTrait* FindMagazine(const UPDItemDefinition* Definition)
	{
		return Definition ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr;
	}

	FText GetCornerText(const UPDItemDefinition* Definition, const FPDItemInstance& Item)
	{
		if (const UPDItemMagazineTrait* Magazine = FindMagazine(Definition))
		{
			return FText::Format(LOCTEXT("LoadedAmmo", "{0}/{1}"), FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity));
		}
		if (Item.Quantity > 1)
		{
			return FText::AsNumber(Item.Quantity);
		}
		return FText::GetEmpty();
	}

	FText DescribeResult(const FPDInventoryCommandResult& Result)
	{
		switch (Result.Status)
		{
		case EPDInventoryCommandStatus::Applied:
			return FText::GetEmpty();
		case EPDInventoryCommandStatus::Stale:
			return LOCTEXT("Stale", "그사이 내용이 바뀌어 취소했습니다. 다시 시도하세요.");
		case EPDInventoryCommandStatus::NotAllowed:
			return LOCTEXT("NotAllowed", "지금은 할 수 없습니다.");
		case EPDInventoryCommandStatus::NotReady:
			return LOCTEXT("NotReady", "인벤토리가 아직 준비되지 않았습니다.");
		case EPDInventoryCommandStatus::DropFailed:
			return LOCTEXT("DropFailed", "바닥에 내려놓지 못했습니다.");
		case EPDInventoryCommandStatus::Rejected:
		default:
			break;
		}

		switch (Result.ContainerResult)
		{
		case EPDItemContainerResult::NotEnoughSlots:
			return LOCTEXT("NotEnoughSlots", "빈 칸이 없습니다.");
		case EPDItemContainerResult::OverWeight:
			return LOCTEXT("OverWeight", "무게 한도를 넘습니다.");
		case EPDItemContainerResult::StackFull:
			return LOCTEXT("StackFull", "더 쌓을 수 없습니다.");
		case EPDItemContainerResult::NotStackable:
			return LOCTEXT("NotStackable", "쌓을 수 없는 아이템입니다.");
		case EPDItemContainerResult::NotEnoughQuantity:
			return LOCTEXT("NotEnoughQuantity", "수량이 모자랍니다.");
		case EPDItemContainerResult::UnknownItem:
			return LOCTEXT("UnknownItem", "알 수 없는 아이템입니다.");
		case EPDItemContainerResult::InvalidRequest:
		default:
			return LOCTEXT("InvalidRequest", "할 수 없는 조작입니다.");
		}
	}

	void SetButtonLabel(UButton* Button, const FText& Label)
	{
		if (UTextBlock* Text = FindButtonLabel(Button))
		{
			Text->SetText(Label);
		}
	}

	UTextBlock* FindButtonLabel(UButton* Button)
	{
		return Button ? FindFirstTextBlock(Button->GetContent()) : nullptr;
	}

	FText GetQuickslotKeyText(const int32 Quickslot)
	{
		// 퀵슬롯은 1·2번(장착칸) 다음인 3번 키부터다.
		return FText::AsNumber(Quickslot + 3);
	}
}

#undef LOCTEXT_NAMESPACE
