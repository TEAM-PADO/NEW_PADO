#include "UI/Map/PDMapQuestPage.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Core/Raid/PDCaveChargePoint.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/NPC/Service/PDServiceViewModel.h"

UPDMapScreenWidget& UPDMapQuestPage::Screen() const { return *CastChecked<UPDMapScreenWidget>(GetOuter()); }

void UPDMapQuestPage::Open()
{
	Close(); bOpen=true; RefreshSources(); RefreshQuests();
}

void UPDMapQuestPage::RefreshSources()
{
	if (!bOpen) return;
	const auto* Controller=Screen().GetOwningPlayer();
	auto* Service=Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	auto* Inventory=Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	bool bChanged=false;
	if (QuestService.Get()!=Service)
	{
		if (auto* Previous=QuestService.Get()) Previous->OnRuntimeChanged.Remove(RuntimeChangedHandle);
		RuntimeChangedHandle.Reset(); QuestService=Service; QuestRevision=INDEX_NONE; bChanged=true;
		if (Service) RuntimeChangedHandle=Service->OnRuntimeChanged.AddUObject(this,&ThisClass::RefreshQuests);
	}
	if (BagInventory.Get()!=Inventory)
	{
		if (auto* Previous=BagInventory.Get()) Previous->OnInventoryChanged.RemoveDynamic(this,&ThisClass::HandleInventoryChanged);
		BagInventory=Inventory; InventoryRevision=INDEX_NONE; bChanged=true;
		if (Inventory) Inventory->OnInventoryChanged.AddUniqueDynamic(this,&ThisClass::HandleInventoryChanged);
	}
	const auto Availability=Service?Service->GetServiceAvailability(NAME_None):EPDQuestBlockReason::UnknownQuest;
	const auto* Commands=Controller?Controller->FindComponentByClass<UPDInventoryCommandComponent>():nullptr;
	auto* Vendor=Commands?Commands->GetOpenedService():nullptr;
	if(ContextAvailability!=Availability || ObservedVendor.Get()!=Vendor)
	{
		ContextAvailability=Availability;ObservedVendor=Vendor;QuestRevision=INDEX_NONE;bChanged=true;
	}
	if (bChanged) RefreshQuests();
}

void UPDMapQuestPage::Close()
{
	if (auto* Service=QuestService.Get()) Service->OnRuntimeChanged.Remove(RuntimeChangedHandle);
	if (auto* Inventory=BagInventory.Get()) Inventory->OnInventoryChanged.RemoveDynamic(this,&ThisClass::HandleInventoryChanged);
	RuntimeChangedHandle.Reset(); QuestService.Reset(); BagInventory.Reset();
	QuestRevision=InventoryRevision=INDEX_NONE; bOpen=false;
}

void UPDMapQuestPage::HandleInventoryChanged() { RefreshQuests(); }
void UPDMapQuestPage::ResetScroll() { if (Screen().QuestScrollBox) Screen().QuestScrollBox->SetScrollOffset(0.f); }
void UPDMapQuestPage::Scroll(float WheelDelta)
{
	if (auto* ScrollBox=Screen().QuestScrollBox.Get())
		ScrollBox->SetScrollOffset(FMath::Max(0.f,ScrollBox->GetScrollOffset()-WheelDelta*Screen().QuestScrollStep));
}

