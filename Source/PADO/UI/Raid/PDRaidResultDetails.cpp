#include "UI/Raid/PDRaidResultWidget.h"
#include "UI/Raid/PDRaidResultItems.h"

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
	// The saved WBP owns all fixed surfaces and the repeated item prototype.
	LoadingRoot = GetWidgetFromName(TEXT("LoadingSurface"));
	DetailsRoot = Cast<UCanvasPanel>(GetWidgetFromName(TEXT("ReturnDetails")));
	TransitionRoot = Cast<UCanvasPanel>(GetWidgetFromName(TEXT("OutcomeTransition")));
	TransitionTitle = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("OutcomeTitle")));
	DetailsTitle = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("DetailsTitle")));
	DetailsRegion = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("DetailsRegion")));
	DetailsStats = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("DetailsStats")));
	DetailsCount = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("DetailsCount")));
	DetailsEmpty = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("DetailsEmpty")));
	ReturnedGrid = Cast<UUniformGridPanel>(GetWidgetFromName(TEXT("ReturnedGrid")));
	ReturnedScroll = Cast<UScrollBox>(GetWidgetFromName(TEXT("Scroll_ReturnedItems")));
	ReturnedItemPrototype = Cast<USizeBox>(GetWidgetFromName(TEXT("ReturnedItemPrototype")));
	DetailsContinue = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("DetailsContinue")));
	DetailsLeave = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("DetailsLeave")));
	TransitionBars.Reset();
	for (int32 Index = 0; ; ++Index)
	{
		auto* Bar = Cast<UBorder>(GetWidgetFromName(*FString::Printf(TEXT("OutcomeBar%d"), Index)));
		if (!Bar) break;
		TransitionBars.Add(Bar);
	}
}
void UPDRaidResultWidget::RefreshReturnedItems()
{
	if (!ReturnedGrid) return;
	const FPDRaidResultPresentation& Result = DisplayedResult;
	const FPDRegionDefinition* Region = GetDefault<UPDGameFlowSettings>()->FindRegion(Result.RegionId);
	DetailsRegion->SetText(Region ? Region->DisplayName : Result.RegionId.IsNone()
		? NSLOCTEXT("PDRaidResult", "RaidSummary", "레이드 결과") : FText::FromName(Result.RegionId));
	const int32 Seconds = FMath::Max(0, FMath::FloorToInt(Result.SurvivalSeconds));
	const FText Kills = Result.bHasKillCount
		? FText::Format(NSLOCTEXT("PDRaidResult", "KillCountUnit", "{0}킬"), FText::AsNumber(Result.KillCount))
		: FText::FromString(TEXT("—"));
	const auto SetStat=[this](const TCHAR* Name,const FText& Value)
	{if(auto* Text=Cast<UCommonTextBlock>(GetWidgetFromName(Name))) Text->SetText(Value);};
	SetStat(TEXT("ResultKillValue"),Result.bHasKillCount ? FText::AsNumber(Result.KillCount) : FText::FromString(TEXT("—")));
	SetStat(TEXT("ResultSurvivalValue"),Result.RaidId.IsValid() ? FText::FromString(FString::Printf(TEXT("%02d:%02d"),Seconds/60,Seconds%60)) : FText::FromString(TEXT("—")));
	SetStat(TEXT("ResultCargoValue"),Result.RaidId.IsValid() ? FText::AsNumber(Result.ReturnedItems.Num()) : FText::FromString(TEXT("—")));
	SetStat(TEXT("ResultCargoLabel"),Result.bExtracted ? NSLOCTEXT("PDRaidResult","ReturnedStacks","귀환 물품 · 스택") : NSLOCTEXT("PDRaidResult","PreservedStacks","보존 물품 · 스택"));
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
	PDRaidResultItems::Populate(*this, *ReturnedGrid, ReturnedItemPrototype, Result.ReturnedItems, ReturnedColumns);
}

void PDRaidResultItems::Populate(UUserWidget& Owner, UUniformGridPanel& Grid, USizeBox* Prototype,
	const TArray<FPDRaidResultItem>& Items, int32 Columns)
{
	Grid.ClearChildren();
	if (!Prototype) return;
	Columns = FMath::Max(1, Columns);
	int32 Index = 0;
	for (const FPDRaidResultItem& Entry : Items)
	{
		auto* Cell = PDUIAuthored::Clone(Owner, Prototype);
		if (!Cell) continue;
		auto* Tile = Cast<UPDInventoryItemWidget>(PDUIAuthored::FindDescendant(*Cell, TEXT("Item_Returned")));
		auto* Name = Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Cell, TEXT("Text_ReturnedName")));
		if (!Tile) continue;
		FPDItemInstance Item;
		Item.ItemId = Entry.ItemId;
		Item.InstanceId = Entry.InstanceId;
		Item.Quantity = Entry.Quantity;
		Item.LoadedAmmo = Entry.LoadedAmmo;
		Item.LoadedAmmoItemId = Entry.LoadedAmmoItemId;
		Cell->SetVisibility(ESlateVisibility::HitTestInvisible);
		Grid.AddChildToUniformGrid(Cell, Index / Columns, Index % Columns);
		Tile->Setup(nullptr, Item, INDEX_NONE, Prototype->GetWidthOverride(), false);
		Tile->MakeHitTestInvisibleRecursive();
		if (Name)
		{
			const FText DisplayName = PDInventoryUI::GetDisplayName(PDInventoryUI::FindDefinition(&Owner, Item), Item);
			Name->SetText(DisplayName);
			Name->SetToolTipText(DisplayName);
		}
		++Index;
	}
}
