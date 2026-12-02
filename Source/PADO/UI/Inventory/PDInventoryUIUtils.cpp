// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryUIUtils.h"

#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "InputAction.h"
#include "Internationalization/StringTableRegistry.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/PDUISettings.h"

namespace PDInventoryUI
{
	const UPDInventoryPresentation& GetPresentation(const UObject* Object)
	{
		bool bHasProvider = false;
		for (const UObject* Outer = Object; Outer; Outer = Outer->GetOuter())
		{
			if (const auto* Provider = Cast<IPDInventoryPresentationProvider>(Outer))
			{
				bHasProvider = true;
				if (const UPDInventoryPresentation* Presentation = Provider->GetInventoryPresentationOverride().LoadSynchronous())
					return *Presentation;
			}
		}
		// Standalone inventory parts preview the main design. The quantity dialog uses the shared inventory palette.
		const auto* Settings = GetDefault<UPDInventoryUISettings>();
		const auto* Default = (bHasProvider ? Settings->MainPresentation : Settings->TradePresentation).LoadSynchronous();
		return Default ? *Default : *GetDefault<UPDInventoryPresentation>();
	}
	const TCHAR* const TextTableId = TEXT("/Game/PADO/UI/Localization/ST_Inventory.ST_Inventory");

	namespace
	{
		// 테마 색에 덧씌우는 불투명도다. 패널은 뒤의 게임 화면이 살짝 비치게 둔다.
		constexpr float DropPreviewOpacity = 0.35f;

		// 칸 안 글자는 본문보다 작게 쓴다. 테마 본문 크기를 줄여도 읽을 수 있는 최소 크기는 지킨다.
		constexpr int32 LabelFontReduction = 4;
		constexpr int32 MinLabelFontSize = 12;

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

		FLinearColor WithOpacity(const FLinearColor& Color, const float Opacity)
		{
			return Color.CopyWithNewOpacity(Opacity);
		}
	}