TArray<FPDMapQuestEntry> UPDMapQuestPage::BuildQuestEntries(const FPDServiceRuntimeState& State,const UDataTable* Table,
	const UPDInventoryComponent* Inventory, const UPDServiceComponent* Service)
{
	TArray<FPDMapQuestEntry> Entries;
	if (!Table) return Entries;
	TArray<FName> Ids=State.AcceptedQuests; Ids.Sort(FNameLexicalLess()); FName Previous;
	for (const FName Id : Ids)
	{
		if (Id==Previous || State.CompletedQuests.Contains(Id)) continue;
		Previous=Id;
		const auto* Quest=Table->FindRow<FPDServiceQuestData>(Id,TEXT("Raid quest list"),false);
		if (!Quest) continue;
		auto& Entry=Entries.AddDefaulted_GetRef(); Entry.Id=Id;
		Entry.Title=UPDServiceViewModel::Text(*Quest->TitleKey.ToString());
		Entry.Evaluation=Service ? Service->EvaluateQuest(Id) : PDQuestEvaluation::Evaluate(Id,Quest,State,Inventory);
		int32 Installed = 0, InstallTotal = 0;
		bool bKnownInstallProgress = true;
		for (const auto& Progress : Entry.Evaluation.Goals)
			if (!Progress.bMaterial && !Progress.bMet && Quest->Objectives.IsValidIndex(Progress.DefinitionIndex))
				for (const FName Target : Quest->Objectives[Progress.DefinitionIndex].Targets) Entry.ActiveTargets.AddUnique(Target);
		for (const auto& Progress : Entry.Evaluation.Goals)
		{
			if (Id == APDCaveChargePoint::QuestId && !Progress.bMaterial
				&& Quest->Objectives.IsValidIndex(Progress.DefinitionIndex)
				&& Quest->Objectives[Progress.DefinitionIndex].Type == EPDQuestObjectiveType::Interact)
			{
				Installed += Progress.DisplayCount();
				InstallTotal += Progress.Required;
				bKnownInstallProgress &= Progress.bKnown;
				continue;
			}
			const FText Name=PDQuestPresentation::GoalLabel(Progress,*Quest,Inventory?Inventory->GetCatalog():nullptr,Service?Service->GetQuestTargets():nullptr);
			const FText Goal=Progress.bMaterial ? FText::Format(PDMapUI::Text(TEXT("Quest.GoalMaterial")),Name,FText::AsNumber(Progress.Required)) : Name;
			Entry.Objectives.Add(Goal);
			auto& Detail=Entry.Details.AddDefaulted_GetRef(); Detail.Description=Name; Detail.Required=Progress.Required;
			Detail.bHasBagCount=Progress.bKnown; Detail.BagCount=Progress.Current;
		}
		if (InstallTotal > 0)
		{
			const FText Label = NSLOCTEXT("PADO.CaveCharge", "MapInstallProgress", "TNT 설치");
			const FText Count = bKnownInstallProgress
				? FText::Format(PDMapUI::Text(TEXT("Quest.Count")), Installed, InstallTotal)
				: FText::Format(PDMapUI::Text(TEXT("Quest.UnknownCount")), InstallTotal);
			Entry.Objectives.Insert(FText::Format(NSLOCTEXT("PADO.CaveCharge", "MapInstallSummary", "{0} {1}"), Label, Count), 0);
			auto& Detail = Entry.Details.InsertDefaulted_GetRef(0);
			Detail.Description = Label;
			Detail.Required = InstallTotal;
			Detail.BagCount = Installed;
			Detail.bHasBagCount = bKnownInstallProgress;
		}
		if (Entry.Objectives.IsEmpty())
		{
			const FText Goal=Quest->AcceptLineKey.IsNone() ? PDMapUI::Text(TEXT("Quest.GoalUnavailable")) :
				FText::Format(PDMapUI::Text(TEXT("Quest.GoalDescription")),UPDServiceViewModel::Text(*Quest->AcceptLineKey.ToString()));
			Entry.Objectives.Add(Goal); Entry.Details.AddDefaulted_GetRef().Description=Goal;
		}
	}
	return Entries;
}

void UPDMapQuestPage::RefreshQuests()
{
	const auto* Service=QuestService.Get(); const auto* Inventory=BagInventory.Get();
	const auto* State=Service ? &Service->GetRuntimeState() : nullptr;
	const bool bReady=Inventory && Inventory->GetContainer().GetSlotCapacity()>0;
	const int32 Revision=Inventory ? Inventory->GetRevision() : INDEX_NONE;
	if (State && QuestRevision!=INDEX_NONE && QuestRevision==State->Revision && InventoryRevision==Revision && bInventoryReady==bReady) return;
	const auto* Table=Service ? Service->GetServiceQuests() : nullptr;
	bQuestsAvailable=Table!=nullptr;
	QuestEntries=State ? BuildQuestEntries(*State,Table,Inventory,Service) : TArray<FPDMapQuestEntry>();
	QuestRevision=Table && State ? State->Revision : INDEX_NONE;
	InventoryRevision=Revision; bInventoryReady=bReady;
	TSet<FName> Active; for (const auto& Entry : QuestEntries) Active.Add(Entry.Id);
	for (auto It=ExpandedQuests.CreateIterator();It;++It) if (!Active.Contains(*It)) It.RemoveCurrent();
	if (!bInitialExpansion && !QuestEntries.IsEmpty()) { ExpandedQuests.Add(QuestEntries[0].Id); bInitialExpansion=true; }
	RefreshQuestView();
}

void UPDMapQuestPage::ToggleExpansion(const FName Id)
{
	if (ExpandedQuests.Contains(Id)) ExpandedQuests.Remove(Id); else ExpandedQuests.Add(Id);
	ApplyExpansion();
}

