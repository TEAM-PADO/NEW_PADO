// Copyright PADO. All Rights Reserved.
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Common/PDItemIconImage.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Struct/PDItemInstance.h"
#include "Inventory/Struct/PDInventoryCommandStruct.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/World.h"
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
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AbilitySystem/Fragment/PDApplyGameplayEffectFragment.h"
#include "Item/Trait/PDItemRecoilTrait.h"
#include "Item/Trait/PDItemEquipmentTrait.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDItemStatRowWidget.h"
#include "Blueprint/UserWidget.h"
#include "Components/PanelWidget.h"

UTexture2D* PDItemPresentation::ResolveItemIcon(const UPDItemDefinition* Definition)
{
	return Definition ? Definition->Icon.Get() : nullptr;
}

void PDItemPresentation::SetItemIcon(UImage& Image, UTexture2D* Texture)
{
	// Authored image bounds and ScaleBox own size and aspect fitting. Binding a
	// different item must not replace those values with source texture dimensions.
	if (auto* Icon = Cast<UPDItemIconImage>(&Image)) Icon->SetIconTexture(Texture);
	else Image.SetBrushFromTexture(Texture, false);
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
		Description = FText::Format(NSLOCTEXT("PADO.Inventory", "AmmoPerformance", "{0} 탄약 · 관통 {1}등급 · 기본 피해 {2}"),
			PDItemTooltip::GetCaliberName(Ammo->Caliber), FText::AsNumber(Ammo->Penetration),
			FText::AsPercent(Ammo->DamageMultiplier));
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
	Data.StatLines = MakeStatLines(Context, Definition, Player);
	if (const auto* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction.Get()) : nullptr)
	{
		TArray<FText> Tags;
		switch (Fire->FireMode)
		{
		case EPDFireMode::Automatic: Tags.Add(NSLOCTEXT("PADO.Inventory", "FireModeAuto", "자동")); break;
		case EPDFireMode::SemiAutomatic: Tags.Add(NSLOCTEXT("PADO.Inventory", "FireModeSemi", "반자동")); break;
		default: Tags.Add(FText::Format(NSLOCTEXT("PADO.Inventory", "FireModeBurst", "{0}점사"), FText::AsNumber(Fire->BurstCount))); break;
		}
		if (Magazine && Magazine->Caliber.IsValid()) Tags.Add(PDItemTooltip::GetCaliberName(Magazine->Caliber));
		Data.Tags = FText::Join(FText::FromString(TEXT(" · ")), Tags);
	}
	else if (Ammo && Ammo->Caliber.IsValid())
	{
		Data.Tags = PDItemTooltip::GetCaliberName(Ammo->Caliber);
	}
	return Data;
}

namespace PDItemStats
{
	float Ratio(const float Value, const float Max) { return Max > 0.f ? FMath::Clamp(Value / Max, 0.f, 1.f) : 0.f; }
	/** Lower raw value is better: Best maps to a full bar and Worst to an empty one. */
	float InverseRatio(const float Value, const float Best, const float Worst)
	{
		return FMath::IsNearlyEqual(Best, Worst) ? 1.f : FMath::Clamp((Worst - Value) / (Worst - Best), 0.f, 1.f);
	}
	FText Number(const float Value, const int32 Fraction = 1)
	{
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 0;
		Format.MaximumFractionalDigits = Fraction;
		return FText::AsNumber(Value, &Format);
	}
	FText Signed(const float Value)
	{
		FNumberFormattingOptions Format;
		Format.AlwaysSign = true;
		Format.MaximumFractionalDigits = 1;
		return FText::AsNumber(Value, &Format);
	}
	FText WithUnit(const FText& Value, const FText& Unit) { return FText::Format(NSLOCTEXT("PADO.Inventory", "StatValueUnit", "{0}{1}"), Value, Unit); }
	FText Grade(const int32 Value) { return FText::Format(NSLOCTEXT("PADO.Inventory", "StatGrade", "{0}등급"), FText::AsNumber(Value)); }
	FText Multiplier(const FText& Value) { return FText::Format(NSLOCTEXT("PADO.Inventory", "StatMultiplier", "×{0}"), Value); }
	void Bar(TArray<FPDItemStatLine>& Lines, const FName Key, const FText& Label, const FText& Value, const float Fraction)
	{
		FPDItemStatLine& Line = Lines.AddDefaulted_GetRef();
		Line.Key = Key; Line.Label = Label; Line.Value = Value;
		Line.Fraction = FMath::Clamp(Fraction, 0.f, 1.f);
		Line.bHighlight = Line.Fraction >= .999f;
	}
	void Steps(TArray<FPDItemStatLine>& Lines, const FName Key, const FText& Label, const FText& Value, const int32 Filled, const int32 Count)
	{
		FPDItemStatLine& Line = Lines.AddDefaulted_GetRef();
		Line.Key = Key; Line.Label = Label; Line.Value = Value;
		Line.Steps = FMath::Max(1, Count);
		Line.FilledSteps = FMath::Clamp(Filled, 0, Line.Steps);
		Line.Fraction = float(Line.FilledSteps) / Line.Steps;
		Line.bHighlight = Line.FilledSteps >= Line.Steps;
	}
	float FindBaseDamage(const UPDAbilityDefinition& Action)
	{
		for (const FPDActionHookStruct& Hook : Action.ActionHooks)
			for (const UPDActionFragment* Fragment : Hook.Fragments)
				if (const auto* Effect = Cast<UPDApplyGameplayEffectFragment>(Fragment))
					for (const FPDSetByCallerValueStruct& Value : Effect->EffectRecipe.SetByCallers)
						if (Value.DataTag == TAG_PD_Data_Damage && Value.Magnitude > 0.f) return Value.Magnitude;
		return 0.f;
	}
}

