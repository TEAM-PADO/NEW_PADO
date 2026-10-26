#include "Core/Station/PDStationGameMode.h"

#include "Character/PDPlayerController.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerState.h"
#include "NPC/Service/PDServiceComponent.h"

void APDStationGameMode::ResetStationReady()
{
	if (APDStationGameState* State = GetGameState<APDStationGameState>())
	{
		for (FPDStationParticipant& Participant : State->Snapshot.Participants)
		{
			Participant.bReady = false;
		}
	}
}

FPDRegionAccessResult APDStationGameMode::CheckRegionAccess(const FName RegionId) const
{
	FPDRegionAccessResult Result;
	Result.RegionId = RegionId;
	const APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !State || State->Snapshot.Phase == EPDStationPhase::Closing)
	{
		Result.Reason = TEXT("현재 정거장의 서버에서만 지역을 검사할 수 있습니다.");
		return Result;
	}
	const UPDGameFlowSettings* Settings = GetDefault<UPDGameFlowSettings>();
	if (!Settings->ValidateRegions(Result.Reason))
	{
		Result.Code = EPDRegionAccessCode::InvalidConfiguration;
		return Result;
	}
	const FPDRegionDefinition* Definition = Settings->FindRegion(RegionId);
	if (!Definition)
	{
		Result.Code = EPDRegionAccessCode::UnknownRegion;
		Result.Reason = TEXT("등록되지 않은 지역입니다.");
		return Result;
	}
	TArray<TObjectPtr<APlayerState>> LockedPlayers;
	for (const FPDStationParticipant& Participant : State->Snapshot.Participants)
	{
		const APDPlayerController* Controller = IsValid(Participant.PlayerState) ? Cast<APDPlayerController>(Participant.PlayerState->GetPlayerController()) : nullptr;
		const UPDServiceComponent* Services = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
		if (!Controller || !Controller->IsSessionProfileReady() || !Services || !Services->IsProgressRestored() || Participant.bLeaving)
		{
			Result.BlockedPlayers.Add(Participant.PlayerState);
		}
		else if (!Definition->bDefaultUnlocked && !Services->HasUnlockedRegion(RegionId))
		{
			LockedPlayers.Add(Participant.PlayerState);
		}
	}
	Result.bAllPlayersUnlocked = !State->Snapshot.Participants.IsEmpty() && Result.BlockedPlayers.IsEmpty() && LockedPlayers.IsEmpty();
	if (!Definition->bIsAvailable)
	{
		Result.BlockedPlayers.Reset();
		Result.Code = EPDRegionAccessCode::Unavailable;
		Result.Reason = TEXT("아직 제공되지 않는 지역입니다.");
		return Result;
	}
	FString Map;
	if (!Settings->ResolveRegionMap(RegionId, Map, Result.Reason))
	{
		Result.Code = EPDRegionAccessCode::InvalidConfiguration;
		return Result;
	}
	if (!Result.BlockedPlayers.IsEmpty() || State->Snapshot.Participants.IsEmpty())
	{
		Result.Code = EPDRegionAccessCode::ProfileNotReady;
		Result.Reason = TEXT("모든 참가자의 개인 프로필·NPC 진행 복원이 필요합니다.");
	}
	else if (!LockedPlayers.IsEmpty())
	{
		Result.BlockedPlayers = MoveTemp(LockedPlayers);
		Result.Code = EPDRegionAccessCode::Locked;
		Result.Reason = TEXT("지역을 해금하지 않은 참가자가 있습니다.");
	}
	else
	{
		Result.Code = EPDRegionAccessCode::Allowed;
		Result.Reason.Reset();
	}
	return Result;
}

void APDStationGameMode::RefreshRegionAccess()
{
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !State)
	{
		return;
	}
	const UPDGameFlowSettings* Settings = GetDefault<UPDGameFlowSettings>();
	bool bChanged = false;
	if (State->Snapshot.SelectedRegionId.IsNone())
	{
		UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
		State->Snapshot.SelectedRegionId = Flow && !Flow->PartyRegionId.IsNone() ? Flow->PartyRegionId : Settings->DefaultRegionId;
		if (Flow)
		{
			Flow->PartyRegionId = State->Snapshot.SelectedRegionId;
		}
		bChanged = true;
	}
	TArray<FPDStationRegionState> Regions;
	FString ConfigurationError;
	/** 잘못된 대량 설정도 그대로 복제하지 않고 선택 요청에서 InvalidConfiguration으로 통지합니다. */
	if (Settings->ValidateRegions(ConfigurationError))
	{
		for (const FPDRegionDefinition& Definition : Settings->Regions)
		{
			FPDStationRegionState& Region = Regions.AddDefaulted_GetRef();
			Region.DisplayName = Definition.DisplayName;
			Region.bDefaultUnlocked = Definition.bDefaultUnlocked;
			Region.bIsAvailable = Definition.bIsAvailable;
			Region.Access = CheckRegionAccess(Definition.RegionId);
		}
	}
	if (State->Snapshot.Regions != Regions)
	{
		State->Snapshot.Regions = MoveTemp(Regions);
		bChanged = true;
	}
	const FPDRegionAccessResult Selected = CheckRegionAccess(State->Snapshot.SelectedRegionId);
	if (Selected.Code != EPDRegionAccessCode::Allowed
		&& State->Snapshot.Participants.ContainsByPredicate([](const FPDStationParticipant& Player)
		{
			return Player.bReady;
		}))
	{
		ResetStationReady();
		bChanged = true;
	}
	if (bChanged)
	{
		State->PublishSnapshot();
	}
}

void APDStationGameMode::HandleRegionUnlocksChanged(UPDServiceComponent& Services)
{
	RefreshRegionAccess();
}

FPDRegionAccessResult APDStationGameMode::TrySelectRegion(APlayerController* Requester, const FName RegionId)
{
	FPDRegionAccessResult Result;
	Result.RegionId = RegionId;
	APDStationGameState* State = GetGameState<APDStationGameState>();
	if (!HasAuthority() || !State || !IsValid(Requester) || Requester->GetWorld() != GetWorld()
		|| State->Snapshot.Phase != EPDStationPhase::StationOpen)
	{
		Result.Reason = TEXT("열린 정거장에서만 지역을 선택할 수 있습니다.");
		return Result;
	}
	if (HostController.Get() != Requester)
	{
		Result.Code = EPDRegionAccessCode::NotHost;
		Result.Reason = TEXT("방장만 지역을 선택할 수 있습니다.");
		return Result;
	}
	RefreshRegionAccess();
	Result = CheckRegionAccess(RegionId);
	if (Result.Code == EPDRegionAccessCode::Allowed && State->Snapshot.SelectedRegionId != RegionId)
	{
		State->Snapshot.SelectedRegionId = RegionId;
		if (UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr)
		{
			Flow->PartyRegionId = RegionId;
		}
		ResetStationReady();
		State->PublishSnapshot();
	}
	return Result;
}

bool APDStationGameMode::GetSelectedRaidMap(FString& OutMap, FString& OutError) const
{
	OutMap.Reset();
	const APDStationGameState* State = GetGameState<APDStationGameState>();
	const FPDRegionAccessResult Access = CheckRegionAccess(State ? State->Snapshot.SelectedRegionId : NAME_None);
	OutError = Access.Reason;
	return Access.Code == EPDRegionAccessCode::Allowed
		&& GetDefault<UPDGameFlowSettings>()->ResolveRegionMap(Access.RegionId, OutMap, OutError);
}
