#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

bool UPDStationViewModel::ApplySelectionSnapshot(UWorld* SourceWorld, const FPDStationSelectionSnapshot& Snapshot)
{
	if (!SourceWorld || !StationState.IsValid() || SourceWorld != StationState->GetWorld()
		|| !bInStation || Snapshot.Revision <= SelectionRevision) return false;
	TSet<FName> CharacterIds;
	for (const auto& Option : Snapshot.Characters)
	{
		if (Option.Id.IsNone() || CharacterIds.Contains(Option.Id)) return false;
		CharacterIds.Add(Option.Id);
	}
	TSet<const APlayerState*> Players;
	for (const auto& Member : Snapshot.Members)
	{
		if (!IsValid(Member.PlayerState) || Member.PlayerState->GetWorld() != SourceWorld
			|| Players.Contains(Member.PlayerState) || (!Member.CharacterId.IsNone() && !CharacterIds.Contains(Member.CharacterId))) return false;
		Players.Add(Member.PlayerState);
	}
	Selection = Snapshot;
	SelectionRevision = Snapshot.Revision;
	OnStationViewChanged.Broadcast();
	return true;
}

FName UPDStationViewModel::GetCharacterId(const APlayerState* Player) const
{
	const auto* Found = Selection.Members.FindByPredicate([Player](const auto& Member){return Player && Member.PlayerState == Player;});
	return Found ? Found->CharacterId : NAME_None;
}

bool UPDStationViewModel::CanSelectCharacter() const
{
	return CanToggleReady() && !bLocalReady && Selection.bCanSelectCharacter
		&& (OnSelectionRequested.IsBound() || OnNativeSelectionRequested.IsBound());
}

bool UPDStationViewModel::CanSelectRegion() const
{
	return CanToggleReady() && bLocalHost && !IsExitVoteActive() && BoundController.IsValid();
}

bool UPDStationViewModel::RequestSelection(EPDStationSelectionKind Kind, FName OptionId)
{
	if (Kind == EPDStationSelectionKind::Region) return RequestRegion(OptionId);
	if (Kind != EPDStationSelectionKind::Character) return false;
	if (OptionId.IsNone()) return false;
	if (Kind == EPDStationSelectionKind::Character)
	{
		if (!CanSelectCharacter() || !Selection.Characters.ContainsByPredicate([OptionId](const auto& Option){return Option.Id == OptionId;})) return false;
	}
	FPDStationSelectionRequest Request;
	Request.RequestId = FGuid::NewGuid(); Request.Kind = Kind; Request.OptionId = OptionId;
	PendingSelectionId = Request.RequestId;
	NoticeText = FText::GetEmpty();
	if (StationState.IsValid()) StationState->GetWorld()->GetTimerManager().SetTimer(SelectionTimeout, this, &ThisClass::HandleSelectionTimeout, 15.f, false);
	OnStationViewChanged.Broadcast();
	// 선택은 여기서 바꾸지 않는다. 성공 응답과 별개로 확정 스냅샷만 표시한다.
	OnSelectionRequested.Broadcast(Request);
	OnNativeSelectionRequested.Broadcast(Request);
	return true;
}

bool UPDStationViewModel::CompleteSelectionRequest(FGuid RequestId, bool bSuccess, FText Reason)
{
	if (!PendingSelectionId.IsValid() || RequestId != PendingSelectionId) return false;
	if (StationState.IsValid()) StationState->GetWorld()->GetTimerManager().ClearTimer(SelectionTimeout);
	PendingSelectionId.Invalidate();
	PendingRegionId = NAME_None;
	NoticeText = bSuccess ? FText::GetEmpty() : (Reason.IsEmpty() ? Text(TEXT("Station.Selection.Failed")) : Reason);
	OnStationViewChanged.Broadcast();
	return true;
}

void UPDStationViewModel::HandleSelectionTimeout()
{
	CompleteSelectionRequest(PendingSelectionId, false, Text(TEXT("Station.Selection.Timeout")));
}

void UPDStationViewModel::ResetSelection()
{
	if (StationState.IsValid()) StationState->GetWorld()->GetTimerManager().ClearTimer(SelectionTimeout);
	PendingSelectionId.Invalidate(); SelectionRevision = -1;
	PendingRegionId = NAME_None; SelectedRegionId = NAME_None;
	Regions.Reset(); LastRegions.Reset(); ++RegionRevision;
	Selection = FPDStationSelectionSnapshot();
}
