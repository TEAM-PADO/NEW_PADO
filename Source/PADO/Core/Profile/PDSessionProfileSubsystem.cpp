#include "Core/Profile/PDSessionProfileSubsystem.h"

#include "Inventory/PDInventoryComponent.h"
#include "GameFramework/Actor.h"

namespace PDSessionProfiles
{
	/** 서버 전용 API가 소유 클라이언트의 복제 사본을 상태 원본으로 사용하지 않도록 검사합니다. */
	bool IsServerInventory(const UPDInventoryComponent* Inventory)
	{
		const AActor* Owner = Inventory ? Inventory->GetOwner() : nullptr;
		return Owner && Owner->HasAuthority() && Owner->GetNetMode() != NM_Client;
	}
}

bool UPDSessionProfileSubsystem::IsWithinTransportLimits(const FPDPersonalItemSnapshot& Snapshot)
{
	/** 프로토타입 창고 200칸을 포함하는 전송 상한이며 실제 슬롯 규칙은 기존 검증 API가 담당합니다. */
	constexpr int32 MaxEntries = 512;
	return int64(Snapshot.Inventory.Num()) + Snapshot.Equipment.Num() + Snapshot.Stash.Num() + Snapshot.Quickslots.Num() <= MaxEntries;
}

void UPDSessionProfileSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ResetSession();
}

void UPDSessionProfileSubsystem::ResetSession()
{
	Profiles.Reset();
	SessionId = FGuid::NewGuid();
}

bool UPDSessionProfileSubsystem::RegisterProfile(const FString& ParticipantId, const FPDProfileData& Submitted, UPDInventoryComponent* Inventory, FString& OutError)
{
	OutError.Reset();
	if (ParticipantId.IsEmpty() || !Submitted.ProfileId.IsValid() || Submitted.ProfileRevision <= 0 || Submitted.ActiveRaidId.IsValid()
		|| !PDSessionProfiles::IsServerInventory(Inventory) || !IsWithinTransportLimits(Submitted.Items))
	{
		OutError = TEXT("참가자, 프로필 식별자와 서버 인벤토리가 필요합니다.");
		return false;
	}
	if (!FPDProfileData::ValidatePersistentProgress(Submitted.NPCProgress, Submitted.LastSelectedAbility, OutError))
	{
		return false;
	}
	if (const FPDSessionPlayerProfile* Existing = Profiles.Find(ParticipantId))
	{
		if (Existing->ProfileId != Submitted.ProfileId)
		{
			OutError = TEXT("세션 중 개인 프로필을 교체할 수 없습니다.");
			return false;
		}
		return true;
	}
	if (Submitted.bHasItemSnapshot && !Inventory->ServerApplySnapshot(Submitted.Items, OutError))
	{
		return false;
	}
	FPDSessionPlayerProfile NewProfile;
	NewProfile.ProfileId = Submitted.ProfileId;
	NewProfile.LastSavedClientRevision = Submitted.ProfileRevision;
	NewProfile.ResolvedRaidId = Submitted.ResolvedRaidId;
	NewProfile.RuntimeNPCProgress = Submitted.NPCProgress;
	NewProfile.LastSelectedAbility = Submitted.LastSelectedAbility;
	/** 신규 프로필은 시작 인벤토리를 유지하고, 서버가 현재 값을 읽어 세션 사본을 만듭니다. */
	NewProfile.RuntimeItems = Inventory->MakeSnapshot();
	if (!Inventory->ValidateSnapshot(NewProfile.RuntimeItems, OutError))
	{
		return false;
	}
	Profiles.Add(ParticipantId, MoveTemp(NewProfile));
	return true;
}

bool UPDSessionProfileSubsystem::CaptureRuntime(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FString& OutError)
{
	return CaptureRuntimeInternal(ParticipantId, Inventory, OutError, false);
}

bool UPDSessionProfileSubsystem::CaptureRuntimeForRaidReturn(const FString& ParticipantId,
	const UPDInventoryComponent* Inventory, FString& OutError)
{
	return CaptureRuntimeInternal(ParticipantId, Inventory, OutError, true);
}

bool UPDSessionProfileSubsystem::CaptureRuntimeInternal(const FString& ParticipantId,
	const UPDInventoryComponent* Inventory, FString& OutError, const bool bAllowUnfinished)
{
	OutError.Reset();
	FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !PDSessionProfiles::IsServerInventory(Inventory) || (!bAllowUnfinished && Profile->HasUnfinishedCheckpoint()))
	{
		OutError = TEXT("프로필 초기화와 저장 결과 확인을 완료해야 합니다.");
		return false;
	}
	const FPDPersonalItemSnapshot Snapshot = Inventory->MakeSnapshot();
	if (!IsWithinTransportLimits(Snapshot))
	{
		OutError = TEXT("현재 아이템 상태가 프로토타입 전송 한도를 초과했습니다.");
		return false;
	}
	if (!Inventory->ValidateSnapshot(Snapshot, OutError))
	{
		return false;
	}
	Profile->RuntimeItems = Snapshot;
	return true;
}

