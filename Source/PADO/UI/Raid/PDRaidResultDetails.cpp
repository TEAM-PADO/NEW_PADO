#include "UI/Raid/PDRaidResultWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDRaidResultWidget::BuildReturnDetails()
{
	if (DetailsRoot || !WidgetTree || !WidgetTree->RootWidget) return;
	LegacyRoot = WidgetTree->RootWidget;
	auto* Host = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ResultHost"));
	WidgetTree->RootWidget = Host;
	auto* OldSlot = Host->AddChildToCanvas(LegacyRoot);
	OldSlot->SetAnchors(FAnchors(0, 0, 1, 1));
	OldSlot->SetOffsets(FMargin(0));
	DetailsRoot = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ReturnDetails"));
	auto* RootSlot = Host->AddChildToCanvas(DetailsRoot);
	RootSlot->SetAnchors(FAnchors(0, 0, 1, 1));
	RootSlot->SetOffsets(FMargin(0));
	DetailsRoot->SetVisibility(ESlateVisibility::Collapsed);
	auto* Backdrop = WidgetTree->ConstructWidget<UBorder>();
	Backdrop->SetBrushColor(FLinearColor(0, 0, 0, .55f));
	auto* BackdropSlot = DetailsRoot->AddChildToCanvas(Backdrop);
	BackdropSlot->SetAnchors(FAnchors(0, 0, 1, 1));
	BackdropSlot->SetOffsets(FMargin(0));
	auto* Surface = WidgetTree->ConstructWidget<UBorder>();
	FSlateBrush SurfaceBrush;
	SurfaceBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	SurfaceBrush.TintColor = FSlateColor(FLinearColor(.009f, .014f, .02f, .98f));
	SurfaceBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	SurfaceBrush.OutlineSettings.CornerRadii = FVector4(8.f, 8.f, 8.f, 8.f);
	SurfaceBrush.OutlineSettings.Width = 1.f;
	SurfaceBrush.OutlineSettings.Color = FSlateColor(FLinearColor(.12f, .16f, .18f));
	Surface->SetBrush(SurfaceBrush);
	auto* SurfaceSlot = DetailsRoot->AddChildToCanvas(Surface);
	SurfaceSlot->SetAnchors(FAnchors(.18f, .08f, .82f, .92f));
	SurfaceSlot->SetOffsets(FMargin(0));
	auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	auto* ColumnSlot = DetailsRoot->AddChildToCanvas(Column);
	ColumnSlot->SetAnchors(FAnchors(.21f, .12f, .79f, .79f));
	ColumnSlot->SetOffsets(FMargin(0));
	const auto Label = [&](const FText& Text, const int32 Size, const FMargin LabelPadding)
	{
		auto* Widget = WidgetTree->ConstructWidget<UCommonTextBlock>();
		FSlateFontInfo Font = Title ? Title->GetFont() : UPDUITheme::Resolve(this)->BodyFont;
		Font.Size = Size;
		Widget->SetFont(Font);
		Widget->SetColorAndOpacity(FSlateColor(FLinearColor(.93f, .9f, .83f)));
		Widget->SetText(Text);
		Column->AddChildToVerticalBox(Widget)->SetPadding(LabelPadding);
		return Widget;
	};
	DetailsRegion = Label(FText::GetEmpty(), 18, FMargin(0, 0, 0, 10));
	DetailsRegion->SetColorAndOpacity(FSlateColor(FLinearColor(.42f, .51f, .56f)));
	DetailsTitle = Label(ResultText(bSuccess), 42, FMargin(0, 0, 0, 24));
	DetailsStats = Label(FText::GetEmpty(), 24, FMargin(0, 0, 0, 28));
	auto* Divider = WidgetTree->ConstructWidget<UBorder>();
	Divider->SetBrushColor(FLinearColor(.09f, .13f, .16f));
	auto* DividerSize = WidgetTree->ConstructWidget<USizeBox>();
	DividerSize->SetHeightOverride(1.f);
	DividerSize->AddChild(Divider);
	Column->AddChildToVerticalBox(DividerSize)->SetPadding(FMargin(0, 0, 0, 24));
	DetailsCount = Label(NSLOCTEXT("PDRaidResult", "ReturnedItems", "갖고 나온 아이템"), 24, FMargin(0, 0, 0, 16));
	DetailsEmpty = Label(FText::GetEmpty(), 20, FMargin(0, 24, 0, 24));
	DetailsEmpty->SetColorAndOpacity(FSlateColor(FLinearColor(.42f, .51f, .56f)));
	DetailsEmpty->SetVisibility(ESlateVisibility::Collapsed);
	ReturnedScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Scroll_ReturnedItems"));
	ReturnedScroll->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
	ReturnedScroll->SetScrollbarThickness(FVector2D(4.f, 4.f));
	ReturnedScroll->SetScrollbarPadding(FMargin(12.f, 0.f, 0.f, 0.f));
	Column->AddChildToVerticalBox(ReturnedScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ReturnedGrid = WidgetTree->ConstructWidget<UUniformGridPanel>();
	ReturnedGrid->SetSlotPadding(FMargin(5));
	ReturnedScroll->AddChild(ReturnedGrid);
	DetailsContinue = PDUIAuthored::Clone(*this, PrimaryButton.Get());
	if (DetailsContinue)
	{
		DetailsContinue->SetButtonText(NSLOCTEXT("PDRaidResult", "Continue", "계속"));
		auto* ButtonSlot = DetailsRoot->AddChildToCanvas(DetailsContinue);
		ButtonSlot->SetAnchors(FAnchors(.64f, .86f, .79f, .91f));
		ButtonSlot->SetOffsets(FMargin(0));
	}
	DetailsLeave = PDUIAuthored::Clone(*this, LeaveButton.Get());
	if (DetailsLeave)
	{
		auto* LeaveSlot = DetailsRoot->AddChildToCanvas(DetailsLeave);
		LeaveSlot->SetAnchors(FAnchors(.42f, .86f, .61f, .91f));
		LeaveSlot->SetOffsets(FMargin(0));
	}
	TransitionRoot = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("OutcomeTransition"));
	auto* TransitionSlot = Host->AddChildToCanvas(TransitionRoot);
	TransitionSlot->SetAnchors(FAnchors(0, 0, 1, 1));
	TransitionSlot->SetOffsets(FMargin(0));
	auto* Black = WidgetTree->ConstructWidget<UBorder>();
	Black->SetBrushColor(FLinearColor::Black);
	auto* BlackSlot = TransitionRoot->AddChildToCanvas(Black);
	BlackSlot->SetAnchors(FAnchors(0, 0, 1, 1));
	BlackSlot->SetOffsets(FMargin(0));
	TransitionTitle = WidgetTree->ConstructWidget<UCommonTextBlock>(UCommonTextBlock::StaticClass(), TEXT("OutcomeTitle"));
	FSlateFontInfo OutcomeFont = Title ? Title->GetFont() : UPDUITheme::Resolve(this)->BodyFont;
	OutcomeFont.Size = 28;
	TransitionTitle->SetFont(OutcomeFont);
	TransitionTitle->SetJustification(ETextJustify::Center);
	TransitionTitle->SetColorAndOpacity(FSlateColor(FLinearColor(.93f, .90f, .83f)));
	auto* TitleSlot = TransitionRoot->AddChildToCanvas(TransitionTitle);
	TitleSlot->SetAnchors(FAnchors(.33f, .5f, .67f, .5f));
	TitleSlot->SetOffsets(FMargin(0, -24, 0, 48));
	for (int32 Side = 0; Side < 2; ++Side)
	{
		for (int32 Stripe = 0; Stripe < 2; ++Stripe)
		{
			auto* Bar = WidgetTree->ConstructWidget<UBorder>();
			TransitionBars.Add(Bar);
			auto* BarSlot = TransitionRoot->AddChildToCanvas(Bar);
			BarSlot->SetAnchors(FAnchors(Side == 0 ? .06f : .69f, .5f, Side == 0 ? .31f : .94f, .5f));
			BarSlot->SetOffsets(FMargin(0, -6.f + Stripe * 6.f, 0, 6.f));
		}
	}
}