TArray<FPDItemStatLine> PDItemPresentation::MakeStatLines(const UObject* Context, const UPDItemDefinition* Definition, const ULocalPlayer* Player)
{
	using namespace PDItemStats;
	TArray<FPDItemStatLine> Lines;
	if (!Definition) return Lines;
	const FPDItemStatScales& Scale = GetDefault<UPDInventoryUISettings>()->StatScales;
	APlayerController* Controller = Player && Context ? Player->GetPlayerController(Context->GetWorld()) : nullptr;
	const UAbilitySystemComponent* User = Controller ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Controller->PlayerState) : nullptr;
	if (!User && Controller) User = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Controller->GetPawn());
	const FText Seconds = NSLOCTEXT("PADO.Inventory", "StatUnitSeconds", "초");
	const auto* Fire = Cast<UPDFireActionDefinition>(Definition->UseAction.Get());

	if (Fire)
	{
		const float Damage = FindBaseDamage(*Fire);
		const int32 Pellets = FMath::Max(1, Fire->PelletsPerShot);
		if (Damage > 0.f)
			Bar(Lines, TEXT("Damage"), NSLOCTEXT("PADO.Inventory", "StatDamage", "피해"),
				Pellets > 1 ? FText::Format(NSLOCTEXT("PADO.Inventory", "StatDamagePellets", "{0}×{1}"), Number(Damage), FText::AsNumber(Pellets)) : Number(Damage),
				Ratio(Damage * Pellets, Scale.MaxDamage));
		const float Rpm = 60.f / FMath::Max(UPDFireActionDefinition::MinimumShotInterval, Fire->ShotInterval);
		Bar(Lines, TEXT("FireRate"), NSLOCTEXT("PADO.Inventory", "StatFireRate", "연사력"),
			WithUnit(Number(Rpm, 0), NSLOCTEXT("PADO.Inventory", "StatUnitRpm", "rpm")), Ratio(Rpm, Scale.MaxFireRate));
	}
	if (const UPDItemMagazineTrait* Magazine = Definition->FindTrait<UPDItemMagazineTrait>())
	{
		Bar(Lines, TEXT("Magazine"), NSLOCTEXT("PADO.Inventory", "StatMagazine", "탄창"),
			WithUnit(FText::AsNumber(Magazine->Capacity), NSLOCTEXT("PADO.Inventory", "StatUnitRounds", "발")), Ratio(Magazine->Capacity, Scale.MaxMagazine));
		const float Reload = Magazine->GetReloadCompleteTime() / FMath::Max(.01f, Magazine->ReloadSpeed);
		if (Reload > 0.f)
			Bar(Lines, TEXT("Reload"), NSLOCTEXT("PADO.Inventory", "StatReload", "장전 속도"),
				WithUnit(Number(Reload), Seconds), InverseRatio(Reload, Scale.ReloadBest, Scale.ReloadWorst));
	}
	if (const UPDItemRecoilTrait* Recoil = Definition->FindTrait<UPDItemRecoilTrait>())
	{
		const float Stability = InverseRatio(Recoil->PitchPerShot, Scale.RecoilBest, Scale.RecoilWorst);
		Bar(Lines, TEXT("Stability"), NSLOCTEXT("PADO.Inventory", "StatStability", "안정성"), FText::AsNumber(FMath::RoundToInt(Stability * 100.f)), Stability);
	}
	if (Fire)
	{
		const float Head = Fire->GetHeadshotDamageMultiplier();
		Bar(Lines, TEXT("Headshot"), NSLOCTEXT("PADO.Inventory", "StatHeadshot", "머리 배율"), Multiplier(Number(Head)), Ratio(Head, Scale.MaxHeadshotMultiplier));
	}
	if (const UPDItemAmmoTrait* Ammo = Definition->FindTrait<UPDItemAmmoTrait>())
	{
		Steps(Lines, TEXT("Penetration"), NSLOCTEXT("PADO.Inventory", "StatPenetration", "관통"), Grade(Ammo->Penetration), Ammo->Penetration, Scale.MaxPenetration);
		Bar(Lines, TEXT("AmmoDamage"), NSLOCTEXT("PADO.Inventory", "StatAmmoDamage", "피해 배율"),
			FText::AsPercent(Ammo->DamageMultiplier), Ratio(Ammo->DamageMultiplier, Scale.MaxAmmoDamageMultiplier));
	}
	if (const auto* Timed = Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()))
	{
		float Heal = 0.f;
		if (const auto* Hook = Timed->FindActionHook(TAG_PD_ActionHook_OnExecute))
			for (const auto& Fragment : Hook->Fragments)
				if (const auto* Restore = Cast<UPDRestoreHealthFragment>(Fragment))
					Heal += UPDUserValueRules::Resolve(TAG_PD_Value_HealAmount, Restore->Amount, Definition, User);
		if (Heal > 0.f) Bar(Lines, TEXT("Heal"), NSLOCTEXT("PADO.Inventory", "StatHeal", "회복량"), Signed(Heal), Ratio(Heal, Scale.MaxHeal));
		const float UseTime = FMath::Max(UE_KINDA_SMALL_NUMBER, UPDUserValueRules::Resolve(TAG_PD_Value_UseTime, Timed->Duration, Definition, User));
		Bar(Lines, TEXT("UseTime"), NSLOCTEXT("PADO.Inventory", "StatUseTime", "사용 속도"),
			WithUnit(Number(UseTime), Seconds), InverseRatio(UseTime, Scale.UseTimeBest, Scale.UseTimeWorst));
	}
	if (const UPDItemEquipmentTrait* Equipment = Definition->FindTrait<UPDItemEquipmentTrait>())
	{
		for (const FPDEquipmentStatModifier& Modifier : Equipment->StatModifiers)
		{
			const FString Name = Modifier.Attribute.GetName();
			const FText Label = PDInventoryUI::GetText(*(FString(TEXT("Tooltip.Stat.")) + Name));
			const bool bAdditive = Modifier.Operation == EGameplayModOp::Additive;
			if (bAdditive && Name.EndsWith(TEXT("ArmorGrade")))
			{
				const int32 Value = FMath::RoundToInt(Modifier.Magnitude);
				Steps(Lines, *Name, Label, Grade(Value), Value, Scale.MaxArmorGrade);
				continue;
			}
			FNumberFormattingOptions StatFormat;
			StatFormat.AlwaysSign = bAdditive;
			StatFormat.MaximumFractionalDigits = 2;
			FPDItemStatLine& Line = Lines.AddDefaulted_GetRef();
			Line.Key = *Name;
			Line.Label = Label;
			Line.Value = bAdditive ? FText::AsNumber(Modifier.Magnitude, &StatFormat) : Multiplier(FText::AsNumber(Modifier.Magnitude, &StatFormat));
		}
	}
	if (const UPDItemContainerTrait* Container = Definition->FindTrait<UPDItemContainerTrait>())
	{
		if (Container->SlotCapacity > 0)
		{
			const FText Label = NSLOCTEXT("PADO.Inventory", "StatSlots", "추가 수납");
			const FText Value = FText::Format(NSLOCTEXT("PADO.Inventory", "StatSlotsValue", "+{0}칸"), FText::AsNumber(Container->SlotCapacity));
			if (Container->SlotCapacity <= Scale.MaxSteppedContainerSlots)
			{
				// One cell per slot: the bar is a count, not a rating, so it is never highlighted.
				Steps(Lines, TEXT("Slots"), Label, Value, Container->SlotCapacity, Container->SlotCapacity);
				Lines.Last().bHighlight = false;
			}
			else Bar(Lines, TEXT("Slots"), Label, Value, Ratio(Container->SlotCapacity, Scale.MaxContainerSlots));
		}
		if (!FMath::IsNearlyZero(Container->AdditionalMaxWeight))
			Bar(Lines, TEXT("CarryWeight"), NSLOCTEXT("PADO.Inventory", "StatCarryWeight", "최대 무게"),
				WithUnit(Signed(Container->AdditionalMaxWeight), NSLOCTEXT("PADO.Inventory", "StatUnitKg", "kg")),
				Ratio(Container->AdditionalMaxWeight, Scale.MaxCarryWeightBonus));
	}
	return Lines;
}

