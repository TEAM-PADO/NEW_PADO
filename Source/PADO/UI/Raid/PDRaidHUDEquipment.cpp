#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Raid/PDRaidHUDUMG.h"

#include "Components/Border.h"
#include "Components/ProgressBar.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/PDUISettings.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

using PDRaidHUDUMG::Find;

namespace
{
	void ShowIfChanged(UWidget* Widget, bool bVisible)
	{
		const auto Visibility = bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		if (Widget && Widget->GetVisibility() != Visibility) Widget->SetVisibility(Visibility);
	}

	void SetTextIfChanged(UTextBlock* Widget, const FText& Text)
	{
		constexpr auto CompareMode = ETextIdenticalModeFlags::DeepCompare | ETextIdenticalModeFlags::LexicalCompareInvariants;
		if (Widget && !Widget->GetText().IdenticalTo(Text, CompareMode)) Widget->SetText(Text);
	}

	void SetCountIfChanged(UTextBlock* Widget, TOptional<int32>& DisplayedCount, int32 Count)
	{
		if (!Widget || (DisplayedCount.IsSet() && DisplayedCount.GetValue() == Count)) return;
		SetTextIfChanged(Widget, FText::AsNumber(Count));
		DisplayedCount = Count;
	}

	void SetItemTexture(UImage* Image, UTexture2D* Texture)
	{
		if (!Image) return;
		if (Texture && Image->GetBrush().GetResourceObject() != Texture) Image->SetBrushFromTexture(Texture, false);
		ShowIfChanged(Image, Texture != nullptr);
	}

	void SetBullet(UImage* Image, const FSlateBrush& Brush, const FLinearColor& Color)
	{
		if (!Image) return;
		if (Brush.GetResourceObject() && Image->GetBrush() != Brush) Image->SetBrush(Brush);
		if (Image->GetColorAndOpacity() != Color) Image->SetColorAndOpacity(Color);
	}

	void SetAmmoTextStyle(UTextBlock* Text, const FLinearColor& Color, FName Typeface, const UObject* FontObject)
	{
		if (!Text) return;
		if (Text->GetColorAndOpacity() != FSlateColor(Color)) Text->SetColorAndOpacity(FSlateColor(Color));
		FSlateFontInfo Font = Text->GetFont();
		if (FontObject)
		{
			if (Font.FontObject == FontObject) return;
			Font.FontObject = FontObject;
		}
		else
		{
			if (Font.TypefaceFontName == Typeface) return;
			Font.TypefaceFontName = Typeface;
		}
		Text->SetFont(Font);
	}
}

void UPDRaidHUDWidget::FItemSlot::Bind(UUserWidget* SlotWidget)
{
	*this = FItemSlot();
	if (!SlotWidget) return;
	Key = Find<UTextBlock>(SlotWidget, TEXT("Text_Key"));
	Count = SlotWidget->GetWidgetFromName(TEXT("Text_Count"));
	Selected = SlotWidget->GetWidgetFromName(TEXT("Frame_Selected"));
	Default = SlotWidget->GetWidgetFromName(TEXT("Frame_Default"));
	Missing = SlotWidget->GetWidgetFromName(TEXT("Missing_Icon"));
	Icon = Find<UImage>(SlotWidget, TEXT("Image_Item"));
	Shadow = Find<UImage>(SlotWidget, TEXT("Image_ItemShadow"));
	Accent = Find<UImage>(SlotWidget, TEXT("FX_Interaction"));
}

void UPDRaidHUDWidget::FItemSlot::Refresh(const FPDRaidHUDItem* Item, bool bSelected, bool bWeapon)
{
	const bool bOccupied = Item && Item->ItemId.IsValid();
	auto* Texture = bOccupied ? Item->Icon.Get() : nullptr;
	SetCountIfChanged(Cast<UTextBlock>(Count.Get()), DisplayedCount, Item ? Item->Count : 0);
	ShowIfChanged(Count.Get(), bOccupied && !bWeapon);
	ShowIfChanged(Selected.Get(), bSelected);
	ShowIfChanged(Default.Get(), !bSelected);
	ShowIfChanged(Missing.Get(), bOccupied && !Texture);
	SetItemTexture(Icon.Get(), Texture);
	SetItemTexture(Shadow.Get(), Texture);
}

