#include "UI/Raid/PDRaidResultWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScrollBox.h"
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
	Surface->SetBrushColor(FLinearColor(.012f, .02f, .03f, .96f));
	auto* SurfaceSlot = DetailsRoot->AddChildToCanvas(Surface);
	SurfaceSlot->SetAnchors(FAnchors(.18f, .06f, .82f, .94f));
	SurfaceSlot->SetOffsets(FMargin(0));
	auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	auto* ColumnSlot = DetailsRoot->AddChildToCanvas(Column);
	ColumnSlot->SetAnchors(FAnchors(.21f, .10f, .79f, .82f));
	ColumnSlot->SetOffsets(FMargin(0));
	const auto Label = [&](const FText& Text, const int32 Size, const FMargin LabelPadding)
	{
		auto* Widget = WidgetTree->ConstructWidget<UCommonTextBlock>();
		FSlateFontInfo Font = Title->GetFont();
		Font.Size = Size;
		Widget->SetFont(Font);
		Widget->SetColorAndOpacity(FSlateColor(FLinearColor(.93f, .9f, .83f)));
		Widget->SetText(Text);
		Column->AddChildToVerticalBox(Widget)->SetPadding(LabelPadding);
		return Widget;
	};
	DetailsTitle = Label(ResultText(bSuccess), 48, FMargin(0, 0, 0, 12));
	DetailsRegion = Label(FText::GetEmpty(), 22, FMargin(0, 0, 0, 20));
	DetailsStats = Label(FText::GetEmpty(), 22, FMargin(0, 0, 0, 28));
	DetailsCount = Label(NSLOCTEXT("PDRaidResult", "ReturnedItems", "갖고 나온 아이템"), 24, FMargin(0, 0, 0, 16));
	ReturnedScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("Scroll_ReturnedItems"));
	ReturnedScroll->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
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
}

void UPDRaidResultWidget::RefreshReturnedItems()
{
	if (!ReturnedGrid) return;
	const auto SetLabelFont = [&](UCommonTextBlock* Label, const int32 Size)
	{
		auto Font = Title->GetFont();
		Font.Size = Size;
		Label->SetFont(Font);
	};
	SetLabelFont(DetailsTitle, 48);
	SetLabelFont(DetailsRegion, 22);
	SetLabelFont(DetailsStats, 22);
	SetLabelFont(DetailsCount, 24);
	const FPDRaidResultPresentation& Result = DisplayedResult;
	const FPDRegionDefinition* Region = GetDefault<UPDGameFlowSettings>()->FindRegion(Result.RegionId);
	DetailsRegion->SetText(Region ? Region->DisplayName : FText::FromName(Result.RegionId));
	const int32 Seconds = FMath::Max(0, FMath::FloorToInt(Result.SurvivalSeconds));
	const FText Kills = Result.bHasKillCount
		? FText::Format(NSLOCTEXT("PDRaidResult", "KillCountUnit", "{0}킬"), FText::AsNumber(Result.KillCount))
		: FText::FromString(TEXT("—"));
	DetailsStats->SetText(FText::Format(NSLOCTEXT("PDRaidResult", "ReturnStats", "생존 시간 {0}    ·    AI 처치 {1}"),
		FText::FromString(FString::Printf(TEXT("%02d:%02d"), Seconds / 60, Seconds % 60)), Kills));
	DetailsCount->SetText(Result.RaidId.IsValid()
		? NSLOCTEXT("PDRaidResult", "ReturnedItems", "갖고 나온 아이템")
		: NSLOCTEXT("PDRaidResult", "ReturnWaiting", "결과 수신 대기 중"));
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
		ReturnedGrid->AddChildToUniformGrid(Cell, Index / ReturnedColumns, Index % ReturnedColumns);
		Cell->AddChildToVerticalBox(Tile);
		Tile->Setup(nullptr, Item, INDEX_NONE, 132.f, false);
		Tile->MakeHitTestInvisibleRecursive();
		auto* Name = WidgetTree->ConstructWidget<UCommonTextBlock>();
		SetLabelFont(Name, 16);
		Name->SetText(FText::Format(NSLOCTEXT("PDRaidResult", "ReturnedItemLabel", "{0} ×{1}"),
			PDInventoryUI::GetDisplayName(PDInventoryUI::FindDefinition(this, Item), Item), FText::AsNumber(Item.Quantity)));
		Name->SetAutoWrapText(true);
		Cell->AddChildToVerticalBox(Name)->SetPadding(FMargin(2, 4, 2, 8));
		++Index;
	}
}
