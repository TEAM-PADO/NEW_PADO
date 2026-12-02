#include "UI/NPC/Widget/PDNPCServicePages.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"
#include "UI/NPC/Widget/PDNPCMenuBookmark.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "Components/CanvasPanel.h"
#include "Components/Image.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Widget/PDResearchStageButton.h"
#include "Misc/ScopeExit.h"

namespace PDResearchPage
{
	// These indices identify the existing artwork and custom layouts' named sockets.
	const FName IconOrder[] = { TEXT("Research_MaxHealth"), TEXT("Research_HealAmount"), TEXT("Research_HealTime"),
		TEXT("Research_GunDamage"), TEXT("Research_ReloadTime"), TEXT("Research_InventorySlots"),
		TEXT("Research_CarryWeight"), TEXT("Research_RunNoise") };
	// Original station board in reading order, left to right and top to bottom.
	const FName StationCardOrder[] = {
		IconOrder[0], IconOrder[1], IconOrder[2], IconOrder[7], IconOrder[6], IconOrder[5], IconOrder[3], IconOrder[4]};

	FText Text(const TCHAR* Key) { return UPDServiceViewModel::Text(Key); }
	bool IsValidRow(const FPDServiceResearchData* Row)
	{
		return Row && !Row->Values.IsEmpty() && Row->Values.Num() == Row->Costs.Num();
	}
	void SetTrackIdentity(UUserWidget& Track, FName Id, const FPDServiceResearchData& Row)
	{
		const int32 IconIndex = MakeArrayView(IconOrder).Find(Id);
		if (auto* Icon = Cast<UPDResearchIcon>(Track.GetWidgetFromName(TEXT("TrackIcon"))))
		{
			if (IconIndex != INDEX_NONE) Icon->Kind = IconIndex;
			else Icon->SetVisibility(ESlateVisibility::Hidden);
		}
		if (auto* Name = Cast<UCommonTextBlock>(Track.GetWidgetFromName(TEXT("TrackName"))))
		{
			Name->SetText(IconIndex == INDEX_NONE ? Text(*Row.TitleKey.ToString())
				: Text(*(TEXT("Research.UI.") + Id.ToString())));
		}
	}
	FText ValueText(const FPDServiceResearchData& Row, float Value)
	{
		const FText ValueLabel = Row.bPercent ? FText::AsPercent(Value) : FText::Format(Text(TEXT("Research.ValueUnit")),
			FText::AsNumber(Value), Text(*Row.UnitKey.ToString()));
		return Value > 0 ? FText::Format(Text(TEXT("Research.UI.Positive")), ValueLabel) : ValueLabel;
	}
}