void UPDRaidResultWidget::RefreshReturnedItems()
{
	if (!ReturnedGrid) return;
	const auto SetLabelFont = [&](UCommonTextBlock* Label, const int32 Size)
	{
		auto Font = Title ? Title->GetFont() : UPDUITheme::Resolve(this)->BodyFont;
		Font.Size = Size;
		Label->SetFont(Font);
	};
	SetLabelFont(DetailsTitle, 42);
	SetLabelFont(DetailsRegion, 18);
	SetLabelFont(DetailsStats, 24);
	SetLabelFont(DetailsCount, 20);
	const FPDRaidResultPresentation& Result = DisplayedResult;
	const FPDRegionDefinition* Region = GetDefault<UPDGameFlowSettings>()->FindRegion(Result.RegionId);
	DetailsRegion->SetText(Region ? Region->DisplayName : Result.RegionId.IsNone()
		? NSLOCTEXT("PDRaidResult", "RaidSummary", "레이드 결과") : FText::FromName(Result.RegionId));
	DetailsTitle->SetColorAndOpacity(FSlateColor(bSuccess
		? FLinearColor(.38f, .70f, .53f) : FLinearColor(.88f, .39f, .31f)));
	const int32 Seconds = FMath::Max(0, FMath::FloorToInt(Result.SurvivalSeconds));
	const FText Kills = Result.bHasKillCount
		? FText::Format(NSLOCTEXT("PDRaidResult", "KillCountUnit", "{0}킬"), FText::AsNumber(Result.KillCount))
		: FText::FromString(TEXT("—"));
	DetailsStats->SetText(FText::Format(NSLOCTEXT("PDRaidResult", "ReturnStats", "생존 시간 {0}    ·    AI 처치 {1}"),
		Result.RaidId.IsValid() ? FText::FromString(FString::Printf(TEXT("%02d:%02d"), Seconds / 60, Seconds % 60))
			: FText::FromString(TEXT("—")), Kills));
	DetailsCount->SetText(Result.RaidId.IsValid()
		? Result.bExtracted ? NSLOCTEXT("PDRaidResult", "ReturnCargo", "갖고 나온 물품")
			: NSLOCTEXT("PDRaidResult", "PreservedCargo", "보존한 물품")
		: NSLOCTEXT("PDRaidResult", "ReturnWaiting", "결과 수신 대기 중"));
	DetailsEmpty->SetText(Result.RaidId.IsValid()
		? Result.bExtracted ? NSLOCTEXT("PDRaidResult", "NoReturnCargo", "갖고 나온 물품이 없습니다.")
			: NSLOCTEXT("PDRaidResult", "NoPreservedCargo", "보존한 물품이 없습니다.")
		: NSLOCTEXT("PDRaidResult", "ReceivingResult", "레이드 기록을 확인하고 있습니다."));
	DetailsEmpty->SetVisibility(Result.ReturnedItems.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ReturnedGrid->ClearChildren();
	const auto ItemClass = PDInventoryUI::GetPresentation(this).ItemClass.LoadSynchronous();
	if (!ItemClass) return;
	int32 Index = 0;
	for (const FPDRaidResultItem& Entry : Result.ReturnedItems)
	{
		auto* Tile = CreateWidget<UPDInventoryItemWidget>(this, ItemClass);
		if (!Tile) continue;
		FPDItemInstance Item;
		Item.ItemId = Entry.ItemId;
		Item.InstanceId = Entry.InstanceId;
		Item.Quantity = Entry.Quantity;
		Item.LoadedAmmo = Entry.LoadedAmmo;
		Item.LoadedAmmoItemId = Entry.LoadedAmmoItemId;
		auto* Cell = WidgetTree->ConstructWidget<UVerticalBox>();
		auto* CellSize = WidgetTree->ConstructWidget<USizeBox>();
		CellSize->SetWidthOverride(132.f);
		CellSize->AddChild(Cell);
		ReturnedGrid->AddChildToUniformGrid(CellSize, Index / ReturnedColumns, Index % ReturnedColumns);
		Cell->AddChildToVerticalBox(Tile);
		Tile->Setup(nullptr, Item, INDEX_NONE, 132.f, false);
		Tile->MakeHitTestInvisibleRecursive();
		auto* Name = WidgetTree->ConstructWidget<UCommonTextBlock>();
		SetLabelFont(Name, 16);
		const FText DisplayName = PDInventoryUI::GetDisplayName(PDInventoryUI::FindDefinition(this, Item), Item);
		Name->SetText(DisplayName);
		Name->SetToolTipText(DisplayName);
		Name->SetAutoWrapText(false);
		Name->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		Name->SetClipping(EWidgetClipping::ClipToBounds);
		Cell->AddChildToVerticalBox(Name)->SetPadding(FMargin(2, 4, 2, 8));
		++Index;
	}
}
