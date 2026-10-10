#include "UI/NPC/Quest/PDQuestViewModel.h"

FText UPDQuestViewModel::Text(const TCHAR* Key)
{
	return FText::FromStringTable(TEXT("/Game/PADO/UI/Localization/ST_NPCQuest.ST_NPCQuest"), Key,
		EStringTableLoadingPolicy::FindOrFullyLoad);
}

bool UPDQuestViewModel::IsValidSnapshot(const FPDQuestSnapshot& Value)
{
	return !Value.Definition.QuestId.IsNone() && !Value.Definition.RequiredItemId.IsNone() &&
		!Value.Definition.RewardItemId.IsNone() && Value.Definition.RequiredQuantity > 0 &&
		Value.Definition.RewardQuantity > 0 && Value.Revision >= 0 && Value.InventoryMaterials >= 0 &&
		Value.WarehouseMaterials >= 0 && Value.WarehouseReward >= 0 && (!Value.bCompleted || Value.bAccepted);
}

void UPDQuestViewModel::Notify()
{
	UE_MVVM_SET_PROPERTY_VALUE(PresentationRevision, PresentationRevision == MAX_int32 ? 0 : PresentationRevision + 1);
}

bool UPDQuestViewModel::SetSnapshot(const FPDQuestSnapshot& Value)
{
	if (bBusy || !IsValidSnapshot(Value)) return false;
	if (bKnown && Snapshot.Definition.QuestId == Value.Definition.QuestId && Value.Revision < Snapshot.Revision) return false;
	Snapshot = Value;
	bKnown = true;
	StatusText = FText::GetEmpty();
	Notify();
	return true;
}

bool UPDQuestViewModel::CanRequest() const
{
	if (!bKnown || bBusy || Snapshot.bCompleted || (!OnNativeRequest.IsBound() && !OnRequest.IsBound())) return false;
	return !Snapshot.bAccepted || static_cast<int64>(Snapshot.InventoryMaterials) + Snapshot.WarehouseMaterials >= Snapshot.Definition.RequiredQuantity;
}

bool UPDQuestViewModel::RequestAction()
{
	if (!CanRequest()) return false;
	FPDQuestRequest Request;
	Request.RequestId = FGuid::NewGuid();
	Request.QuestId = Snapshot.Definition.QuestId;
	Request.Revision = Snapshot.Revision;
	Request.Operation = Snapshot.bAccepted ? EPDQuestOperation::Submit : EPDQuestOperation::Accept;
	PendingId = Request.RequestId;
	bBusy = true;
	StatusText = Text(TEXT("Status.Processing"));
	Timeout = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		Timeout.Reset();
		PendingId.Invalidate();
		bBusy = false;
		bKnown = false;
		StatusText = Text(TEXT("Status.Timeout"));
		Notify();
		return false;
	}), 20.f);
	Notify();
	if (PendingId != Request.RequestId) return false;
	if (OnNativeRequest.IsBound()) OnNativeRequest.Broadcast(Request);
	else OnRequest.Broadcast(Request);
	return true;
}

bool UPDQuestViewModel::CompleteRequest(FGuid Id, bool bSuccess, FText Message, const FPDQuestSnapshot& Value)
{
	if (!bBusy || !Id.IsValid() || Id != PendingId) return false;
	const bool bValid = !bSuccess || (IsValidSnapshot(Value) && Value.Definition.QuestId == Snapshot.Definition.QuestId && Value.Revision > Snapshot.Revision);
	StopTimeout();
	PendingId.Invalidate();
	bBusy = false;
	if (!bValid)
	{
		bKnown = false;
		StatusText = Text(TEXT("Status.Invalid"));
	}
	else
	{
		if (bSuccess) Snapshot = Value;
		StatusText = Message.IsEmpty() ? Text(bSuccess ? TEXT("Status.Updated") : TEXT("Status.Failed")) : Message;
	}
	Notify();
	return bValid;
}

void UPDQuestViewModel::StopTimeout()
{
	if (Timeout.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Timeout);
	Timeout.Reset();
}

void UPDQuestViewModel::ClearContext()
{
	StopTimeout();
	PendingId.Invalidate();
	bBusy = false;
	bKnown = false;
	Snapshot = FPDQuestSnapshot();
	StatusText = FText::GetEmpty();
	Notify();
}

void UPDQuestViewModel::OnPlayerControllerChanged(APlayerController*) { ClearContext(); }
void UPDQuestViewModel::OnViewModelDeinitialized()
{
	ClearContext();
	OnRequest.Clear();
	OnNativeRequest.Clear();
}
