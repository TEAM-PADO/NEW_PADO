#include "UI/Station/PDStationOutfitWidget.h"

#include "Character/PDClothingMaterialComponent.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/WrapBox.h"
#include "TPSCharacterBase.h"
#include "UI/Common/PDButtonBase.h"

namespace
{
	const FName OutfitRequest(TEXT("Clothing"));
}

UPDStationOutfitWidget::UPDStationOutfitWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bIsBackHandler = true;
}

UPDClothingMaterialComponent* UPDStationOutfitWidget::GetClothing() const
{
	const auto* Character = Cast<ATPSCharacterBase>(GetOwningPlayerPawn());
	return Character ? Character->GetClothingMaterialComponent() : nullptr;
}

void UPDStationOutfitWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (auto* Close = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("CloseButton"))))
		Close->OnClicked().AddWeakLambda(this, [this] { DeactivateWidget(); });
	if (auto* Save = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("SaveButton"))))
	{
		Save->OnClicked().AddWeakLambda(this, [this]
		{
			auto* Controller = Cast<APDPlayerController>(GetOwningPlayer());
			if (!Controller || bSaving) return;
			bSaving = true;
			if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus"))))
				Status->SetText(NSLOCTEXT("PADO.StationOutfit", "Saving", "저장 중…"));
			RefreshSelection();
			Controller->RequestStationClothing(Selection);
		});
	}
}

void UPDStationOutfitWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	bSaving = false;
	bSaveConfirmed = false;
	Selection = {};
	if (auto* Controller = Cast<APDPlayerController>(GetOwningPlayer()))
	{
		if (const auto* State = Controller->GetPlayerState<APDPlayerState>())
			if (const auto* Clothing = GetClothing()) Selection = Clothing->ResolveSelection(State->GetClothingSelection());
		Controller->OnStationRequestResult.AddUniqueDynamic(this, &ThisClass::HandleSaveResult);
	}
	if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus")))) Status->SetText(FText::GetEmpty());
	BuildSwatches();
	RefreshSelection();
}

void UPDStationOutfitWidget::NativeOnDeactivated()
{
	if (auto* Controller = Cast<APDPlayerController>(GetOwningPlayer()))
	{
		Controller->OnStationRequestResult.RemoveDynamic(this, &ThisClass::HandleSaveResult);
		if (!bSaveConfirmed)
		{
			if (const auto* State = Controller->GetPlayerState<APDPlayerState>())
				if (auto* Clothing = GetClothing()) Clothing->ApplySelection(State->GetClothingSelection());
		}
	}
	Super::NativeOnDeactivated();
}

UWidget* UPDStationOutfitWidget::NativeGetDesiredFocusTarget() const
{
	return Swatches.IsEmpty() ? GetWidgetFromName(TEXT("CloseButton")) : Swatches[0].Button.Get();
}

void UPDStationOutfitWidget::BuildSwatches()
{
	Swatches.Reset();
	const auto* Clothing = GetClothing();
	for (const auto& [Part, Field] : UPDClothingMaterialComponent::Parts)
	{
		const FString Prefix = Part.ToString();
		auto* Colors = Cast<UWrapBox>(GetWidgetFromName(FName(Prefix + TEXT("Colors"))));
		if (!Colors) continue;
		Colors->ClearChildren();
		const auto* Palette = Clothing ? Clothing->GetPalette(Part) : nullptr;
		if (auto* Row = GetWidgetFromName(FName(Prefix + TEXT("Row"))))
			Row->SetVisibility(Palette ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (!Palette || !SwatchClass) continue;
		for (const auto& Option : Palette->Options)
		{
			if (!Option.Id.IsNone() && !Option.Material) continue;
			auto* Button = CreateWidget<UPDButtonBase>(GetOwningPlayer(), SwatchClass);
			if (!Button) continue;
			Colors->AddChildToWrapBox(Button);
			Button->SetToolTipText(Option.Label);
			if (auto* Chip = Cast<UBorder>(Button->GetWidgetFromName(TEXT("SwatchColor")))) Chip->SetBrushColor(Option.Swatch);
			Swatches.Add({Button, Field, Option.Id});
			Button->OnClicked().AddWeakLambda(this, [this, Field, Id = Option.Id]
			{
				auto* Preview = GetClothing();
				if (bSaving || !Preview) return;
				Selection.*Field = Id;
				Preview->ApplySelection(Selection);
				if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus")))) Status->SetText(FText::GetEmpty());
				RefreshSelection();
			});
		}
	}
}

void UPDStationOutfitWidget::RefreshSelection()
{
	for (const auto& Swatch : Swatches)
	{
		if (auto* Button = Swatch.Button.Get())
		{
			Button->SetIsEnabled(!bSaving);
			if (auto* Frame = Button->GetWidgetFromName(TEXT("SelectionFrame")))
				Frame->SetVisibility(Selection.*Swatch.Field == Swatch.Id ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		}
	}
	if (auto* Save = GetWidgetFromName(TEXT("SaveButton")))
		Save->SetIsEnabled(!bSaving && !Swatches.IsEmpty());
}

void UPDStationOutfitWidget::HandleSaveResult(FName Request, bool bSuccess, const FString& Reason)
{
	if (Request != OutfitRequest || !bSaving) return;
	bSaving = false;
	if (bSuccess)
	{
		// Keep the confirmed preview while PlayerState replication catches up.
		bSaveConfirmed = true;
		DeactivateWidget();
		return;
	}
	if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus"))))
		Status->SetText(Reason.IsEmpty() ? NSLOCTEXT("PADO.StationOutfit", "Failed", "저장에 실패했습니다. 다시 시도하세요.") : FText::FromString(Reason));
	RefreshSelection();
}
