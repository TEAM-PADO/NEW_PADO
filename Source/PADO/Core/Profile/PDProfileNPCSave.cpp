#include "Core/Profile/PDProfileSubsystem.h"

namespace PDProfileNPCSave
{
	constexpr int32 MaxReceiptsPerMessage = 128;
	constexpr int32 MaxLocalTracks = 256;

	/** 복원 세대는 바뀔 수 있지만 거래 요청의 소유 문맥과 결과 값은 변경할 수 없습니다. */
	bool IsSameResult(const FPDServiceCheckpointReceipt& A, const FPDServiceCheckpointReceipt& B)
	{
		return A.ResultId == B.ResultId && A.Context.SessionId == B.Context.SessionId
			&& A.Context.ProfileId == B.Context.ProfileId && A.Context.RequestContextId == B.Context.RequestContextId
			&& A.NpcRequestId == B.NpcRequestId && A.NpcRevision == B.NpcRevision;
	}
}

bool UPDProfileSubsystem::ValidateNPCReceipts(const FGuid& SessionId,
	const TArray<FPDServiceCheckpointReceipt>& Receipts, const int64 MaxNPCRevision) const
{
	if (!bHasProfile || !SessionId.IsValid() || Receipts.Num() > PDProfileNPCSave::MaxReceiptsPerMessage) { return false; }
	TSet<FGuid> Results;
	for (const FPDServiceCheckpointReceipt& Receipt : Receipts)
	{
		if (!Receipt.ResultId.IsValid() || Receipt.Context.SessionId != SessionId || Receipt.Context.ProfileId != Profile.ProfileId
			|| !Receipt.Context.RestoreGenerationId.IsValid() || !Receipt.Context.RequestContextId.IsValid()
			|| Receipt.NpcRequestId <= 0 || Receipt.NpcRevision < 0 || Receipt.NpcRevision > MaxNPCRevision
			|| Results.Contains(Receipt.ResultId)) { return false; }
		const FPDProfileNPCSaveTrack* Existing = NPCSaveTracks.FindByPredicate([&](const FPDProfileNPCSaveTrack& Entry)
		{
			return Entry.Latest.Receipt.ResultId == Receipt.ResultId;
		});
		if (Existing && !PDProfileNPCSave::IsSameResult(Existing->Latest.Receipt, Receipt)) { return false; }
		Results.Add(Receipt.ResultId);
	}
	return true;
}

bool UPDProfileSubsystem::SynchronizeNPCReceipts(const FGuid& SessionId, const TArray<FPDServiceCheckpointReceipt>& Receipts)
{
	if (BoundSessionId != SessionId || !ValidateNPCReceipts(SessionId, Receipts, MAX_int64)) { return false; }
	for (const FPDServiceCheckpointReceipt& Receipt : Receipts)
	{
		FPDProfileNPCSaveTrack* Track = NPCSaveTracks.FindByPredicate([&](const FPDProfileNPCSaveTrack& Entry)
		{
			return Entry.Latest.Receipt.ResultId == Receipt.ResultId;
		});
		if (!Track)
		{
			if (NPCSaveTracks.Num() == PDProfileNPCSave::MaxLocalTracks) { NPCSaveTracks.RemoveAt(0); }
			Track = &NPCSaveTracks.AddDefaulted_GetRef();
		}
		const bool bChanged = Track->Latest.Receipt.Context != Receipt.Context;
		Track->Latest.Receipt = Receipt;
		if (bChanged)
		{
			const FPDServiceSaveNotification Notice = Track->Latest;
			OnNPCFileSaveStateChanged.Broadcast(Notice);
		}
	}
	return true;
}

TArray<FPDServiceSaveNotification> UPDProfileSubsystem::GetNPCFileSaveStates() const
{
	TArray<FPDServiceSaveNotification> Result;
	for (const FPDProfileNPCSaveTrack& Track : NPCSaveTracks)
	{
		if (bHasProfile && Track.Latest.Receipt.Context.ProfileId == Profile.ProfileId) { Result.Add(Track.Latest); }
	}
	return Result;
}

void UPDProfileSubsystem::IncludeNPCReceipts(const FPDProfileCheckpoint& Checkpoint)
{
	SynchronizeNPCReceipts(Checkpoint.SessionId, Checkpoint.NPCReceipts);
	for (FPDProfileNPCSaveTrack& Track : NPCSaveTracks)
	{
		if (Track.IncludedProfileRevision == 0 && Checkpoint.NPCReceipts.ContainsByPredicate([&](const FPDServiceCheckpointReceipt& Receipt)
		{
			return PDProfileNPCSave::IsSameResult(Track.Latest.Receipt, Receipt);
		})) { Track.IncludedProfileRevision = Profile.ProfileRevision; }
	}
}

void UPDProfileSubsystem::NotifyNPCSaveQueued(const int64 RequestId, const FPDProfileData& Snapshot)
{
	TArray<FPDServiceSaveNotification> Changed;
	for (FPDProfileNPCSaveTrack& Track : NPCSaveTracks)
	{
		if (Track.Latest.Receipt.Context.ProfileId != Snapshot.ProfileId || Track.IncludedProfileRevision <= 0
			|| Track.IncludedProfileRevision > Snapshot.ProfileRevision || Track.Latest.Receipt.NpcRevision > Snapshot.NPCProgress.Revision
			|| Track.Latest.State == EPDServiceFileSaveState::Saved) { continue; }
		Track.Latest.SaveRequestId = RequestId;
		Track.Latest.State = EPDServiceFileSaveState::Pending;
		Track.Latest.Failure = EPDServiceFileSaveFailure::None;
		Track.Latest.Error.Reset();
		Changed.Add(Track.Latest);
	}
	/** 구독자가 재진입해도 배열 참조가 무효화되지 않도록 변경을 모두 반영한 다음 값 사본으로 통지합니다. */
	for (const FPDServiceSaveNotification& Notice : Changed) { OnNPCFileSaveStateChanged.Broadcast(Notice); }
}

void UPDProfileSubsystem::NotifyNPCSaveCompleted(const FPDProfileSaveResult& Result)
{
	TArray<FPDServiceSaveNotification> Changed;
	for (FPDProfileNPCSaveTrack& Track : NPCSaveTracks)
	{
		/** 새 시도가 예약됐으면 옛 성공·실패는 현재 표시를 끝내지 않습니다. */
		if (Track.Latest.State != EPDServiceFileSaveState::Pending || Track.Latest.SaveRequestId != Result.RequestId
			|| Track.IncludedProfileRevision > Result.ProfileRevision) { continue; }
		Track.Latest.State = Result.bSuccess ? EPDServiceFileSaveState::Saved : EPDServiceFileSaveState::Failed;
		Track.Latest.Failure = Result.bSuccess ? EPDServiceFileSaveFailure::None
			: Result.Code == EPDProfileResultCode::SaveFailed ? EPDServiceFileSaveFailure::WriteFailed : EPDServiceFileSaveFailure::Other;
		Track.Latest.Error = Result.Error.Left(512);
		Changed.Add(Track.Latest);
	}
	for (const FPDServiceSaveNotification& Notice : Changed) { OnNPCFileSaveStateChanged.Broadcast(Notice); }
}
