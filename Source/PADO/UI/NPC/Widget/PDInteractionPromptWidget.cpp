// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Widget/PDInteractionPromptWidget.h"

#include "Character/PDPlayerController.h"
#include "CommonInputSubsystem.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedPlayerInput.h"
#include "Engine/LocalPlayer.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UObject/ConstructorHelpers.h"
#include "CommonTextBlock.h"
#include "Components/BorderSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/HorizontalBox.h"
#include "UI/Common/PDInputKeyWidget.h"

namespace PDInteractionPromptWidget
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_NPC.ST_NPC");

	FKey FindInteractionKey(const ULocalPlayer* Player)
	{
		const auto* Controller = Player ? Cast<APDPlayerController>(Player->GetPlayerController(Player->GetWorld())) : nullptr;
		const auto* Input = Controller ? Cast<UEnhancedPlayerInput>(Controller->PlayerInput) : nullptr;
		if (!Input || !Controller->GetInteractionAction()) return {};

		const auto* CommonInput = UCommonInputSubsystem::Get(Player);
		const auto Device = CommonInput ? CommonInput->GetCurrentInputType() : ECommonInputType::MouseAndKeyboard;
		for (const FEnhancedActionKeyMapping& Mapping : Input->GetEnhancedActionMappingsView())
		{
			if (Mapping.Action != Controller->GetInteractionAction()) continue;
			const FKey Key = Mapping.Key.GetVirtualKey();
			if (Key.IsValid() && Key.IsGamepadKey() == (Device == ECommonInputType::Gamepad)
				&& Key.IsTouch() == (Device == ECommonInputType::Touch)) return Key;
		}
		return {};
	}
}

UPDInteractionPromptWidget::UPDInteractionPromptWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FClassFinder<UUserWidget> Layout(TEXT("/Game/PADO/UI/NPC/WBP_NPCPrompt"));
	if (Layout.Succeeded()) LayoutClass = Layout.Class;
}

FText UPDInteractionPromptWidget::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDInteractionPromptWidget::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

FName UPDInteractionPromptWidget::GetTableId()
{
	return FName(PDInteractionPromptWidget::TableId);
}

TSharedRef<SWidget> UPDInteractionPromptWidget::RebuildWidget()
{
	PDNPCDesigner::InstallLayout(this,LayoutClass);
	MarkerText = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("MarkerText")));
	NameText = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("NameText")));
	PromptRow = Cast<UHorizontalBox>(PDNPCDesigner::FindWidget(this, TEXT("PromptRow")));
	ActionText = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("ActionText")));
	LootKeyText = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, TEXT("LootKeyText")));
	if (LootKeyText)
	{
		LootKeyText->SetJustification(ETextJustify::Center);
		if (auto* KeySlot = Cast<UBorderSlot>(LootKeyText->Slot))
		{
			KeySlot->SetHorizontalAlignment(HAlign_Center);
			KeySlot->SetVerticalAlignment(VAlign_Center);
		}
	}
	PromptKey = Cast<UPDInputKeyWidget>(PDNPCDesigner::FindWidget(this, TEXT("PromptKey")));
	const TSharedRef<SWidget> Widget = Super::RebuildWidget();
	if (!IsDesignTime()) UpdateKeyPresentation();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	return Widget;
}

void UPDInteractionPromptWidget::RefreshInteractionKey(const ULocalPlayer* LocalPlayer)
{
	const FKey Key = PDInteractionPromptWidget::FindInteractionKey(LocalPlayer);
	if (InteractionKey != Key)
	{
		InteractionKey = Key;
		UpdateKeyPresentation();
	}
}

void UPDInteractionPromptWidget::UpdateKeyPresentation()
{
	const bool bVisible = bWantsKey && InteractionKey.IsValid();
	const auto KeyVisibility = bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (PromptKey)
	{
		if (bVisible && PromptKey->Key != InteractionKey) PromptKey->SetKey(InteractionKey);
		PromptKey->SetVisibility(KeyVisibility);
	}
	if (LootKeyText)
	{
		if (bVisible) LootKeyText->SetText(PDInputKey::KeyLabel(InteractionKey));
		LootKeyText->SetVisibility(KeyVisibility);
		RefreshLootMarkerWidth();
	}
}

