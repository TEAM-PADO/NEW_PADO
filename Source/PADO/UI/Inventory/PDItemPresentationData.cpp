// Copyright PADO. All Rights Reserved.
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Struct/PDItemInstance.h"
#include "Item/Trait/PDItemAmmoTrait.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Item/Trait/PDItemContainerTrait.h"
#include "AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "Engine/Texture2D.h"
#include "Components/Image.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Fragment/PDRestoreHealthFragment.h"
#include "AbilitySystem/Rules/PDUserValueRules.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"

UTexture2D* PDItemPresentation::ResolveItemIcon(const UPDItemDefinition* Definition)
{
	return Definition ? Definition->Icon.Get() : nullptr;
}

void PDItemPresentation::SetItemIcon(UImage& Image, UTexture2D* Texture)
{
	Image.SetBrushFromTexture(Texture, true);
	if (Texture)
	{
		const FVector2D Source(Texture->GetSizeX(), Texture->GetSizeY());
		Image.SetDesiredSizeOverride(Source * (84.f / FMath::Max(Source.X, Source.Y)));
	}
	Image.SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

namespace PDItemTooltip
{
	/** Player-facing names for known calibers; preserve custom tag names as fallback. */
	FText GetCaliberName(const FGameplayTag& Caliber)
	{
		FString Name = Caliber.GetTagName().ToString();
		int32 LastDot = INDEX_NONE;
		if (Name.FindLastChar(TEXT('.'), LastDot))
		{
			Name.RightChopInline(LastDot + 1);
		}
		if (Name == TEXT("Pistol")) return NSLOCTEXT("PADO.Inventory", "CaliberPistol", "권총");
		if (Name == TEXT("Rifle")) return NSLOCTEXT("PADO.Inventory", "CaliberRifle", "라이플");
		if (Name == TEXT("Shotgun")) return NSLOCTEXT("PADO.Inventory", "CaliberShotgun", "샷건");
		if (Name == TEXT("Sniper")) return NSLOCTEXT("PADO.Inventory", "CaliberSniper", "저격총");
		return FText::FromString(Name);
	}
}

FName PDItemPresentation::GetCategoryIconKey(const UPDItemDefinition* Definition)
{
	if (!Definition) return TEXT("Material");
	if (Definition->IsWeapon()) return TEXT("Weapon");
	if (Definition->FindTrait<UPDItemAmmoTrait>()) return TEXT("Ammo");
	switch (Definition->GetEquipmentType())
	{
	case EPDEquipmentType::Headwear: return TEXT("Headwear");
	case EPDEquipmentType::BodyArmor: return TEXT("Armor");
	case EPDEquipmentType::Backpack: return TEXT("Backpack");
	default: break;
	}
	const FGameplayTag Heal = FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Heal"), false);
	if (Heal.IsValid() && Definition->ItemTags.HasTag(Heal)) return TEXT("Medical");
	return Definition->CanRegisterQuickslot() ? FName(TEXT("Consumable")) : FName(TEXT("Material"));
}

UTexture2D* PDItemPresentation::ResolveCategoryIcon(const UObject* Context, const UPDItemDefinition* Definition)
{
	const auto* Icon = PDInventoryUI::GetPresentation(Context).CategoryIcons.Find(GetCategoryIconKey(Definition));
	return Icon ? Icon->LoadSynchronous() : nullptr;
}

FText PDItemPresentation::MakeCategory(const UPDItemDefinition* Definition)
{
	FText Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryMisc"));
	if (Definition && Definition->IsWeapon())
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryWeapon"));
	}
	else if (Definition && Definition->FindTrait<UPDItemAmmoTrait>())
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryAmmo"));
	}
	else if (Definition && Definition->IsEquippable())
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryEquipment"));
	}
	else if (Definition && Definition->CanRegisterQuickslot())
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryConsumable"));
	}
	return Category;
}