	FText GetText(const TCHAR* Key)
	{
		return FText::FromStringTable(TextTableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
	}

	FText GetEquipmentSlotLabel(int32 Slot)
	{
		static const TCHAR* const Keys[] = { TEXT("Equipment.Primary"), TEXT("Equipment.Secondary"),
			TEXT("Equipment.Headwear"), TEXT("Equipment.BodyArmor"), TEXT("Equipment.Backpack") };
		static_assert(UE_ARRAY_COUNT(Keys) == UPDInventoryComponent::EquipmentSlotCount);
		return Slot >= 0 && Slot < UE_ARRAY_COUNT(Keys) ? GetText(Keys[Slot]) : FText::GetEmpty();
	}

	FText MakeBagTitle(const UPDInventoryComponent& Inventory)
	{
		// 메고 있는 배낭 칸은 가방 칸에 이어 붙어 한 묶음으로 센다.
		int32 UsedSlots = 0;
		const int32 BaseCapacity = Inventory.GetBaseSlotCapacity();
		const int32 Capacity = BaseCapacity > 0 ? BaseCapacity + Inventory.GetBackpackSlotCapacity() : 0;
		for (const FPDItemContainerEntry& Entry : Inventory.GetContainer().GetEntries()) UsedSlots += Capacity == 0 || Entry.SlotIndex < Capacity ? 1 : 0;
		const FText SlotText = Capacity > 0
			? FText::Format(GetText(TEXT("Format.Slots")), FText::AsNumber(UsedSlots), FText::AsNumber(Capacity))
			: FText::Format(GetText(TEXT("Format.SlotsUnlimited")), FText::AsNumber(UsedSlots));

		FNumberFormattingOptions WeightFormat;
		WeightFormat.MinimumFractionalDigits = 1;
		WeightFormat.MaximumFractionalDigits = 1;
		const float MaxWeight = Inventory.GetMaxWeight();
		const FText WeightText = MaxWeight > 0.0f
			? FText::Format(GetText(TEXT("Format.Weight")), FText::AsNumber(Inventory.GetTotalWeight(), &WeightFormat), FText::AsNumber(MaxWeight, &WeightFormat))
			: FText::Format(GetText(TEXT("Format.WeightUnlimited")), FText::AsNumber(Inventory.GetTotalWeight(), &WeightFormat));

		return FText::Format(GetText(TEXT("Bag.Title")), SlotText, WeightText);
	}

	float GetSlotPaintSize(const float CellSize, const UObject* Context)
	{
		return GetPresentation(Context).GetItemPaintSize(CellSize);
	}

	FText MakeWeightText(const UPDInventoryComponent& Inventory)
	{
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = Format.MaximumFractionalDigits = 1;
		return Inventory.GetMaxWeight() > 0.0f
			? FText::Format(GetText(TEXT("Format.Weight")), FText::AsNumber(Inventory.GetTotalWeight(), &Format), FText::AsNumber(Inventory.GetMaxWeight(), &Format))
			: FText::Format(GetText(TEXT("Format.WeightUnlimited")), FText::AsNumber(Inventory.GetTotalWeight(), &Format));
	}

	const UPDUITheme& GetTheme(const UWidget* Widget)
	{
		if (const UPDUITheme* Theme = GetPresentation(Widget).ThemeOverride.LoadSynchronous()) return *Theme;
		return *UPDUITheme::Resolve(Widget);
	}

	int32 GetLabelFontSize(const UPDUITheme& Theme)
	{
		return FMath::Max(MinLabelFontSize, Theme.BodyFontSize - LabelFontReduction);
	}

	FLinearColor GetDropColor(const UPDUITheme& Theme, const bool bValid, const bool bTranslucent)
	{
		const FLinearColor& Color = bValid ? Theme.Positive : Theme.Negative;
		return bTranslucent ? WithOpacity(Color, DropPreviewOpacity) : Color;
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

	bool MatchesSearch(const FText& ItemName, const FString& Query)
	{
		const FString Trimmed = Query.TrimStartAndEnd();
		return Trimmed.IsEmpty() || ItemName.ToString().Contains(Trimmed, ESearchCase::IgnoreCase);
	}

	int32 CalcGridColumns(const float AvailableWidth, const float CellSize, const int32 MinColumns, const int32 MaxColumns)
	{
		const int32 Low = FMath::Max(MinColumns, 1);
		const int32 High = FMath::Max(MaxColumns, Low);
		const int32 Fit = CellSize > 0.f ? FMath::FloorToInt32(AvailableWidth / CellSize) : Low;
		return FMath::Clamp(Fit, Low, High);
	}

	int32 CalcBalancedColumns(const int32 SlotCount, const int32 MaxColumns)
	{
		const int32 Max = FMath::Max(MaxColumns, 1);
		if (SlotCount <= 0) return Max;
		const int32 Rows = FMath::DivideAndRoundUp(SlotCount, Max);
		return FMath::DivideAndRoundUp(SlotCount, Rows);
	}

	bool CanMergeStacks(const UObject* WorldContext, const FPDItemInstance& Source, const FPDItemInstance& Target)
	{
		if (Source.ItemId != Target.ItemId)
		{
			return false;
		}
		const UPDItemDefinition* Definition = FindDefinition(WorldContext, Target);
		return Definition && Definition->MaxStackSize > 1 && Target.Quantity < Definition->MaxStackSize;
	}

	bool FitCellsToWidth(const float AvailableWidth, int32& OutColumns, float& OutCellSize, const UObject* Context)
	{
		const UPDInventoryPresentation& Presentation = GetPresentation(Context);
		if (AvailableWidth <= 1.0f)
		{
			return false;
		}
		// 내림으로 고르면 칸이 많이 커질 수 있어 가장 가까운 칸 수를 쓴다.
		const int32 Low = FMath::Max(Presentation.GridColumns, 1);
		const int32 High = FMath::Max(Presentation.StashMaxColumns, Low);
		OutColumns = FMath::Clamp(FMath::RoundToInt32(AvailableWidth / FMath::Max(Presentation.CellSize, 1.0f)), Low, High);
		OutCellSize = AvailableWidth / OutColumns;
		return true;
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

	FLinearColor GetItemColor(const UPDItemDefinition* Definition, const UObject* Context)
	{
		const UPDInventoryUISettings* Settings = GetDefault<UPDInventoryUISettings>();
		const UPDInventoryPresentation* Presentation = Context ? &GetPresentation(Context) : nullptr;
		const bool bPalette = Presentation && Presentation->bUsePresentationPalette;
		if (Definition && Definition->IsWeapon())
		{
			return bPalette ? Presentation->ItemPalette.Weapon : Settings->WeaponColor;
		}
		if (Definition && Definition->FindTrait<UPDItemAmmoTrait>())
		{
			return bPalette ? Presentation->ItemPalette.Ammo : Settings->AmmoColor;
		}
		return bPalette ? Presentation->ItemPalette.Default : Settings->DefaultItemColor;
	}

	FLinearColor GetUnrevealedItemColor(const UObject* Context)
	{
		const auto& Presentation = GetPresentation(Context);
		return Presentation.bUsePresentationPalette ? Presentation.ItemPalette.Unrevealed : GetDefault<UPDInventoryUISettings>()->UnrevealedItemColor;
	}

	FLinearColor GetRevealHighlightColor(const UObject* Context)
	{
		const auto& Presentation = GetPresentation(Context);
		return Presentation.bUsePresentationPalette ? Presentation.ItemPalette.RevealHighlight : GetDefault<UPDInventoryUISettings>()->HighlightItemColor;
	}

	const UPDItemMagazineTrait* FindMagazine(const UPDItemDefinition* Definition)
	{
		return Definition ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr;
	}

	FText GetCornerText(const UPDItemDefinition* Definition, const FPDItemInstance& Item)
	{
		if (const UPDItemMagazineTrait* Magazine = FindMagazine(Definition))
		{
			return FText::Format(GetText(TEXT("Item.LoadedAmmo")), FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity));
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
			return GetText(TEXT("Result.Stale"));
		case EPDInventoryCommandStatus::NotAllowed:
			return GetText(TEXT("Result.NotAllowed"));
		case EPDInventoryCommandStatus::NotReady:
			return GetText(TEXT("Status.NotReady"));
		case EPDInventoryCommandStatus::DropFailed:
			return GetText(TEXT("Result.DropFailed"));
		case EPDInventoryCommandStatus::StationTrashFull:
			return NSLOCTEXT("PDInventory", "StationTrashFull", "휴지통이 가득 찼습니다.");
		case EPDInventoryCommandStatus::Rejected:
		default:
			break;
		}

		switch (Result.ContainerResult)
		{
		case EPDItemContainerResult::ContainerNotEmpty:
			return GetText(TEXT("Result.ContainerNotEmpty"));
		case EPDItemContainerResult::NotEnoughSlots:
			return GetText(TEXT("Result.NotEnoughSlots"));
		case EPDItemContainerResult::OverWeight:
			return GetText(TEXT("Result.OverWeight"));
		case EPDItemContainerResult::StackFull:
			return GetText(TEXT("Result.StackFull"));
		case EPDItemContainerResult::NotStackable:
			return GetText(TEXT("Result.NotStackable"));
		case EPDItemContainerResult::NotEnoughQuantity:
			return GetText(TEXT("Result.NotEnoughQuantity"));
		case EPDItemContainerResult::UnknownItem:
			return GetText(TEXT("Result.UnknownItem"));
		case EPDItemContainerResult::InvalidRequest:
		default:
			return GetText(TEXT("Result.InvalidRequest"));
		}
	}

	void SetButtonLabel(UButton* Button, const FText& Label)
	{
		if (UTextBlock* LabelText = FindButtonLabel(Button))
		{
			LabelText->SetText(Label);
		}
	}

	UTextBlock* FindButtonLabel(UButton* Button)
	{
		return Button ? FindFirstTextBlock(Button->GetContent()) : nullptr;
	}

	FKey GetQuickslotKey(const int32 Quickslot, const UUserWidget* Context)
	{
		return GetQuickslotKeyForPlayer(Quickslot, Context ? Context->GetOwningLocalPlayer() : nullptr);
	}

	FKey GetQuickslotKeyForPlayer(const int32 Quickslot, const ULocalPlayer* Player)
	{
		// 퀵슬롯은 1·2번(장착칸) 다음인 3번 키부터다. 매핑을 못 읽으면 이 기본 키를 쓴다.
		static const FKey DefaultKeys[UPDInventoryComponent::QuickslotCount] = { EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six };
		if (Quickslot < 0 || Quickslot >= UPDInventoryComponent::QuickslotCount)
		{
			return EKeys::Invalid;
		}

		const UEnhancedInputLocalPlayerSubsystem* Input = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
		if (Input)
		{
			const UPDUISettings* Settings = GetDefault<UPDUISettings>();
			const UInputAction* Action = Settings->QuickslotActions.IsValidIndex(Quickslot) && !Settings->QuickslotActions[Quickslot].IsNull()
				? Settings->QuickslotActions[Quickslot].LoadSynchronous()
				: LoadObject<UInputAction>(nullptr, *FString::Printf(TEXT("/Game/PADO/Player/Input/IA_Quickslot%d.IA_Quickslot%d"), Quickslot + 1, Quickslot + 1));
			if (Action)
			{
				for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
				{
					if (Key.IsValid() && !Key.IsGamepadKey())
					{
						return Key;
					}
				}
			}
		}
		return DefaultKeys[Quickslot];
	}

	FText GetQuickslotKeyText(const int32 Quickslot, const UUserWidget* Context)
	{
		const FKey Key = GetQuickslotKey(Quickslot, Context);
		return Key.IsValid() ? Key.GetDisplayName(false) : FText::AsNumber(Quickslot + 3);
	}

	FText GetQuickslotKeyTextForPlayer(const int32 Quickslot, const ULocalPlayer* Player)
	{
		const FKey Key = GetQuickslotKeyForPlayer(Quickslot, Player);
		return Key.IsValid() ? Key.GetDisplayName(false) : FText::AsNumber(Quickslot + 3);
	}

	int32 FindQuickslotForKey(const FKey& Key, const UUserWidget* Context)
	{
		for (int32 Quickslot = 0; Key.IsValid() && Quickslot < UPDInventoryComponent::QuickslotCount; ++Quickslot)
		{
			if (GetQuickslotKey(Quickslot, Context) == Key)
			{
				return Quickslot;
			}
		}
		return INDEX_NONE;
	}
}
