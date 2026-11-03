#include "UI/Raid/PDRaidHUDWidget.h"

#include "Components/CanvasPanelSlot.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UI/Common/PDUIAccentMotion.h"

void UPDRaidHUDWidget::UpdateWeaponStack(const UPDRaidHUDViewModel& Data, const float DeltaSeconds, const bool bImmediate)
{
	UWidget* FrontPose = GetWidgetFromName(TEXT("WeaponStackFront"));
	UWidget* BackPose = GetWidgetFromName(TEXT("WeaponStackBack"));
	const auto* FrontSlot = FrontPose ? Cast<UCanvasPanelSlot>(FrontPose->Slot) : nullptr;
	const auto* BackSlot = BackPose ? Cast<UCanvasPanelSlot>(BackPose->Slot) : nullptr;
	// Custom HUDs without the authored pose markers retain their own layout.
	if (!FrontSlot || !BackSlot) return;
	int32 Selected = Data.SelectedWeapon;
	if (Selected < 0 || Selected > 1) Selected = WeaponStackFront == INDEX_NONE ? 0 : WeaponStackFront;
	const bool HasFirst = Data.Weapons.IsValidIndex(0) && Data.Weapons[0].ItemId.IsValid();
	const bool HasSecond = Data.Weapons.IsValidIndex(1) && Data.Weapons[1].ItemId.IsValid();
	if (HasFirst != HasSecond) Selected = HasFirst ? 0 : 1;
	if (!bWeaponStackInitialized || bImmediate)
	{
		bWeaponStackInitialized = true;
		WeaponStackFront = WeaponStackZFront = Selected;
		WeaponSwapElapsed = WeaponSwapDuration;
		for (int32 I = 0; I < 2; ++I) WeaponDepthStart[I] = WeaponDepth[I] = I == Selected ? 0.f : 1.f;
	}
	else
	{
		if (Selected != WeaponStackFront)
		{
			WeaponStackFront = Selected;
			WeaponSwapElapsed = 0.f;
			for (int32 I = 0; I < 2; ++I) WeaponDepthStart[I] = WeaponDepth[I];
		}
		WeaponSwapElapsed += FMath::Max(0.f, DeltaSeconds);
		const float Progress = WeaponSwapDuration > 0.f ? FMath::Clamp(WeaponSwapElapsed / WeaponSwapDuration, 0.f, 1.f) : 1.f;
		const float Ease = Progress * Progress * (3.f - 2.f * Progress);
		for (int32 I = 0; I < 2; ++I) WeaponDepth[I] = FMath::Lerp(WeaponDepthStart[I], I == Selected ? 0.f : 1.f, Ease);
		if (Progress >= .5f) WeaponStackZFront = Selected;
	}
	for (int32 I = 0; I < 2; ++I)
	{
		UWidget* Weapon = GetWidgetFromName(*FString::Printf(TEXT("Size_Weapon_%d"), I));
		auto* WeaponCanvasSlot = Weapon ? Cast<UCanvasPanelSlot>(Weapon->Slot) : nullptr;
		if (!WeaponCanvasSlot) continue;
		const float Depth = WeaponDepth[I];
		const FVector2D Position = FMath::Lerp(FrontSlot->GetPosition(), BackSlot->GetPosition(), Depth);
		Weapon->SetRenderTranslation(Position - WeaponCanvasSlot->GetPosition());
		Weapon->SetRenderScale(FMath::Lerp(FrontPose->GetRenderTransform().Scale, BackPose->GetRenderTransform().Scale, Depth));
		Weapon->SetRenderOpacity(FMath::Lerp(FrontPose->GetRenderOpacity(), BackPose->GetRenderOpacity(), Depth));
		WeaponCanvasSlot->SetZOrder(I == WeaponStackZFront ? 11 : 10);
		if (auto* Tile = Cast<UUserWidget>(GetWidgetFromName(*FString::Printf(TEXT("Weapon_%d"), I))))
		{
			const float Phase = WeaponSwapDuration > 0.f ? FMath::Clamp(WeaponSwapElapsed / WeaponSwapDuration, 0.f, 1.f) : 1.f;
			const bool bOccupied = I == 0 ? HasFirst : HasSecond;
			PDUIAccent::Paint(*Tile, TEXT("FX_Interaction"), 0.f,
				bOccupied && I == Selected && !bImmediate ? FMath::Sin(PI * Phase) : 0.f, Phase);
		}
	}
}
