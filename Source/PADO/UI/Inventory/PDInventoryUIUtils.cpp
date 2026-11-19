// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryUIUtils.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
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
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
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
		// Standalone inventory parts preview the main design. Existing native helper UIs
		// (quantity dialog / legacy timed action) keep their previous shared inventory palette.
		const auto* Settings = GetDefault<UPDInventoryUISettings>();
		const auto* Default = (bHasProvider ? Settings->MainPresentation : Settings->TradePresentation).LoadSynchronous();
		return Default ? *Default : *GetDefault<UPDInventoryPresentation>();
	}
	const TCHAR* const TextTableId = TEXT("/Game/PADO/UI/Localization/ST_Inventory.ST_Inventory");

	namespace
	{
		// 테마 색에 덧씌우는 불투명도다. 패널은 뒤의 게임 화면이 살짝 비치게 둔다.
		constexpr float HeaderOpacity = 0.9f;
		constexpr float BodyOpacity = 0.6f;
		constexpr float CellOpacity = 0.8f;
		constexpr float PopupOpacity = 0.96f;
		constexpr float DropPreviewOpacity = 0.35f;
		constexpr float ButtonHoveredOpacity = 0.35f;
		constexpr float ButtonPressedOpacity = 0.55f;

		// 칸 안 글자는 본문보다 작게 쓴다. 테마 본문 크기를 줄여도 읽을 수 있는 최소 크기는 지킨다.
		constexpr int32 SmallFontReduction = 6;
		constexpr int32 LabelFontReduction = 4;
		constexpr int32 MinSmallFontSize = 11;
		constexpr int32 MinLabelFontSize = 12;

		enum class ETextRole : uint8 { Body, Title, Heading, Small, Muted, Accent, FontOnlySmall, FontOnlyLabel };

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

		/** 디자이너가 정한 모양(둥근 모서리·선 두께)은 두고 색만 테마로 바꾼다. */
		void PaintBorder(UBorder& Border, const FLinearColor& Color, const FLinearColor& OutlineColor)
		{
			FSlateBrush Brush = Border.Background;
			Brush.OutlineSettings.Color = OutlineColor;
			Border.SetBrush(Brush);
			Border.SetBrushColor(Color);
		}

		void PaintText(UTextBlock& TextBlock, const UPDUITheme& Theme, const ETextRole Role, const bool bCompactText)
		{
			const bool bTitle = Role == ETextRole::Title || Role == ETextRole::FontOnlyLabel;
			const bool bSmall = Role == ETextRole::Small || Role == ETextRole::Muted || Role == ETextRole::FontOnlySmall;

			FSlateFontInfo Font = TextBlock.GetFont();
			const FSlateFontInfo& Family = bTitle && Theme.TitleFont.FontObject ? Theme.TitleFont : Theme.BodyFont;
			if (Family.FontObject)
			{
				Font.FontObject = Family.FontObject;
				Font.TypefaceFontName = Family.TypefaceFontName;
			}
			Font.Size = !bCompactText && Role == ETextRole::Heading ? Theme.BodyFontSize + 4 : !bCompactText && Role == ETextRole::Muted ? FMath::Max(14, Theme.BodyFontSize - 2) : bSmall ? GetSmallFontSize(Theme) : bTitle ? GetLabelFontSize(Theme) : Theme.BodyFontSize;
			TextBlock.SetFont(Font);

			switch (Role)
			{
			case ETextRole::Muted:
				TextBlock.SetColorAndOpacity(FSlateColor(Theme.Muted));
				break;
			case ETextRole::Accent:
				TextBlock.SetColorAndOpacity(FSlateColor(Theme.Accent));
				break;
			case ETextRole::FontOnlySmall:
			case ETextRole::FontOnlyLabel:
				break;
			default:
				TextBlock.SetColorAndOpacity(FSlateColor(Theme.Foreground));
				break;
			}
		}

		ETextRole GetTextRole(const FString& Name, const bool bInButton, const bool bCompactText)
		{
			if (bCompactText)
			{
				if (Name == TEXT("Text_PanelTitle") || bInButton) return ETextRole::Title;
				if (Name == TEXT("Text_SectionName") || Name == TEXT("Text_SlotName") || Name == TEXT("Text_Desc") || Name == TEXT("Text_Stats") || Name == TEXT("Text_Enchants") || Name == TEXT("Text_Buy") || Name == TEXT("Text_Sell")) return ETextRole::Muted;
				if (Name == TEXT("Text_Rarity")) return ETextRole::Accent;
				if (Name == TEXT("Text_Name")) return ETextRole::FontOnlyLabel;
			}
			if (Name == TEXT("Text_Name") || Name == TEXT("Text_PanelTitle")) return ETextRole::Heading;
			if (bInButton || Name == TEXT("Text_SectionName") || Name == TEXT("Text_SlotName")) return ETextRole::Body;
			if (Name == TEXT("Text_Desc")
				|| Name == TEXT("Text_Stats") || Name == TEXT("Text_Enchants") || Name == TEXT("Text_Buy") || Name == TEXT("Text_Sell") || Name == TEXT("Text_Rarity"))
			{
				return ETextRole::Muted;
			}
			if (Name == TEXT("Text_Status"))
			{
				return ETextRole::Accent;
			}
			// 손에 든 퀵슬롯 번호는 실행 중 색이 바뀐다.
			if (Name.StartsWith(TEXT("Text_Quickslot")))
			{
				return ETextRole::FontOnlySmall;
			}
			if (Name == TEXT("Text_Count") || Name == TEXT("Text_Label") || Name == TEXT("Text_ItemName"))
			{
				return ETextRole::Small;
			}
			return ETextRole::Body;
		}

		void PaintButton(UButton& Button, const UPDUITheme& Theme)
		{
			// 평소에는 메뉴 상자 색이 보이고, 올리거나 누르면 강조색이 깔린다.
			FButtonStyle Style = Button.GetStyle();
			Style.Normal.TintColor = FSlateColor(FLinearColor::Transparent);
			Style.Hovered.TintColor = FSlateColor(WithOpacity(Theme.Accent, ButtonHoveredOpacity));
			Style.Pressed.TintColor = FSlateColor(WithOpacity(Theme.Accent, ButtonPressedOpacity));
			Style.Disabled.TintColor = FSlateColor(FLinearColor::Transparent);
			Button.SetStyle(Style);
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

	int32 GetSmallFontSize(const UPDUITheme& Theme)
	{
		return FMath::Max(MinSmallFontSize, Theme.BodyFontSize - SmallFontReduction);
	}

	int32 GetLabelFontSize(const UPDUITheme& Theme)
	{
		return FMath::Max(MinLabelFontSize, Theme.BodyFontSize - LabelFontReduction);
	}

	FLinearColor GetHeaderColor(const UPDUITheme& Theme)
	{
		return WithOpacity(Theme.Panel, HeaderOpacity);
	}

	FLinearColor GetBodyColor(const UPDUITheme& Theme)
	{
		return WithOpacity(Theme.Surface, BodyOpacity);
	}

	FLinearColor GetCellColor(const UPDUITheme& Theme)
	{
		return WithOpacity(Theme.Panel, CellOpacity);
	}

	FLinearColor GetDropColor(const UPDUITheme& Theme, const bool bValid, const bool bTranslucent)
	{
		const FLinearColor& Color = bValid ? Theme.Positive : Theme.Negative;
		return bTranslucent ? WithOpacity(Color, DropPreviewOpacity) : Color;
	}

	void ApplyTheme(UUserWidget& Widget)
	{
		const auto* Part = Cast<UPDInventoryPartWidget>(&Widget);
		const auto* Screen = Cast<UPDInventoryScreenWidget>(&Widget);
		if (!(Part && Part->ShouldApplyUITheme()) && !(Screen && Screen->ShouldApplyUITheme())) return;
		if (!Widget.WidgetTree)
		{
			return;
		}

		const UPDUITheme& Theme = GetTheme(&Widget);
		const bool bCompactText = GetPresentation(&Widget).bCompactText;
		const UWidgetTree* Tree = Widget.WidgetTree;
		Tree->ForEachWidget([&Theme, bCompactText, Tree](UWidget* Child)
		{
			if (Child->GetTypedOuter<UWidgetTree>() != Tree) return;
			const FString Name = Child->GetName();
			if (UBorder* Border = Cast<UBorder>(Child))
			{
				if (Name == TEXT("Border_ScreenDim"))
				{
					Border->SetBrushColor(Theme.Dim);
				}
				else if (Name == TEXT("Border_Header") || Name == TEXT("Border_Label"))
				{
					PaintBorder(*Border, GetHeaderColor(Theme), Theme.Line);
				}
				else if (Name == TEXT("Border_Body") || Name == TEXT("Border_SlotBody") || Name == TEXT("Panel_Content")
					|| Name == TEXT("Panel_Sections") || Name == TEXT("Border_Slot"))
				{
					PaintBorder(*Border, GetBodyColor(Theme), Theme.Line);
				}
				else if (Name == TEXT("Border_Cell"))
				{
					PaintBorder(*Border, GetCellColor(Theme), Theme.Line);
				}
				else if (Name == TEXT("Panel_Menu") || Name == TEXT("Border_Tooltip"))
				{
					PaintBorder(*Border, WithOpacity(Theme.Panel, PopupOpacity), Theme.Line);
				}
			}
			else if (UButton* Button = Cast<UButton>(Child))
			{
				PaintButton(*Button, Theme);
			}
			else if (UTextBlock* TextBlock = Cast<UTextBlock>(Child))
			{
				const bool bInButton = TextBlock->GetParent() && TextBlock->GetParent()->IsA<UButton>();
				PaintText(*TextBlock, Theme, GetTextRole(Name, bInButton, bCompactText), bCompactText);
			}
		});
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
