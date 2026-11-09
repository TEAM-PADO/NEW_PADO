#include "UI/Map/PDMapQuestPage.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "GameFramework/PlayerController.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/NPC/Service/PDServiceViewModel.h"

UPDMapScreenWidget& UPDMapQuestPage::Screen() const
{
	return *CastChecked<UPDMapScreenWidget>(GetOuter());
}

void UPDMapQuestPage::Open()
{
	Close();
	const APlayerController* Controller = Screen().GetOwningPlayer();
	QuestService = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	if (UPDServiceComponent* Service = QuestService.Get())
	{
		RuntimeChangedHandle = Service->OnRuntimeChanged.AddUObject(this, &ThisClass::RefreshQuests);
	}
	RefreshQuests();
}

void UPDMapQuestPage::Close()
{
	if (UPDServiceComponent* Service = QuestService.Get()) Service->OnRuntimeChanged.Remove(RuntimeChangedHandle);
	RuntimeChangedHandle.Reset();
	QuestService.Reset();
	QuestRevision = INDEX_NONE;
}

void UPDMapQuestPage::ResetScroll()
{
	if (Screen().QuestScrollBox) Screen().QuestScrollBox->SetScrollOffset(0.f);
}

void UPDMapQuestPage::Scroll(float WheelDelta)
{
	if (UScrollBox* ScrollBox = Screen().QuestScrollBox)
	{
		ScrollBox->SetScrollOffset(FMath::Max(0.f, ScrollBox->GetScrollOffset() - WheelDelta * Screen().QuestScrollStep));
	}
}

TArray<FPDMapQuestEntry> UPDMapQuestPage::BuildQuestEntries(const FPDServiceRuntimeState& State, const UDataTable* Table)
{
	TArray<FPDMapQuestEntry> Entries;
	if (!Table) return Entries;
	TArray<FName> Ids = State.AcceptedQuests;
	Ids.Sort(FNameLexicalLess());
	FName Previous;
	for (const FName Id : Ids)
	{
		if (Id == Previous || State.CompletedQuests.Contains(Id)) continue;
		Previous = Id;
		if (const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Raid quest list"), false))
		{
			FPDMapQuestEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Title = UPDServiceViewModel::Text(*Quest->TitleKey.ToString());
			for (const FPDServiceQuestItem& Item : Quest->Materials)
			{
				const FText ItemName = UPDServiceViewModel::Text(*(TEXT("Item.") + Item.ItemId.ToString()));
				Entry.Objectives.Add(FText::Format(PDMapUI::Text(TEXT("Quest.GoalMaterial")), ItemName, FText::AsNumber(Item.Count)));
			}
			if (Entry.Objectives.IsEmpty())
			{
				Entry.Objectives.Add(Quest->AcceptLineKey.IsNone() ? PDMapUI::Text(TEXT("Quest.GoalUnavailable")) :
					FText::Format(PDMapUI::Text(TEXT("Quest.GoalDescription")), UPDServiceViewModel::Text(*Quest->AcceptLineKey.ToString())));
			}
		}
	}
	return Entries;
}

void UPDMapQuestPage::RefreshQuests()
{
	const UPDServiceComponent* Service = QuestService.Get();
	const FPDServiceRuntimeState* State = Service ? &Service->GetRuntimeState() : nullptr;
	if (State && QuestRevision != INDEX_NONE && QuestRevision == State->Revision) return;

	const UDataTable* Table = Service ? Service->GetServiceQuests() : nullptr;
	bQuestsAvailable = Table != nullptr;
	QuestEntries = State ? BuildQuestEntries(*State, Table) : TArray<FPDMapQuestEntry>();
	QuestRevision = Table ? State->Revision : INDEX_NONE;
	RefreshQuestView();
}

void UPDMapQuestPage::RefreshQuestView()
{
	UPDMapScreenWidget& Owner = Screen();
	if (!Owner.QuestList || !Owner.QuestEntryTemplate || !Owner.ObjectiveTemplate) return;
	Owner.QuestList->ClearChildren();
	if (Owner.Text_QuestEmpty)
	{
		Owner.Text_QuestEmpty->SetText(PDMapUI::Text(bQuestsAvailable ? TEXT("Quest.Empty") : TEXT("Quest.Unavailable")));
		Owner.Text_QuestEmpty->SetVisibility(QuestEntries.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	for (const FPDMapQuestEntry& Entry : QuestEntries)
	{
		auto* Row = PDUIAuthored::Clone(Owner, Owner.QuestEntryTemplate.Get());
		Owner.QuestList->AddChildToVerticalBox(Row);
		PDUIAuthored::CopyVerticalSlot(*Owner.QuestEntryTemplate, *Row);
		if (auto* Title = Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row, TEXT("QuestTitle")))) Title->SetText(Entry.Title);
		auto* Goals = Cast<UVerticalBox>(PDUIAuthored::FindDescendant(*Row, TEXT("QuestObjectives")));
		if (!Goals) continue;
		for (const FText& Goal : Entry.Objectives)
		{
			auto* Text = PDUIAuthored::Clone(Owner, Owner.ObjectiveTemplate.Get());
			Text->SetText(Goal);
			Goals->AddChildToVerticalBox(Text);
			PDUIAuthored::CopyVerticalSlot(*Owner.ObjectiveTemplate, *Text);
		}
	}
}