void UPDRaidHUDWidget::FChoiceRow::Bind(UUserWidget* Widget)
{
	*this = FChoiceRow();
	Row = Widget;
	if (!Widget) return;
	Name = Find<UTextBlock>(Widget, TEXT("Text_Name"));
	Value = Find<UTextBlock>(Widget, TEXT("Text_Value"));
	Status = Find<UTextBlock>(Widget, TEXT("Text_Status"));
	Loaded = Find<UImage>(Widget, TEXT("Image_Loaded"));
	Selection = Widget->GetWidgetFromName(TEXT("Selection"));
}

void UPDRaidHUDWidget::BindEquipmentAndLists()
{
	for (int32 I = 0; I < UE_ARRAY_COUNT(QuickSlots); ++I)
		QuickSlots[I].Bind(Find<UUserWidget>(this, *FString::Printf(TEXT("Quick_%d"), I)));
	for (int32 I = 0; I < UE_ARRAY_COUNT(WeaponSlots); ++I)
	{
		WeaponSlots[I].Bind(Find<UUserWidget>(this, *FString::Printf(TEXT("Weapon_%d"), I)));
		SetTextIfChanged(WeaponSlots[I].Key.Get(), FText::AsNumber(I + 1));
		WeaponSizes[I] = GetWidgetFromName(*FString::Printf(TEXT("Size_Weapon_%d"), I));
	}
	WeaponFrontPose = GetWidgetFromName(TEXT("WeaponStackFront"));
	WeaponBackPose = GetWidgetFromName(TEXT("WeaponStackBack"));
	ItemGroup = GetWidgetFromName(TEXT("Group_Items"));
	AmmoArea = GetWidgetFromName(TEXT("Ammo_Area"));
	AmmoCountText = Find<UTextBlock>(this, TEXT("Text_Ammo"));
	ReloadText = GetWidgetFromName(TEXT("Text_Reloading"));
	AmmoKey = Find<UPDInputKeyWidget>(this, TEXT("Key_Ammo"));
	AmmoBullet = Find<UImage>(this, TEXT("Image_Bullet"));
	AmmoList = GetWidgetFromName(TEXT("Ammo_List"));
	AmmoTitle = Find<UTextBlock>(this, TEXT("Text_AmmoTitle"));
	AmmoHint = Find<UTextBlock>(this, TEXT("Text_AmmoHint"));
	for (int32 I = 0; I < UE_ARRAY_COUNT(AmmoRows); ++I)
		AmmoRows[I].Bind(Find<UUserWidget>(this, *FString::Printf(TEXT("AmmoRow_%d"), I)));
	ExitList = GetWidgetFromName(TEXT("Exit_List"));
	for (int32 I = 0; I < UE_ARRAY_COUNT(ExitRows); ++I)
		ExitRows[I].Bind(Find<UUserWidget>(this, *FString::Printf(TEXT("ExitRow_%d"), I)));
	ExitGauge = GetWidgetFromName(TEXT("Extraction_Gauge"));
	ExitCountdown = Find<UTextBlock>(this, TEXT("Text_Extraction"));
	ExitProgress = GetWidgetFromName(TEXT("Bar_Extraction"));
	DisplayedAmmoCount.Reset();
	DisplayedAmmoHintKey.Reset();
	DisplayedExitTime.Reset();
}

