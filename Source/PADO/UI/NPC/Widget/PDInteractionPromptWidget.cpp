// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Widget/PDInteractionPromptWidget.h"

#include "Blueprint/WidgetTree.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UObject/ConstructorHelpers.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "Styling/CoreStyle.h"

namespace PDInteractionPromptWidget
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_NPC.ST_NPC");
	const FMargin PanelPadding(8.f, 6.f);
	const FMargin KeyPadding(8.f, 4.f);
	const FMargin ActionPadding(10.f, 0.f, 4.f, 0.f);
	/** 의뢰 표시 색이다(노랑). */
	const FLinearColor MarkerColor(1.f, .8f, .25f);
}

UPDInteractionPromptWidget::UPDInteractionPromptWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 이름 규칙으로 크기를 바꾸지 않고, 아래에서 화면 공간용 본문 크기를 직접 적용한다.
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
		LootKeyText->SetText(EKeys::E.GetDisplayName());
		LootKeyText->SetJustification(ETextJustify::Center);
		if (auto* KeySlot = Cast<UBorderSlot>(LootKeyText->Slot))
		{
			KeySlot->SetHorizontalAlignment(HAlign_Center);
			KeySlot->SetVerticalAlignment(VAlign_Center);
		}
	}
	if (auto* Key = Cast<UPDInputKeyWidget>(PDNPCDesigner::FindWidget(this, TEXT("PromptKey")))) Key->SetKey(EKeys::E);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	return Super::RebuildWidget();
}

void UPDInteractionPromptWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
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

void UPDInteractionPromptWidget::SetPrompt(const FText& Action, bool bShow)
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
	if (LootKeyText)
	{
		LootKeyText->SetVisibility(PromptVisibility);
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