FPDItemTooltipData PDItemPresentation::MakeTooltip(const UObject* Context, const FPDItemInstance& Item,
	const int32 Quickslot, const ULocalPlayer* Player)
{
	FPDItemTooltipData Data;
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(Context, Item);
	const UPDItemMagazineTrait* Magazine = PDInventoryUI::FindMagazine(Definition);
	const UPDItemAmmoTrait* Ammo = Definition ? Definition->FindTrait<UPDItemAmmoTrait>() : nullptr;
	const UPDTimedActionDefinition* Timed = Definition ? Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()) : nullptr;
	APlayerController* Controller = Player && Context ? Player->GetPlayerController(Context->GetWorld()) : nullptr;
	const UAbilitySystemComponent* User = Controller ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Controller->PlayerState) : nullptr;
	if (!User && Controller) User = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Controller->GetPawn());

	Data.Name = PDInventoryUI::GetDisplayName(Definition, Item);

	FText Category = MakeCategory(Definition);
	float Heal = 0.f;
	if (const auto* Hook = Timed ? Timed->FindActionHook(TAG_PD_ActionHook_OnExecute) : nullptr)
	{
		for (const auto& Fragment : Hook->Fragments)
			if (const auto* Restore = Cast<UPDRestoreHealthFragment>(Fragment))
				Heal += UPDUserValueRules::Resolve(TAG_PD_Value_HealAmount, Restore->Amount, Definition, User);
	}
	if (Heal > 0.f)
	{
		Category = PDInventoryUI::GetText(TEXT("Tooltip.CategoryHealing"));
		FNumberFormattingOptions Format;
		Format.MaximumFractionalDigits = 2;
		Data.HealAmount = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.PositiveValue")), FText::AsNumber(Heal, &Format));
	}
	if (Timed)
	{
		FNumberFormattingOptions Format;
		Format.MaximumFractionalDigits = 2;
		const float Seconds = FMath::Max(UE_KINDA_SMALL_NUMBER, UPDUserValueRules::Resolve(TAG_PD_Value_UseTime, Timed->Duration, Definition, User));
		Data.UseTime = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Seconds")), FText::AsNumber(Seconds, &Format));
	}
	if (Quickslot != INDEX_NONE)
	{
		Category = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.CategoryWithQuickslot")), Category, PDInventoryUI::GetQuickslotKeyTextForPlayer(Quickslot, Player));
	}
	Data.Category = Category;

	FText Description;
	if (Magazine)
	{
		Description = Item.LoadedAmmoItemId.IsValid()
			? FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.WeaponLoadedKind")),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity),
				PDInventoryUI::GetAmmoDisplayName(Context, Item.LoadedAmmoItemId))
			: FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.WeaponLoaded")),
				FText::AsNumber(Item.LoadedAmmo), FText::AsNumber(Magazine->Capacity));
	}
	else if (Ammo)
	{
		Description = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.AmmoCaliber")), PDItemTooltip::GetCaliberName(Ammo->Caliber));
	}
	else if (Heal > 0.f)
	{
		Description = PDInventoryUI::GetText(TEXT("Tooltip.HealingDescription"));
	}
	Data.Description = Description;

	{
		FNumberFormattingOptions WeightFormat;
		WeightFormat.MinimumFractionalDigits = 1;
		WeightFormat.MaximumFractionalDigits = 2;
		const float UnitWeight = Definition ? Definition->Weight : 0.0f;
		const FText WeightText = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Weight")), FText::AsNumber(UnitWeight * Item.Quantity, &WeightFormat));
		Data.TotalWeight = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Kilograms")), FText::AsNumber(UnitWeight * Item.Quantity, &WeightFormat));
		Data.Quantity = Definition && Definition->MaxStackSize > 1
			? FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.QuantityValue")), FText::AsNumber(Item.Quantity), FText::AsNumber(Definition->MaxStackSize))
			: FText::AsNumber(Item.Quantity);
		auto AppendEquipmentStat = [&Data](const FText& Line)
		{
			Data.EquipmentStats = Data.EquipmentStats.IsEmpty() ? Line
				: FText::Join(FText::FromString(TEXT("\n")), TArray<FText>{Data.EquipmentStats, Line});
		};

		FText Stats = Definition && Definition->MaxStackSize > 1
			? FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.StackAndWeight")),
				FText::AsNumber(Item.Quantity), FText::AsNumber(Definition->MaxStackSize), WeightText)
			: WeightText;
		if (const UPDItemEquipmentTrait* Equipment = Definition ? Definition->FindTrait<UPDItemEquipmentTrait>() : nullptr)
		{
			for (const FPDEquipmentStatModifier& Modifier : Equipment->StatModifiers)
			{
				const FString Key = FString(TEXT("Tooltip.Stat.")) + Modifier.Attribute.GetName();
				FNumberFormattingOptions StatFormat;
				StatFormat.AlwaysSign = Modifier.Operation == EGameplayModOp::Additive;
				const FText Line = FText::Format(PDInventoryUI::GetText(Modifier.Operation == EGameplayModOp::Additive ? TEXT("Tooltip.StatAdd") : TEXT("Tooltip.StatMultiply")),
					PDInventoryUI::GetText(*Key), FText::AsNumber(Modifier.Magnitude, &StatFormat));
				Stats = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Line")), Stats, Line);
				AppendEquipmentStat(Line);
			}
			if (!Equipment->EquippedEffects.IsEmpty() || !Equipment->PassiveAbilities.IsEmpty())
			{
				Stats = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Line")), Stats, PDInventoryUI::GetText(TEXT("Tooltip.EquippedPassive")));
				AppendEquipmentStat(PDInventoryUI::GetText(TEXT("Tooltip.EquippedPassive")));
			}
		}
		if (const UPDItemContainerTrait* Container = Definition ? Definition->FindTrait<UPDItemContainerTrait>() : nullptr)
		{
			const FText Line = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Container")), FText::AsNumber(Container->SlotCapacity), FText::AsNumber(Container->AdditionalMaxWeight));
			Stats = FText::Format(PDInventoryUI::GetText(TEXT("Tooltip.Line")), Stats, Line);
			TArray<FText> ContainerSummary;
			if (Container->SlotCapacity > 0)
				ContainerSummary.Add(FText::Format(NSLOCTEXT("PADO.Inventory", "AdditionalSlotsSummary", "추가 수납 {0}칸"), FText::AsNumber(Container->SlotCapacity)));
			if (!FMath::IsNearlyZero(Container->AdditionalMaxWeight))
			{
				FNumberFormattingOptions SignedWeight;
				SignedWeight.AlwaysSign = true;
				ContainerSummary.Add(FText::Format(NSLOCTEXT("PADO.Inventory", "AdditionalWeightSummary", "최대 무게 {0}kg"), FText::AsNumber(Container->AdditionalMaxWeight, &SignedWeight)));
			}
			if (!ContainerSummary.IsEmpty()) AppendEquipmentStat(FText::Join(FText::FromString(TEXT(" · ")), ContainerSummary));
		}
		Data.Stats = Stats;
	}
	return Data;
}