void UPDRaidHUDWidget::RefreshEquipmentAndLists(const UPDRaidHUDViewModel& Data, bool bSpectating, bool bShowExitList,
	bool bPreview, float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PD_RaidHUD_EquipmentAndLists);
	ShowIfChanged(ItemGroup.Get(), !bSpectating);
	for (int32 I = 0; I < UE_ARRAY_COUNT(QuickSlots); ++I)
	{
		if (auto* Key = QuickSlots[I].Key.Get()) SetTextIfChanged(Key, PDInventoryUI::GetQuickslotKeyText(I, this));
		QuickSlots[I].Refresh(Data.Quickslots.IsValidIndex(I) ? &Data.Quickslots[I] : nullptr, Data.SelectedQuickslot == I, false);
	}
	for (int32 I = 0; I < UE_ARRAY_COUNT(WeaponSlots); ++I)
		WeaponSlots[I].Refresh(Data.Weapons.IsValidIndex(I) ? &Data.Weapons[I] : nullptr,
			Data.SelectedWeapon == I && Data.SelectedQuickslot == INDEX_NONE, true);
	UpdateWeaponStack(Data, DeltaSeconds, bPreview);
	RefreshKeyHints(Data);
	RefreshBreathGauge(Data, bSpectating);

	const auto ST = &UPDRaidHUDViewModel::Text;
	const auto* Settings = GetDefault<UPDUISettings>();
	const auto AmmoColor = [this, Settings](const FGameplayTag Id)
	{
		const int32* Grade = Settings->AmmoGradeIndices.Find(Id);
		const int32 Rank = Grade ? *Grade : Id.GetTagName() == TEXT("Item.Id.Ammo.Rifle.Advanced") ? 3 : 0;
		return AmmoGradeColors.IsValidIndex(Rank) ? AmmoGradeColors[Rank] : FLinearColor::White;
	};
	ShowIfChanged(AmmoArea.Get(), Data.bHasMagazine);
	const FIntPoint NewCount(Data.LoadedAmmo, Data.ReserveAmmo);
	if (!DisplayedAmmoCount.IsSet() || DisplayedAmmoCount.GetValue() != NewCount)
	{
		SetTextIfChanged(AmmoCountText.Get(), FText::Format(ST(TEXT("Ammo.Count")), FText::AsNumber(NewCount.X), FText::AsNumber(NewCount.Y)));
		DisplayedAmmoCount = NewCount;
	}
	ShowIfChanged(ReloadText.Get(), Data.bReloading);
	SetTextIfChanged(Cast<UTextBlock>(ReloadText.Get()), ST(TEXT("Ammo.Reloading")));
	if (auto* Key = AmmoKey.Get(); Key && Key->Key != Settings->AmmoListKey) Key->SetKey(Settings->AmmoListKey);
	SetBullet(AmmoBullet.Get(), BulletIcon, AmmoColor(Data.LoadedAmmoId.IsValid() ? Data.LoadedAmmoId : Data.ReserveAmmoId));

	ShowIfChanged(AmmoList.Get(), Data.bAmmoListOpen);
	SetTextIfChanged(AmmoTitle.Get(), ST(TEXT("Ammo.Title")));
	if (!DisplayedAmmoHintKey.IsSet() || DisplayedAmmoHintKey.GetValue() != Settings->AmmoListKey)
	{
		SetTextIfChanged(AmmoHint.Get(), FText::Format(ST(TEXT("Ammo.Hint")), Settings->AmmoListKey.GetDisplayName(false)));
		DisplayedAmmoHintKey = Settings->AmmoListKey;
	}
	const int32 AmmoCount = FMath::Min(static_cast<int32>(UE_ARRAY_COUNT(AmmoRows)), Data.AmmoChoices.Num());
	const int32 Candidate = Data.AmmoChoices.IndexOfByPredicate([&Data](const auto& Choice) { return Choice.ItemId == Data.CandidateAmmo; });
	const int32 AmmoFirst = FMath::Clamp(Candidate - 2, 0, Data.AmmoChoices.Num() - AmmoCount);
	const FLinearColor LabelColor = FPDUIChromeBindings::ResolveColor(AmmoLabelColorRole, Presentation.Foreground, this);
	const FLinearColor FocusColor = FPDUIChromeBindings::ResolveColor(AmmoFocusedColorRole, Presentation.AmmoFocusedColor, this);
	for (int32 I = 0; I < UE_ARRAY_COUNT(AmmoRows); ++I)
	{
		auto& Row = AmmoRows[I];
		ShowIfChanged(Row.Row.Get(), I < AmmoCount);
		if (!Row.Row.IsValid() || I >= AmmoCount) continue;
		const auto& Choice = Data.AmmoChoices[AmmoFirst + I];
		SetTextIfChanged(Row.Name.Get(), Choice.Name);
		SetCountIfChanged(Row.Value.Get(), Row.DisplayedCount, Choice.Count);
		SetTextIfChanged(Row.Status.Get(), FText::GetEmpty());
		SetBullet(Row.Loaded.Get(), BulletIcon, AmmoColor(Choice.ItemId));
		ShowIfChanged(Row.Loaded.Get(), Choice.ItemId == Data.LoadedAmmoId);

		const bool bFocused = Data.bAmmoListOpen && Choice.ItemId == Data.CandidateAmmo;
		auto* Selection = Row.Selection.Get();
		if (Selection && bFocused && !Selection->IsVisible())
			if (auto* Border = Cast<UBorder>(Selection))
				if (auto* Material = Border->GetDynamicMaterial())
					Material->SetScalarParameterValue(TEXT("StartedAt"), float(FPlatformTime::Seconds() - GStartTime));
		ShowIfChanged(Selection, bFocused);
		const auto Color = bFocused ? FocusColor : LabelColor;
		const FName Typeface = bFocused ? Presentation.AmmoFocusedTypeface : Presentation.AmmoNormalTypeface;
		const UObject* FontObject = bFocused ? Presentation.AmmoFocusedFont.Get() : Presentation.AmmoNormalFont.Get();
		SetAmmoTextStyle(Row.Name.Get(), Color, Typeface, FontObject);
		SetAmmoTextStyle(Row.Value.Get(), Color, Typeface, FontObject);
	}

	ShowIfChanged(ExitList.Get(), bShowExitList);
	const int32 Exits = FMath::Min(static_cast<int32>(UE_ARRAY_COUNT(ExitRows)), Data.Extractions.Num());
	const int32 SelectedExit = Data.Extractions.IndexOfByPredicate([&Data](const auto& Point) { return Point.Id == Data.SelectedExtraction; });
	const int32 ExitFirst = FMath::Clamp(SelectedExit - 2, 0, Data.Extractions.Num() - Exits);
	for (int32 I = 0; I < UE_ARRAY_COUNT(ExitRows); ++I)
	{
		const auto& Row = ExitRows[I];
		ShowIfChanged(Row.Row.Get(), I < Exits);
		if (!Row.Row.IsValid() || I >= Exits) continue;
		const auto& Point = Data.Extractions[ExitFirst + I];
		SetTextIfChanged(Row.Name.Get(), Point.Name);
		SetTextIfChanged(Row.Value.Get(), FText::GetEmpty());
		SetTextIfChanged(Row.Status.Get(), Point.bAvailable ? FText::GetEmpty() : ST(TEXT("Extraction.Unavailable")));
		ShowIfChanged(Row.Selection.Get(), Point.Id == Data.SelectedExtraction);
	}
}