void UPDMapQuestPage::ApplyExpansion()
{
	for (const auto& Pair : RenderedRows)
	{
		auto* Row=Pair.Value.Get(); if (!Row) continue;
		const bool bExpanded=ExpandedQuests.Contains(Pair.Key);
		if (auto* Goals=PDUIAuthored::FindDescendant(*Row,TEXT("QuestObjectives")))
			Goals->SetVisibility(bExpanded ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (auto* Header=Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*Row,TEXT("QuestToggle"))))
		{
			Header->SetIsSelectable(true); Header->SetIsSelected(bExpanded,false);
			if (auto* Mark=Cast<UCommonTextBlock>(Header->GetWidgetFromName(TEXT("Text_Expand")))) Mark->SetText(FText::AsCultureInvariant(bExpanded ? TEXT("−") : TEXT("+")));
		}
	}
}

void UPDMapQuestPage::RefreshQuestView()
{
	auto& Owner=Screen();
	if (!Owner.QuestList || !Owner.QuestEntryTemplate || !Owner.ObjectiveTemplate) return;
	const float Offset=Owner.QuestScrollBox ? Owner.QuestScrollBox->GetScrollOffset() : 0.f;
	Owner.QuestList->ClearChildren(); RenderedRows.Reset();
	if (Owner.Text_QuestEmpty)
	{
		Owner.Text_QuestEmpty->SetText(PDMapUI::Text(bQuestsAvailable ? TEXT("Quest.Empty") : TEXT("Quest.Unavailable")));
		Owner.Text_QuestEmpty->SetVisibility(QuestEntries.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (auto* Count=Cast<UCommonTextBlock>(Owner.GetWidgetFromName(TEXT("Text_QuestCount")))) Count->SetText(FText::AsNumber(QuestEntries.Num()));
	for (const auto& Entry : QuestEntries)
	{
		auto* Row=PDUIAuthored::Clone(Owner,Owner.QuestEntryTemplate.Get()); Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		Owner.QuestList->AddChildToVerticalBox(Row); PDUIAuthored::CopyVerticalSlot(*Owner.QuestEntryTemplate,*Row); RenderedRows.Add(Entry.Id,Row);
		if (auto* Title=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row,TEXT("QuestTitle")))) Title->SetText(Entry.Title);
		if (auto* Header=Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*Row,TEXT("QuestToggle"))))
		{
			Header->SetButtonText(Entry.Title);
			const auto Reason=PDQuestPresentation::SubmissionReason(Entry.Evaluation);
			Header->SetToolTipText(Reason.IsEmpty()?Entry.Title:FText::Format(NSLOCTEXT("PADO.Quest","TitleAndReason","{0}\n{1}"),Entry.Title,Reason));
			Header->OnClicked().AddWeakLambda(this,[this,Id=Entry.Id] { ToggleExpansion(Id); });
		}
		auto* Goals=Cast<UVerticalBox>(PDUIAuthored::FindDescendant(*Row,TEXT("QuestObjectives"))); if (!Goals) continue;
		for (int32 Index=0;Index<Entry.Details.Num();++Index)
		{
			const auto& Detail=Entry.Details[Index];
			if (!Owner.ObjectiveRowTemplate)
			{
				auto* Label=PDUIAuthored::Clone(Owner,Owner.ObjectiveTemplate.Get()); Label->SetText(Entry.Objectives[Index]);
				Goals->AddChildToVerticalBox(Label); PDUIAuthored::CopyVerticalSlot(*Owner.ObjectiveTemplate,*Label); continue;
			}
			auto* Goal=PDUIAuthored::Clone(Owner,Owner.ObjectiveRowTemplate.Get()); Goal->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			Goals->AddChildToVerticalBox(Goal); PDUIAuthored::CopyVerticalSlot(*Owner.ObjectiveRowTemplate,*Goal);
			if (auto* Label=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Goal,TEXT("ObjectiveText")))) Label->SetText(Detail.Description);
			if (auto* Count=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Goal,TEXT("ObjectiveCount"))))
			{
				Count->SetText(Detail.bHasBagCount ? FText::Format(PDMapUI::Text(TEXT("Quest.Count")),Detail.BagCount,Detail.Required) :
					Detail.Required>0 ? FText::Format(PDMapUI::Text(TEXT("Quest.UnknownCount")),Detail.Required) : FText::GetEmpty());
				Count->SetVisibility(Detail.Required>0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			}
			if (auto* Progress=Cast<UProgressBar>(PDUIAuthored::FindDescendant(*Goal,TEXT("ObjectiveProgress"))))
			{
				Progress->SetVisibility(Detail.bHasBagCount ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
				if (Detail.bHasBagCount) Progress->SetPercent(FMath::Clamp(float(Detail.BagCount)/Detail.Required,0.f,1.f));
			}
		}
	}
	ApplyExpansion();
	if (Owner.QuestScrollBox) Owner.QuestScrollBox->SetScrollOffset(Offset);
}