FPDItemActionData PDItemPresentation::MakeActions(const UObject* Context, const FPDItemInstance& Item,
	const bool bEquipment, const bool bHeld, const bool bStash, const int32 RegisteredQuickslot, const ULocalPlayer* Player)
{
	FPDItemActionData Data;
	Data.bSplit = !bEquipment && Item.Quantity >= 2;
	if (bStash) { Data.bDrop = true; return Data; }
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(Context, Item);
	Data.bHold = bEquipment && Definition && Definition->IsWeapon() && !bHeld;
	Data.bUse = !bEquipment && Definition && Definition->CanRegisterQuickslot()
		&& Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()) != nullptr;
	Data.bEquip = Definition && Definition->IsEquippable();
	Data.bDrop = true;
	Data.bQuickslot = !bEquipment && Definition && Definition->CanRegisterQuickslot();
	Data.bQuickslotRemove = !bEquipment && RegisteredQuickslot != INDEX_NONE;
	Data.EquipLabel = PDInventoryUI::GetText(bEquipment ? TEXT("Action.Unequip") : TEXT("Action.Equip"));
	Data.QuickslotLabel = PDInventoryUI::GetText(RegisteredQuickslot == INDEX_NONE ? TEXT("Action.Quickslot") : TEXT("Action.QuickslotChange"));
	Data.QuickslotRemoveLabel = FText::Format(PDInventoryUI::GetText(TEXT("Action.QuickslotRemoveNumber")), PDInventoryUI::GetQuickslotKeyTextForPlayer(RegisteredQuickslot, Player));
	return Data;
}