void PDItemPresentation::ApplyStatLines(UUserWidget& Owner, UPanelWidget* List, const TSubclassOf<UPDItemStatRowWidget> RowClass, const TArray<FPDItemStatLine>& Lines)
{
	if (!List) return;
	List->SetVisibility(Lines.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (!RowClass) return;
	// Reuse rows already in the panel (including a designer preview row) before creating new ones.
	int32 Used = 0;
	for (int32 Index = 0; Index < List->GetChildrenCount(); ++Index)
	{
		auto* Row = Cast<UPDItemStatRowWidget>(List->GetChildAt(Index));
		if (!Row || !Row->IsA(RowClass)) continue;
		if (Used < Lines.Num())
		{
			Row->SetStat(Lines[Used++]);
			Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else Row->SetVisibility(ESlateVisibility::Collapsed);
	}
	while (Used < Lines.Num())
	{
		auto* Row = CreateWidget<UPDItemStatRowWidget>(&Owner, RowClass);
		if (!Row) break;
		List->AddChild(Row);
		Row->SetStat(Lines[Used++]);
		Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

FPDItemTooltipData PDItemPresentation::MakeTooltipForLocation(const UObject* Context, const FPDItemInstance& Item,
	const EPDInventoryLocation Location, const int32 Quickslot, const ULocalPlayer* Player, const FText& SourceName)
{
	auto Data = MakeTooltip(Context, Item, Location == EPDInventoryLocation::Inventory ? Quickslot : INDEX_NONE, Player);
	FText Source = SourceName;
	if (Source.IsEmpty())
	{
		switch (Location)
		{
		case EPDInventoryLocation::Inventory: Source = NSLOCTEXT("PADO.Inventory", "TooltipSourceBag", "가방"); break;
		case EPDInventoryLocation::Equipment: Source = NSLOCTEXT("PADO.Inventory", "TooltipSourceEquipment", "장비창"); break;
		case EPDInventoryLocation::Stash: Source = PDInventoryUI::GetText(TEXT("Stash.Title")); break;
		case EPDInventoryLocation::LootContainer: Source = PDInventoryUI::GetText(TEXT("Container.Title")); break;
		case EPDInventoryLocation::SafePocket: Source = NSLOCTEXT("PADO.Inventory", "TooltipSourceSafePocket", "안전 주머니"); break;
		}
	}
	Data.Category = FText::Format(NSLOCTEXT("PADO.Inventory", "TooltipCategorySource", "{0} · {1}"), Data.Category, Source);
	if (Location == EPDInventoryLocation::SafePocket)
	{
		Data.ContextHint = NSLOCTEXT("PADO.Inventory", "TooltipSafePocketHint", "우클릭 · 가방으로 꺼내기");
		return Data;
	}
	// Use the same supported actions as the menu; external items never inherit bag-use or quickslot hints.
	const auto Actions = MakeActions(Context, Item, Location, false, Quickslot, Player);
	TArray<FText> Hints;
	if (Actions.bTake) Hints.Add(Actions.HoldLabel);
	if (Actions.bUse) Hints.Add(PDInventoryUI::GetText(TEXT("Action.Use")));
	if (Actions.bEquip) Hints.Add(Actions.EquipLabel);
	if (Actions.bUnloadAmmo) Hints.Add(NSLOCTEXT("PADO.Inventory", "TooltipUnloadHint", "탄약 빼기"));
	if (Actions.bSplit) Hints.Add(PDInventoryUI::GetText(TEXT("Action.Split")));
	if (Actions.bQuickslot) Hints.Add(Actions.QuickslotLabel);
	if (Actions.bDrop) Hints.Add(PDInventoryUI::GetText(TEXT("Action.Drop")));
	if (Hints.Num() > 3) Hints.SetNum(3);
	if (!Hints.IsEmpty()) Data.ContextHint = FText::Format(NSLOCTEXT("PADO.Inventory", "TooltipActionsHint", "우클릭 · {0}"),
		FText::Join(FText::FromString(TEXT(" / ")), Hints));
	return Data;
}

FPDItemActionData PDItemPresentation::MakeActions(const UObject* Context, const FPDItemInstance& Item,
	const bool bEquipment, const bool bHeld, const bool bStash, const int32 RegisteredQuickslot, const ULocalPlayer* Player)
{
	return MakeActions(Context, Item, bEquipment ? EPDInventoryLocation::Equipment : bStash ? EPDInventoryLocation::Stash
		: EPDInventoryLocation::Inventory, bHeld, RegisteredQuickslot, Player);
}

FPDItemActionData PDItemPresentation::MakeActions(const UObject* Context, const FPDItemInstance& Item,
	const EPDInventoryLocation Location, const bool bHeld, const int32 RegisteredQuickslot, const ULocalPlayer* Player)
{
	FPDItemActionData Data;
	if (!Item.IsSet() || Location == EPDInventoryLocation::SafePocket) return Data;
	const bool bEquipment = Location == EPDInventoryLocation::Equipment;
	const bool bInventory = Location == EPDInventoryLocation::Inventory;
	const bool bExternal = Location == EPDInventoryLocation::Stash || Location == EPDInventoryLocation::LootContainer;
	const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(Context, Item);
	const auto* Magazine = Definition ? Definition->FindTrait<UPDItemMagazineTrait>() : nullptr;
	Data.bSplit = !bEquipment && Item.Quantity >= 2 && Definition && Definition->MaxStackSize > 1;
	Data.bUnloadAmmo = Item.LoadedAmmo > 0 && Item.LoadedAmmoItemId.IsValid() && Magazine && Magazine->UsesInventoryAmmo();
	Data.bTake = bExternal;
	Data.HoldLabel = bExternal ? NSLOCTEXT("PADO.Inventory", "TakeItem", "가져오기") : PDInventoryUI::GetText(TEXT("Action.Hold"));
	Data.bHold = bEquipment && Definition && Definition->IsWeapon() && !bHeld;
	Data.bUse = bInventory && Definition && Definition->CanRegisterQuickslot()
		&& Cast<UPDTimedActionDefinition>(Definition->UseAction.Get()) != nullptr;
	Data.bEquip = Definition && Definition->IsEquippable();
	Data.bDrop = Location != EPDInventoryLocation::LootContainer;
	Data.bSell = (bInventory || Location == EPDInventoryLocation::Stash) && Context && Context->GetWorld()
		&& Context->GetWorld()->GetGameState<APDStationGameState>();
	Data.bQuickslot = bInventory && Definition && Definition->CanRegisterQuickslot();
	Data.bQuickslotRemove = bInventory && RegisteredQuickslot != INDEX_NONE;
	Data.EquipLabel = PDInventoryUI::GetText(bEquipment ? TEXT("Action.Unequip") : TEXT("Action.Equip"));
	Data.QuickslotLabel = PDInventoryUI::GetText(RegisteredQuickslot == INDEX_NONE ? TEXT("Action.Quickslot") : TEXT("Action.QuickslotChange"));
	Data.QuickslotRemoveLabel = FText::Format(PDInventoryUI::GetText(TEXT("Action.QuickslotRemoveNumber")), PDInventoryUI::GetQuickslotKeyTextForPlayer(RegisteredQuickslot, Player));
	return Data;
}

bool PDItemPresentation::CanPerformAction(const FPDItemActionData& Data, const EPDItemAction Action)
{
	switch (Action)
	{
	case EPDItemAction::Hold: return Data.bHold;
	case EPDItemAction::Take: return Data.bTake;
	case EPDItemAction::Use: return Data.bUse;
	case EPDItemAction::Equip: return Data.bEquip;
	case EPDItemAction::Split: return Data.bSplit;
	case EPDItemAction::Drop: return Data.bDrop;
	case EPDItemAction::UnloadAmmo: return Data.bUnloadAmmo;
	case EPDItemAction::RegisterQuickslot: return Data.bQuickslot;
	case EPDItemAction::UnregisterQuickslot: return Data.bQuickslotRemove;
	default: return false;
	}
}