void UPDInteractionPromptWidget::SetName(const FText& Name)
{
	if (NameText)
	{
		NameText->SetText(Name);
		NameText->SetVisibility(Name.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UPDInteractionPromptWidget::SetMarker(const FText& Marker)
{
	if (MarkerText)
	{
		MarkerText->SetText(Marker);
		MarkerText->SetVisibility(Marker.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

FText UPDInteractionPromptWidget::GetMarker() const
{
	return MarkerText && MarkerText->GetVisibility() != ESlateVisibility::Collapsed ? MarkerText->GetText() : FText::GetEmpty();
}

void UPDInteractionPromptWidget::SetPrompt(const FText& Action, bool bShow, bool bShowKey)
{
	if (ActionText)
	{
		ActionText->SetText(Action);
	}
	const auto PromptVisibility = bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (PromptRow)
	{
		PromptRow->SetVisibility(PromptVisibility);
	}
	if (bWantsKey != (bShow && bShowKey))
	{
		bWantsKey = bShow && bShowKey;
		UpdateKeyPresentation();
	}
}

bool UPDInteractionPromptWidget::IsPromptVisible() const
{
	return PromptRow && PromptRow->GetVisibility() != ESlateVisibility::Collapsed;
}

void UPDInteractionPromptWidget::FitLootDetailsToViewport(
	const FVector2D& MarkerPosition, const FVector2D& ViewportSize, float Margin)
{
	if (!IsPromptVisible()) return;

	const auto* DetailsSlot = Cast<UCanvasPanelSlot>(PromptRow->Slot);
	if (!DetailsSlot) return;

	const FVector2D MarkerSize = GetDesiredSize();
	const FVector2D DetailsSize = PromptRow->GetDesiredSize();
	const double Gap = DetailsSlot->GetPosition().X;
	const double MarkerRight = MarkerPosition.X + .5 * MarkerSize.X;
	const double MarkerLeft = MarkerRight - MarkerSize.X;
	const bool bFitsOnRight = MarkerRight + Gap + DetailsSize.X <= ViewportSize.X - Margin;
	const bool bFitsOnLeft = MarkerLeft - Gap - DetailsSize.X >= Margin;
	const double ShiftX = !bFitsOnRight && (bFitsOnLeft || MarkerPosition.X > .5 * ViewportSize.X)
		? -MarkerSize.X - DetailsSize.X - 2.0 * Gap : 0.0;
	const double InsetY = FMath::Min(.5 * DetailsSize.Y + Margin, .5 * ViewportSize.Y);
	const double ShiftY = FMath::Clamp(MarkerPosition.Y, InsetY, ViewportSize.Y - InsetY) - MarkerPosition.Y;
	const FVector2D Translation(ShiftX, ShiftY);
	if (!PromptRow->GetRenderTransform().Translation.Equals(Translation)) PromptRow->SetRenderTranslation(Translation);
}

void UPDInteractionPromptWidget::RefreshLootMarkerWidth()
{
	if (!LootKeyText) return;
	auto* Marker = Cast<USizeBox>(PDNPCDesigner::FindWidget(this, TEXT("MarkerSize")));
	if (!Marker || !Marker->IsWidthOverride()) return;
	if (SizedLootMarker.Get() != Marker)
	{
		SizedLootMarker = Marker;
		AuthoredLootMarkerWidth = Marker->GetWidthOverride();
	}

	float Width = AuthoredLootMarkerWidth;
	if (LootKeyText->IsVisible())
	{
		// Leave room on both sides of longer bindings inside the outlined marker.
		constexpr float KeyInset = 4.f;
		LootKeyText->ForceLayoutPrepass();
		const float TextWidth = static_cast<float>(LootKeyText->GetDesiredSize().X);
		Width = FMath::Max(Width, FMath::CeilToFloat(TextWidth + 2.f * KeyInset));
	}
	if (Width != Marker->GetWidthOverride())
	{
		Marker->SetWidthOverride(Width);
		ForceLayoutPrepass();
	}
}