void UPDNPCResearchPage::Refresh()
{
	using namespace PDResearchPage;
	if (Screen().IsDialogShown() || Screen().GetActiveTab() != EPDServiceTab::Upgrade) return;

	UUserWidget* View = MountView(Screen().ResearchViewClass);
	if (!View) return;
	const auto Find = [View](const TCHAR* Name) { return View->GetWidgetFromName(Name); };
	const auto Label = [Find](const TCHAR* Name, const FText& Value) {
		if (auto* Block = Cast<UCommonTextBlock>(Find(Name))) { Block->SetText(Value); Block->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible); }
	};
	auto* Tracks = Cast<UHorizontalBox>(Find(TEXT("ResearchTracks")));
	auto* Cards = Cast<UWrapBox>(Find(TEXT("ResearchCards")));
	auto* OrbitCanvas = Cast<UPanelWidget>(Find(TEXT("ResearchOrbitCanvas")));
	const bool bSeparateStagePicker = Cards || OrbitCanvas;
	auto* StagePicker = Cast<UPanelWidget>(Find(TEXT("ResearchStagePicker")));
	auto* Purchase = Cast<UPDButtonBase>(Find(TEXT("ResearchPurchase")));
	auto* Cancel = Cast<UPDButtonBase>(Find(TEXT("ResearchCancel")));
	if ((!Tracks && !bSeparateStagePicker) || (bSeparateStagePicker && !StagePicker) || !Purchase || !Cancel || !Screen().ResearchTrackClass || !Screen().ResearchStageRowClass) return;
	BeginRows({Tracks, Cards, StagePicker, Cast<UPanelWidget>(Find(TEXT("ResearchCostSlots")))});
	ON_SCOPE_EXIT { EndRows(); };
	if (OrbitCanvas && !Cards)
	{
		for (int32 I = 0; ; ++I)
		{
			auto* Socket = Cast<UPanelWidget>(Find(*FString::Printf(TEXT("ResearchSocket%d"), I)));
			if (!Socket) break;
			RegisterRows(Socket);
		}
	}
	Purchase->SetIsEnabled(false); Cancel->SetVisibility(ESlateVisibility::Collapsed);
	ResearchFocusTarget = nullptr;
	for (const TCHAR* Name : {TEXT("ResearchNotice"),TEXT("ResearchTitle"),TEXT("ResearchStage"),TEXT("ResearchEffect"),TEXT("ResearchCost"),TEXT("ResearchReason"),TEXT("ResearchShortage"),TEXT("ResearchCompleted")}) Label(Name,FText::GetEmpty());
	UPDServiceTradeBinding* Binding = GetServiceBinding();
	UPDServiceComponent* Service = Binding ? Binding->GetService() : nullptr;
	UPDInventoryComponent* Inventory = Binding ? Binding->GetInventory() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	const UDataTable* Table = Service ? Service->GetServiceResearch() : nullptr;
	if (!Table) { Label(TEXT("ResearchNotice"),Text(TEXT("Progress.Unavailable"))); return; }
	const FPDServiceRuntimeState& State = Service->GetRuntimeState();
	const int64 InventoryRevision = Inventory ? Inventory->GetRevision() : -1;
	if (ResearchProgressRevision != State.Revision || ResearchInventoryRevision != InventoryRevision)
	{
		ConfirmResearch = NAME_None;
		ResearchProgressRevision = State.Revision; ResearchInventoryRevision = InventoryRevision;
	}
	const bool bUnlocked = State.UnlockedServices.Contains(FName(TEXT("Research")));
	const UPDServiceViewModel* Model = GetServiceViewModel();
	const bool bWaiting = Screen().IsBusy() || (Model && Model->bCanRetry);
	if (!bUnlocked) Label(TEXT("ResearchNotice"),Text(TEXT("Research.Locked")));
	else if (Screen().IsServiceLocked()) Label(TEXT("ResearchNotice"),Text(TEXT("Reject.ReadyLocked")));
	TArray<FName> Ids;
	for (const FName Id : Cards ? MakeArrayView(StationCardOrder) : MakeArrayView(IconOrder))
	{
		if (IsValidRow(Table->FindRow<FPDServiceResearchData>(Id, TEXT("Research UI"), false))) Ids.Add(Id);
	}
	TArray<FName> Remaining = Table->GetRowNames(); Remaining.Sort(FNameLexicalLess());
	for (FName Id : Remaining) if (!Ids.Contains(Id) && IsValidRow(Table->FindRow<FPDServiceResearchData>(Id, TEXT("Research UI"), false))) Ids.Add(Id);
	if (Ids.IsEmpty()) { Label(TEXT("ResearchNotice"),Text(TEXT("Progress.Unavailable"))); return; }
	if (!Ids.Contains(SelectedResearch)) { SelectedResearch = Ids[0]; SelectedResearchStage = 0; bResearchFollowNext = true; }
	const auto* Selected = Table->FindRow<FPDServiceResearchData>(SelectedResearch, TEXT("Research UI"), false);
	const int32 Level = State.GetResearchLevel(SelectedResearch);
	if (Level < 0 || Level > Selected->Values.Num()) { Label(TEXT("ResearchNotice"),Text(TEXT("Progress.Unavailable"))); return; }
	if (bResearchFollowNext || SelectedResearchStage <= 0 || SelectedResearchStage > Selected->Values.Num()) SelectedResearchStage = FMath::Min(Level + 1, Selected->Values.Num());
	const auto Tooltip = [&](UWidget& Widget, const FText& Title, const FText& Detail)
	{
		const auto* Prototype = Cast<UUserWidget>(Find(TEXT("ResearchTooltipPrototype")));
		auto* Tip = Cast<UUserWidget>(Widget.GetToolTip());
		if (Prototype && (!Tip || Tip->GetClass() != Prototype->GetClass())) Tip = CreateWidget<UUserWidget>(&Screen(), Prototype->GetClass());
		if (!Tip) { Widget.SetToolTipText(Detail); return; }
		if (auto* Name = Cast<UCommonTextBlock>(Tip->GetWidgetFromName(TEXT("HintTitle")))) Name->SetText(Title);
		if (auto* Body = Cast<UCommonTextBlock>(Tip->GetWidgetFromName(TEXT("HintBody")))) Body->SetText(Detail);
		Widget.SetToolTip(Tip);
	};
	const auto AddStage = [&](FName Id, const FPDServiceResearchData& Row, int32 Current, int32 Stage, UPanelWidget& Parent)
	{
		bool bCreated = false;
		auto* StageRow = UseRow(&Parent, Screen().ResearchStageRowClass, FName(*FString::Printf(TEXT("%s/%d"), *Id.ToString(), Stage)), &bCreated);
		if (!StageRow) return;
		auto* Node = Cast<UPDResearchStageButton>(StageRow->GetWidgetFromName(TEXT("StageNode")));
		if (!Node) return;
		if (auto* Number = Cast<UCommonTextBlock>(StageRow->GetWidgetFromName(TEXT("StageNumber")))) Number->SetText(FText::AsNumber(Stage));
		if (bCreated) Node->Rename(*MakeUniqueObjectName(Node->GetOuter(),Node->GetClass(),FName(*FString::Printf(TEXT("ResearchNode_%s_Stage%d_Node"),*Id.ToString(),Stage))).ToString());
		if (UWidget* Line = StageRow->GetWidgetFromName(TEXT("StageConnectorSize"))) Line->SetVisibility(Stage > 1 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Node->SetStageState(Stage <= Current, Id == SelectedResearch && Stage == SelectedResearchStage, Stage == Current + 1 && bUnlocked && !Screen().IsServiceLocked());
		if (Id == SelectedResearch && Stage == SelectedResearchStage && (!bSeparateStagePicker || !bResearchFollowNext)) ResearchFocusTarget = Node;
		Tooltip(*Node, Text(*Row.TitleKey.ToString()), FText::Format(Text(TEXT("Research.UI.Node")), Text(*Row.TitleKey.ToString()), FText::AsNumber(Stage), ValueText(Row, Row.Values[Stage-1])));
		Node->SetIsEnabled(!bWaiting);
		BindRowAction(*Node,[this,Id,Stage] {
			if (Screen().IsBusy()) return;
			SelectedResearch = Id; SelectedResearchStage = Stage; bResearchFollowNext = false; ConfirmResearch = NAME_None; Refresh(); NotifyPresentationChanged();
			if (Screen().IsActivated() && ResearchFocusTarget) ResearchFocusTarget->SetFocus();
		});
		if (auto* Slot = Cast<UHorizontalBoxSlot>(StageRow->Slot)) Slot->SetPadding(UPDUITheme::Get()->ResearchStepPadding);
	};
	int32 TotalLevels = 0, TotalMaximum = 0;
	for (FName Id : Ids)
	{
		const auto* Row = Table->FindRow<FPDServiceResearchData>(Id, TEXT("Research UI"), false);
		const int32 CurrentLevel = State.GetResearchLevel(Id);
		if (CurrentLevel < 0 || CurrentLevel > Row->Values.Num()) continue;
		TotalLevels += CurrentLevel; TotalMaximum += Row->Values.Num();
		if (bSeparateStagePicker)
		{
			UPanelWidget* Parent = Cards;
			if (!Parent) Parent = Cast<UPanelWidget>(Find(*FString::Printf(TEXT("ResearchSocket%d"), Ids.IndexOfByKey(Id))));
			bool bCreated = false;
			auto* Track = Cast<UPDResearchStageButton>(UseRow(Parent, Screen().ResearchTrackClass, Id, &bCreated));
			if (!Track) continue;
			if (bCreated) Track->Rename(*MakeUniqueObjectName(Track->GetOuter(), Track->GetClass(), FName(*(TEXT("ResearchOrbit_") + Id.ToString()))).ToString());
			SetTrackIdentity(*Track, Id, *Row);
			if (auto* Progress = Cast<UCommonTextBlock>(Track->GetWidgetFromName(TEXT("TrackProgress")))) Progress->SetText(FText::Format(Text(TEXT("Research.UI.Count")), FText::AsNumber(CurrentLevel), FText::AsNumber(Row->Values.Num())));
			Track->SetStageState(CurrentLevel == Row->Values.Num(), Id == SelectedResearch, bUnlocked && !Screen().IsServiceLocked() && CurrentLevel < Row->Values.Num());
			Track->SetTrackProgress(CurrentLevel, Row->Values.Num());
			Track->SetIsEnabled(!bWaiting);
			Tooltip(*Track, Text(*Row->TitleKey.ToString()), FText::Format(Text(TEXT("Research.UI.Count")), FText::AsNumber(CurrentLevel), FText::AsNumber(Row->Values.Num())));
			BindRowAction(*Track, [this,Id] {
				if (Screen().IsBusy()) return;
				SelectedResearch = Id; SelectedResearchStage = 0; bResearchFollowNext = true; ConfirmResearch = NAME_None; Refresh(); NotifyPresentationChanged();
				if (Screen().IsActivated() && ResearchFocusTarget) ResearchFocusTarget->SetFocus();
			});
			if (Id == SelectedResearch && bResearchFollowNext) ResearchFocusTarget = Track;
			if (const int32* Previous = PresentedLevels.Find(Id); Previous && CurrentLevel > *Previous) PDUIAuthored::PlayMotion(*Track, TEXT("UpgradePulse"));
			PresentedLevels.Add(Id, CurrentLevel);
			continue;
		}
		auto* Track = UseRow(Tracks, Screen().ResearchTrackClass, Id);
		if (!Track) continue;
		auto* Stages = Cast<UVerticalBox>(Track->GetWidgetFromName(TEXT("TrackStages")));
		auto* Progress = Cast<UCommonTextBlock>(Track->GetWidgetFromName(TEXT("TrackProgress")));
		if (!Stages || !Progress) continue;
		if (UWidget* Selection = Track->GetWidgetFromName(TEXT("TrackSelection"))) Selection->SetVisibility(Id == SelectedResearch ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		SetTrackIdentity(*Track, Id, *Row);
		Progress->SetText(FText::Format(Text(TEXT("Research.UI.Count")),FText::AsNumber(CurrentLevel),FText::AsNumber(Row->Values.Num())));
		for (int32 Stage = 1; Stage <= Row->Values.Num(); ++Stage) AddStage(Id, *Row, CurrentLevel, Stage, *Stages);
		// Equal widths follow the authored track panel; per-track padding lives in its WBP.
		if (auto* Slot = Cast<UHorizontalBoxSlot>(Track->Slot)) Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	if (bSeparateStagePicker) for (int32 Stage = 1; Stage <= Selected->Values.Num(); ++Stage) AddStage(SelectedResearch, *Selected, Level, Stage, *StagePicker);
	Label(TEXT("ResearchTotalProgress"), FText::Format(NSLOCTEXT("PADO.NPC", "ResearchTotalProgress", "총 연구 단계  {0} / {1}"), FText::AsNumber(TotalLevels), FText::AsNumber(TotalMaximum)));
	Label(TEXT("ResearchTitle"),Text(*Selected->TitleKey.ToString()));
	Label(TEXT("ResearchStage"),FText::Format(Text(TEXT("Research.UI.Stage")),FText::AsNumber(Level),FText::AsNumber(SelectedResearchStage)));
	Label(TEXT("ResearchEffect"),FText::Format(Text(TEXT("Research.UI.Effect")),ValueText(*Selected,Level > 0 ? Selected->Values[Level-1] : 0.f),ValueText(*Selected,Selected->Values[SelectedResearchStage-1])));
	const FGameplayTag CostTag = FGameplayTag::RequestGameplayTag(Selected->CostItemId,false);
	const UPDItemDefinition* CostItem = Catalog ? Catalog->FindDefinition(CostTag) : nullptr;
	const int64 Owned = Inventory && CostTag.IsValid() ? static_cast<int64>(Inventory->CountByItemId(CostTag)) + Inventory->CountInStash(CostTag) : 0;
	const int32 Cost = Selected->Costs[SelectedResearchStage-1];
	if (Find(TEXT("ResearchBalanceCount")))
	{
		Label(TEXT("ResearchBalance"), CostItem ? CostItem->DisplayName : FText::GetEmpty());
		Label(TEXT("ResearchBalanceCount"), CostItem ? FText::AsNumber(Owned) : FText::GetEmpty());
	}
	else Label(TEXT("ResearchBalance"), CostItem ? FText::Format(NSLOCTEXT("PADO.NPC", "ResearchCoreBalance", "{0}  {1}"), CostItem->DisplayName, FText::AsNumber(Owned)) : FText::GetEmpty());
	if (auto* CoreIcon = Cast<UImage>(Find(TEXT("ResearchCoreIcon")))) CoreIcon->SetBrushFromTexture(CostItem ? CostItem->Icon : nullptr);
	const bool bCompleted = SelectedResearchStage <= Level;
	const bool bNext = SelectedResearchStage == Level + 1;
	const bool bAvailable = bUnlocked && !Screen().IsServiceLocked() && !bWaiting && CostItem && Owned >= Cost && bNext;
	Label(TEXT("ResearchCostHeading"), bCompleted ? FText::GetEmpty() : NSLOCTEXT("PADO.NPC", "ResearchCostHeading", "필요 코어"));
	if (auto* CostSlots = Cast<UPanelWidget>(Find(TEXT("ResearchCostSlots"))))
	{
		if (!bCompleted && CostItem)
		{
			const FText Count = FText::Format(NSLOCTEXT("PADO.NPC", "ServiceOwnedRequired", "{0} / {1}"), FText::AsNumber(Owned), FText::AsNumber(Cost));
			if (auto* Prototype = Cast<UUserWidget>(Find(TEXT("ResearchCostRowPrototype")))) AddMaterialRow(CostSlots, Prototype, CostItem, Count, Owned < Cost);
			else AddItemSlot(CostSlots, CostItem, Count);
		}
	}
	if (bCompleted) Label(TEXT("ResearchCompleted"),Text(Level == Selected->Values.Num() ? TEXT("Reject.MaxLevel") : TEXT("Research.UI.Completed")));
	else
	{
		Label(TEXT("ResearchCost"),FText::Format(Text(TEXT("Research.Cost")),CostItem ? CostItem->DisplayName : Text(TEXT("Research.UI.Material")),FText::AsNumber(Owned),FText::AsNumber(Cost)));
		if (Find(TEXT("ResearchCostSlots")) && CostItem) Label(TEXT("ResearchCost"), FText::GetEmpty());
		if (bUnlocked && !Screen().IsServiceLocked())
		{
			if (!bNext) Label(TEXT("ResearchReason"),Text(TEXT("Research.UI.Previous")));
			else if (!CostItem) Label(TEXT("ResearchReason"),Text(TEXT("Progress.Unavailable")));
			else if (Owned < Cost) Label(TEXT("ResearchShortage"),Text(TEXT("Reject.NotEnoughItems")));
		}
	}
	const bool bConfirm = ConfirmResearch == SelectedResearch;
	Label(TEXT("ResearchRefund"), bConfirm ? Text(TEXT("Research.UI.NoRefund")) : FText::GetEmpty());
	Purchase->SetButtonText(Text(bConfirm ? TEXT("Research.Confirm") : TEXT("Research.UI.Purchase")));
	Purchase->SetIsEnabled(bAvailable);
	if (bConfirm && bAvailable) ResearchFocusTarget = Purchase;
	if (BoundResearchPurchase.Get() != Purchase)
	{
		BoundResearchPurchase = Purchase;
		Purchase->OnClicked().AddWeakLambda(this,[this] {
			if (Screen().IsBusy() || Screen().IsServiceLocked()) return;
			const FName Id = SelectedResearch;
			const bool bConfirm = ConfirmResearch == Id;
			ConfirmResearch = bConfirm ? NAME_None : Id;
			if (bConfirm && GetServiceBinding()) { SelectedResearchStage = 0; bResearchFollowNext = true; GetServiceBinding()->RequestProgress(EPDServiceType::ResearchUpgrade,Id); }
			Refresh(); NotifyPresentationChanged(); if (Screen().IsActivated() && ResearchFocusTarget) ResearchFocusTarget->SetFocus();
		});
	}
	Cancel->SetVisibility(bConfirm ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	Cancel->SetButtonText(Text(TEXT("Research.Cancel"))); Cancel->SetIsEnabled(!bWaiting);
	if (BoundResearchCancel.Get() != Cancel)
	{
		BoundResearchCancel = Cancel;
		Cancel->OnClicked().AddWeakLambda(this,[this] { ConfirmResearch = NAME_None; Refresh(); NotifyPresentationChanged(); });
	}
}

void UPDNPCResearchPage::ResetSelection()
{
	SelectedResearch = NAME_None;
	SelectedResearchStage = 0;
	bResearchFollowNext = true;
	ResearchProgressRevision = -1;
	ResearchInventoryRevision = -1;
	ConfirmResearch = NAME_None;
	ResearchFocusTarget = nullptr;
	PresentedLevels.Empty();
}

void UPDNPCResearchPage::CaptureMenuBookmark(FPDNPCMenuBookmark& Bookmark) const
{
	Bookmark.OfferId = SelectedResearch;
	Bookmark.Quantity = bResearchFollowNext ? 0 : SelectedResearchStage;
	if (const auto* Scroll = PageView ? Cast<UScrollBox>(PageView->GetWidgetFromName(TEXT("ResearchTrackScroll"))) : nullptr)
		Bookmark.ScrollOffset = Scroll->GetScrollOffset();
}

void UPDNPCResearchPage::RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark)
{
	SelectedResearch = Bookmark.OfferId;
	SelectedResearchStage = FMath::Max(0, Bookmark.Quantity);
	bResearchFollowNext = SelectedResearchStage == 0;
	// Inventory return restores the inspector, never the pending purchase confirmation.
	ConfirmResearch = NAME_None;
	Refresh();
	if (auto* Scroll = PageView ? Cast<UScrollBox>(PageView->GetWidgetFromName(TEXT("ResearchTrackScroll"))) : nullptr)
		Scroll->SetScrollOffset(FMath::IsFinite(Bookmark.ScrollOffset) ? FMath::Max(0.f, Bookmark.ScrollOffset) : 0.f);
	NotifyPresentationChanged();
}
