#include "UI/NPC/Widget/PDNPCTradeWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Widget/PDResearchStageButton.h"

namespace PDResearchPage
{
	// Display order only. Effect values, costs and maximum levels come from the existing table.
	const FName Order[] = { TEXT("Research_MaxHealth"), TEXT("Research_HealAmount"), TEXT("Research_HealTime"),
		TEXT("Research_GunDamage"), TEXT("Research_ReloadTime"), TEXT("Research_InventorySlots"),
		TEXT("Research_CarryWeight"), TEXT("Research_RunNoise") };

	FText Text(const TCHAR* Key) { return UPDServiceViewModel::Text(Key); }
	bool IsValidRow(const FPDServiceResearchData* Row)
	{
		return Row && !Row->Values.IsEmpty() && Row->Values.Num() == Row->Costs.Num();
	}
	FText ValueText(const FPDServiceResearchData& Row, float Value)
	{
		const FText ValueLabel = Row.bPercent ? FText::AsPercent(Value) : FText::Format(Text(TEXT("Research.ValueUnit")),
			FText::AsNumber(Value), Text(*Row.UnitKey.ToString()));
		return Value > 0 ? FText::Format(Text(TEXT("Research.UI.Positive")), ValueLabel) : ValueLabel;
	}
}

void UPDNPCTradeWidget::BuildResearchPage()
{
	using namespace PDResearchPage;
	PendingPage->ClearChildren();
	ResearchFocusTarget = nullptr;
	UPDServiceComponent* Service = ServiceBinding ? ServiceBinding->GetService() : nullptr;
	UPDInventoryComponent* Inventory = ServiceBinding ? ServiceBinding->GetInventory() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	const UDataTable* Table = Service ? Service->GetServiceResearch() : nullptr;
	if (!Table) { AddText(PendingPage, Text(TEXT("Progress.Unavailable"))); return; }
	const auto* Theme = UPDUITheme::Resolve(this);
	const FPDServiceRuntimeState& State = Service->GetRuntimeState();
	const int64 InventoryRevision = Inventory ? Inventory->GetRevision() : -1;
	if (ResearchProgressRevision != State.Revision || ResearchInventoryRevision != InventoryRevision)
	{
		ConfirmResearch = NAME_None;
		ResearchProgressRevision = State.Revision;
		ResearchInventoryRevision = InventoryRevision;
	}
	const bool bUnlocked = State.UnlockedServices.Contains(FName(TEXT("Research")));
	const bool bWaiting = IsBusy() || (ServiceViewModel && ServiceViewModel->bCanRetry);
	if (!bUnlocked) AddText(PendingPage, Text(TEXT("Research.Locked")), true);
	else if (bServiceLocked) AddText(PendingPage, Text(TEXT("Reject.ReadyLocked")), true);

	TArray<FName> Ids;
	for (FName Id : Order) if (IsValidRow(Table->FindRow<FPDServiceResearchData>(Id, TEXT("Research UI"), false))) Ids.Add(Id);
	// Keep future data-driven entries visible, without changing known item order.
	TArray<FName> Remaining = Table->GetRowNames();
	Remaining.Sort(FNameLexicalLess());
	for (FName Id : Remaining) if (!Ids.Contains(Id) && IsValidRow(Table->FindRow<FPDServiceResearchData>(Id, TEXT("Research UI"), false))) Ids.Add(Id);
	if (Ids.IsEmpty()) { AddText(PendingPage, Text(TEXT("Progress.Unavailable"))); return; }
	if (!Ids.Contains(SelectedResearch)) { SelectedResearch = Ids[0]; SelectedResearchStage = 0; bResearchFollowNext = true; }
	const auto* Selected = Table->FindRow<FPDServiceResearchData>(SelectedResearch, TEXT("Research UI"), false);
	const int32 Level = State.GetResearchLevel(SelectedResearch);
	if (Level < 0 || Level > Selected->Values.Num()) { AddText(PendingPage, Text(TEXT("Progress.Unavailable"))); return; }
	if (bResearchFollowNext || SelectedResearchStage <= 0 || SelectedResearchStage > Selected->Values.Num())
		SelectedResearchStage = FMath::Min(Level + 1, Selected->Values.Num());

	const auto Label = [this](UVerticalBox* Parent, FText Value, int32 Size, bool bMuted = false, bool bCenter = false)
	{
		UCommonTextBlock* Block = AddText(Parent, Value, bMuted);
		auto Font = Block->GetFont(); Font.Size = Size; Block->SetFont(Font);
		if (bCenter) Block->SetJustification(ETextJustify::Center);
		return Block;
	};
	const auto Space = [this](UVerticalBox* Parent, float Height)
	{
		auto* Box = WidgetTree->ConstructWidget<USizeBox>(); Box->SetHeightOverride(Height); Parent->AddChild(Box);
	};
	auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ResearchColumns"));
	PendingPage->AddChildToVerticalBox(Columns);
	auto* Tracks = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ResearchTracks"));
	FSlateChildSize TrackWeight(ESlateSizeRule::Fill); TrackWeight.Value = 3.f;
	Columns->AddChildToHorizontalBox(Tracks)->SetSize(TrackWeight);
	for (FName Id : Ids)
	{
		const auto* Row = Table->FindRow<FPDServiceResearchData>(Id, TEXT("Research UI"), false);
		const int32 CurrentLevel = State.GetResearchLevel(Id);
		if (CurrentLevel < 0 || CurrentLevel > Row->Values.Num()) continue;
		auto* Background = WidgetTree->ConstructWidget<UBorder>();
		Background->SetBrushColor(Id == SelectedResearch ? Theme->Surface : FLinearColor::Transparent);
		Background->SetPadding(FMargin(6, 20));
		auto* TrackSlot = Tracks->AddChildToHorizontalBox(Background);
		TrackSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		auto* Track = WidgetTree->ConstructWidget<UVerticalBox>(); Background->AddChild(Track);
		auto* Icon = WidgetTree->ConstructWidget<UPDResearchIcon>();
		for (int32 I = 0; I < UE_ARRAY_COUNT(Order); ++I) if (Order[I] == Id) Icon->Kind = I;
		auto* IconSize = WidgetTree->ConstructWidget<USizeBox>(); IconSize->SetWidthOverride(32); IconSize->SetHeightOverride(32); IconSize->AddChild(Icon);
		Track->AddChildToVerticalBox(IconSize)->SetHorizontalAlignment(HAlign_Center);
		Space(Track, 16);
		const FString ShortKey = TEXT("Research.UI.") + Id.ToString();
		auto* NameBox = WidgetTree->ConstructWidget<USizeBox>(); NameBox->SetHeightOverride(48);
		Track->AddChild(NameBox);
		auto* Name = MakeText(Text(*ShortKey), false, false);
		auto Font = Name->GetFont(); Font.Size = 15; Name->SetFont(Font); Name->SetJustification(ETextJustify::Center); NameBox->AddChild(Name);
		Label(Track, FText::Format(Text(TEXT("Research.UI.Count")), FText::AsNumber(CurrentLevel), FText::AsNumber(Row->Values.Num())), 16, true, true);
		Space(Track, 20);
		for (int32 Stage = 1; Stage <= Row->Values.Num(); ++Stage)
		{
			if (Stage > 1)
			{
				auto* LineSize = WidgetTree->ConstructWidget<USizeBox>(); LineSize->SetWidthOverride(1); LineSize->SetHeightOverride(32);
				auto* Line = WidgetTree->ConstructWidget<UBorder>(); Line->SetBrushColor(Theme->Line); LineSize->AddChild(Line);
				Track->AddChildToVerticalBox(LineSize)->SetHorizontalAlignment(HAlign_Center);
			}
			auto* Node = CreateWidget<UPDResearchStageButton>(this, UPDResearchStageButton::StaticClass());
			Node->Rename(*MakeUniqueObjectName(Node->GetOuter(), Node->GetClass(), FName(*FString::Printf(TEXT("ResearchNode_%s_Stage%d_Node"), *Id.ToString(), Stage))).ToString());
			Node->SetStageState(Stage <= CurrentLevel, Id == SelectedResearch && Stage == SelectedResearchStage, Stage == CurrentLevel + 1);
			if (Id == SelectedResearch && Stage == SelectedResearchStage) ResearchFocusTarget = Node;
			Node->SetToolTipText(FText::Format(Text(TEXT("Research.UI.Node")), Text(*Row->TitleKey.ToString()), FText::AsNumber(Stage), ValueText(*Row, Row->Values[Stage - 1])));
			Node->SetIsEnabled(!bWaiting);
			Node->OnClicked().AddWeakLambda(this, [this, Id, Stage]
			{
				if (IsBusy()) return;
				SelectedResearch = Id; SelectedResearchStage = Stage; bResearchFollowNext = false; ConfirmResearch = NAME_None; Render();
				if (IsActivated() && ResearchFocusTarget) ResearchFocusTarget->SetFocus();
			});
			Track->AddChildToVerticalBox(Node)->SetHorizontalAlignment(HAlign_Center);
		}
	}

	auto* Separator = WidgetTree->ConstructWidget<UBorder>(); Separator->SetBrushColor(Theme->Line);
	auto* SeparatorSize = WidgetTree->ConstructWidget<USizeBox>(); SeparatorSize->SetWidthOverride(1); SeparatorSize->AddChild(Separator);
	Columns->AddChildToHorizontalBox(SeparatorSize)->SetPadding(FMargin(18, 0));
	auto* Detail = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ResearchDetail"));
	Columns->AddChildToHorizontalBox(Detail)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Space(Detail, 32);
	Label(Detail, Text(*Selected->TitleKey.ToString()), 26);
	Label(Detail, FText::Format(Text(TEXT("Research.UI.Stage")), FText::AsNumber(Level), FText::AsNumber(SelectedResearchStage)), 18, true);
	Space(Detail, 52);
	const FText Current = ValueText(*Selected, Level > 0 ? Selected->Values[Level - 1] : 0.f);
	Label(Detail, FText::Format(Text(TEXT("Research.UI.Effect")), Current, ValueText(*Selected, Selected->Values[SelectedResearchStage - 1])), 24);
	Space(Detail, 64);
	const FGameplayTag CostTag = FGameplayTag::RequestGameplayTag(Selected->CostItemId, false);
	const UPDItemDefinition* CostItem = Catalog ? Catalog->FindDefinition(CostTag) : nullptr;
	const int64 Owned = Inventory && CostTag.IsValid() ? static_cast<int64>(Inventory->CountByItemId(CostTag)) + Inventory->CountInStash(CostTag) : 0;
	const int32 Cost = Selected->Costs[SelectedResearchStage - 1];
	const bool bCompleted = SelectedResearchStage <= Level;
	const bool bNext = SelectedResearchStage == Level + 1;
	const bool bAvailable = bUnlocked && !bServiceLocked && !bWaiting && CostItem && Owned >= Cost && bNext;
	if (bCompleted) Label(Detail, Text(Level == Selected->Values.Num() ? TEXT("Reject.MaxLevel") : TEXT("Research.UI.Completed")), 18, true);
	else
	{
		Label(Detail, FText::Format(Text(TEXT("Research.Cost")), CostItem ? CostItem->DisplayName : Text(TEXT("Research.UI.Material")), FText::AsNumber(Owned), FText::AsNumber(Cost)), 18);
		if (!bNext) Label(Detail, Text(TEXT("Research.UI.Previous")), 16, true);
		else if (!CostItem) Label(Detail, Text(TEXT("Progress.Unavailable")), 16, true);
		else if (Owned < Cost) Label(Detail, Text(TEXT("Reject.NotEnoughItems")), 16, true);
	}
	Space(Detail, 52);
	auto* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(); Detail->AddChild(Actions);
	const bool bConfirm = ConfirmResearch == SelectedResearch;
	const FName Id = SelectedResearch;
	auto* Purchase = AddButton(Actions, TEXT("Tab.Upgrade"), [this, Id, bConfirm]
	{
		if (IsBusy() || bServiceLocked || SelectedResearch != Id || (ConfirmResearch == Id) != bConfirm) return;
		ConfirmResearch = bConfirm ? NAME_None : Id;
		if (bConfirm && ServiceBinding)
		{
			SelectedResearchStage = 0;
			bResearchFollowNext = true;
			ServiceBinding->RequestProgress(EPDServiceType::ResearchUpgrade, Id);
		}
		Render();
		if (IsActivated() && ResearchFocusTarget) ResearchFocusTarget->SetFocus();
	});
	if (Purchase)
	{
		Purchase->Rename(*MakeUniqueObjectName(Purchase->GetOuter(), Purchase->GetClass(), TEXT("ResearchPurchase")).ToString());
		Purchase->SetButtonText(Text(bConfirm ? TEXT("Research.Confirm") : TEXT("Research.UI.Purchase")));
		Purchase->SetIsEnabled(bAvailable);
		if (bConfirm && bAvailable) ResearchFocusTarget = Purchase;
		if (Theme->AccentButtonStyle) Purchase->SetStyle(Theme->AccentButtonStyle);
		auto* PurchaseSlot = Cast<UHorizontalBoxSlot>(Purchase->Slot); PurchaseSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); PurchaseSlot->SetPadding(FMargin());
	}
	Space(Detail, 12);
	Label(Detail, Text(TEXT("Research.UI.NoRefund")), 15, true);
	if (bConfirm)
	{
		auto* CancelRow = WidgetTree->ConstructWidget<UHorizontalBox>(); Detail->AddChild(CancelRow);
		auto* Cancel = AddButton(CancelRow, TEXT("Button.Reset"), [this] { ConfirmResearch = NAME_None; Render(); });
		if (Cancel) { Cancel->SetButtonText(Text(TEXT("Research.Cancel"))); Cancel->SetIsEnabled(!bWaiting); }
	}
}