void UPDRaidHUDWidget::RefreshExitGauge(const UPDRaidHUDViewModel& Data, const FNumberFormattingOptions& Decimal)
{
	const bool bExtracting = Data.bExtracting && Data.ExtractionDuration > 0.f;
	ShowIfChanged(ExitGauge.Get(), bExtracting);
	if (!DisplayedExitTime.IsSet() || DisplayedExitTime.GetValue() != Data.ExtractionRemaining)
	{
		if (auto* Label = ExitCountdown.Get())
		{
			const auto ST = &UPDRaidHUDViewModel::Text;
			const FText Countdown = Data.ExtractionRemaining > 0.f
				? FText::Format(ST(TEXT("Extraction.Countdown")), FText::AsNumber(Data.ExtractionRemaining, &Decimal))
				: ST(TEXT("Extraction.Finishing"));
			if (!Label->GetText().EqualTo(Countdown)) Label->SetText(Countdown);
		}
		DisplayedExitTime = Data.ExtractionRemaining;
	}
	{
		const float Percent = bExtracting ? FMath::Clamp(1.f - Data.ExtractionRemaining / Data.ExtractionDuration, 0.f, 1.f) : 0.f;
		PDRaidHUDUMG::Percent(ExitProgress.Get(), Percent);
	}
}