bool UPDSessionProfileSubsystem::RestoreRuntime(const FString& ParticipantId, UPDInventoryComponent* Inventory, FString& OutError) const
{
	OutError.Reset();
	const FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !Inventory)
	{
		OutError = TEXT("복원할 서버 세션 프로필이 없습니다.");
		return false;
	}
	return Inventory->ServerApplySnapshot(Profile->RuntimeItems, OutError);
}

bool UPDSessionProfileSubsystem::CreateCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, false);
}

bool UPDSessionProfileSubsystem::CreateExitCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, true);
}

bool UPDSessionProfileSubsystem::CreateCheckpointInternal(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	FPDProfileCheckpoint& OutCheckpoint, FString& OutError, const bool bAllowUnfinished,
	const FGuid BeginRaidId, const FGuid ResolveRaidId)
{
	const FPDSessionPlayerProfile* Existing = Profiles.Find(ParticipantId);
	if (!Existing || (BeginRaidId.IsValid() && ResolveRaidId.IsValid())
		|| (BeginRaidId.IsValid() && Existing->ResolvedRaidId == BeginRaidId)
		|| (BeginRaidId.IsValid() && Existing->ActiveRaidId.IsValid() && Existing->ActiveRaidId != BeginRaidId)
		|| (ResolveRaidId.IsValid() && Existing->ActiveRaidId.IsValid() && Existing->ActiveRaidId != ResolveRaidId)
		|| (ResolveRaidId.IsValid() && !Existing->ActiveRaidId.IsValid() && Existing->ResolvedRaidId != ResolveRaidId))
	{
		OutError = TEXT("현재 참가자의 출격에 해당하는 결과가 아닙니다.");
		return false;
	}
	if (!CaptureRuntimeInternal(ParticipantId, Inventory, OutError, bAllowUnfinished))
	{
		return false;
	}
	FPDSessionPlayerProfile& Profile = Profiles.FindChecked(ParticipantId);
	if (Profile.Checkpoint.Sequence == MAX_int64)
	{
		OutError = TEXT("세션 결과 순서의 한도에 도달했습니다.");
		return false;
	}
	Profile.Checkpoint.SessionId = SessionId;
	Profile.Checkpoint.ProfileId = Profile.ProfileId;
	Profile.Checkpoint.ResultId = FGuid::NewGuid();
	++Profile.Checkpoint.Sequence;
	Profile.Checkpoint.Items = Profile.RuntimeItems;
	Profile.Checkpoint.NPCProgress = Profile.RuntimeNPCProgress;
	Profile.Checkpoint.LastSelectedAbility = Profile.LastSelectedAbility;
	if (BeginRaidId.IsValid())
	{
		Profile.ActiveRaidId = BeginRaidId;
	}
	if (ResolveRaidId.IsValid())
	{
		Profile.ActiveRaidId.Invalidate();
		Profile.ResolvedRaidId = ResolveRaidId;
	}
	Profile.Checkpoint.ActiveRaidId = Profile.ActiveRaidId;
	Profile.Checkpoint.ResolvedRaidId = Profile.ResolvedRaidId;
	Profile.CheckpointInventoryRevision = Inventory->GetRevision();
	Profile.bCheckpointSaved = false;
	Profile.LastSaveError.Reset();
	OutCheckpoint = Profile.Checkpoint;
	return true;
}

bool UPDSessionProfileSubsystem::CreateRaidStartCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	const FGuid& RaidId, FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	if (!RaidId.IsValid())
	{
		OutError = TEXT("유효한 출격 식별자가 필요합니다.");
		return false;
	}
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, false, RaidId);
}

bool UPDSessionProfileSubsystem::CreateRaidResultCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	const FGuid& RaidId, FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	if (!RaidId.IsValid())
	{
		OutError = TEXT("확정할 출격 식별자가 필요합니다.");
		return false;
	}
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, true, FGuid(), RaidId);
}

bool UPDSessionProfileSubsystem::IsRaidStartSaved(const FString& ParticipantId, const UPDInventoryComponent* Inventory, const FGuid& RaidId) const
{
	const FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	return RaidId.IsValid() && Profile && PDSessionProfiles::IsServerInventory(Inventory)
		&& Profile->ActiveRaidId == RaidId && Profile->Checkpoint.ActiveRaidId == RaidId
		&& Profile->bCheckpointSaved && Profile->CheckpointInventoryRevision == Inventory->GetRevision();
}

bool UPDSessionProfileSubsystem::AcknowledgeCheckpoint(const FString& ParticipantId, const FGuid& ResultId, bool bSuccess, int64 ClientRevision, const FString& Error)
{
	FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !ResultId.IsValid() || Profile->Checkpoint.ResultId != ResultId)
	{
		return false;
	}
	if (Profile->bCheckpointSaved)
	{
		return bSuccess && ClientRevision == Profile->LastSavedClientRevision;
	}
	if (bSuccess && ClientRevision <= Profile->LastSavedClientRevision)
	{
		return false;
	}
	Profile->bCheckpointSaved = bSuccess;
	Profile->LastSaveError = bSuccess ? FString() : Error.Left(256);
	if (bSuccess)
	{
		Profile->LastSavedClientRevision = ClientRevision;
	}
	return true;
}
