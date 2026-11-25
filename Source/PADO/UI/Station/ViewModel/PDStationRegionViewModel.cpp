#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Station/Struct/PDStationSnapshot.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"
#include "UI/PDUISettings.h"

FText UPDStationViewModel::RegionAccessText(const FPDRegionAccessResult& Result, bool bContentAvailable)
{
	const TCHAR* Key=TEXT("Station.Region.InvalidState");
	switch (Result.Code)
	{
	case EPDRegionAccessCode::Allowed: return bContentAvailable ? FText::GetEmpty() : Text(TEXT("Station.Region.ComingSoon"));
	case EPDRegionAccessCode::UnknownRegion: Key=TEXT("Station.Region.Unknown"); break;
	case EPDRegionAccessCode::InvalidConfiguration: Key=TEXT("Station.Region.InvalidConfiguration"); break;
	case EPDRegionAccessCode::Unavailable:
		return Text(Result.bAllPlayersUnlocked?TEXT("Station.Region.UnlockedComingSoon"):TEXT("Station.Region.ComingSoon"));
	case EPDRegionAccessCode::NotHost: Key=TEXT("Station.Region.HostOnly"); break;
	case EPDRegionAccessCode::ProfileNotReady: Key=TEXT("Station.Region.ProfileNotReady"); break;
	case EPDRegionAccessCode::Locked: Key=TEXT("Station.Region.Locked"); break;
	case EPDRegionAccessCode::InvalidState: break;
	}
	FText Message=Text(Key);
	if (Result.Code==EPDRegionAccessCode::Locked || Result.Code==EPDRegionAccessCode::ProfileNotReady)
	{
		TArray<FString> Names;
		for (const APlayerState* Player : Result.BlockedPlayers)
			Names.Add(IsValid(Player) && !Player->GetPlayerName().IsEmpty() ? Player->GetPlayerName() : Text(TEXT("Station.Member.Unknown")).ToString());
		if (!Names.IsEmpty()) Message=FText::Format(Text(TEXT("Station.Region.BlockedPlayers")),Message,FText::FromString(FString::Join(Names,TEXT(", "))));
	}
	return Message;
}

void UPDStationViewModel::RefreshRegions(const FPDStationSnapshot& Snapshot)
{
	if (LastRegions==Snapshot.Regions && SelectedRegionId==Snapshot.SelectedRegionId) return;
	LastRegions=Snapshot.Regions; SelectedRegionId=Snapshot.SelectedRegionId; Regions.Reset();
	for (const auto& Core : Snapshot.Regions)
	{
		auto& Region=Regions.AddDefaulted_GetRef();
		Region.Id=Core.Access.RegionId; Region.Name=Core.DisplayName;
		Region.AccessCode=Core.Access.Code; Region.bContentAvailable=Core.bIsAvailable;
		Region.bAllPlayersUnlocked=Core.Access.bAllPlayersUnlocked;
		Region.bAvailable=Core.bIsAvailable && Core.Access.Code==EPDRegionAccessCode::Allowed;
		Region.UnavailableReason=RegionAccessText(Core.Access,Core.bIsAvailable);
		if (const auto* Thumbnail=GetDefault<UPDUISettings>()->StationRegionThumbnails.Find(Region.Id))
		{
			if (auto* Texture=Thumbnail->LoadSynchronous())
			{
				Region.Thumbnail.SetResourceObject(Texture); Region.Thumbnail.ImageSize=FVector2D(Texture->GetSizeX(),Texture->GetSizeY());
			}
		}
	}
	++RegionRevision;
}

const FPDStationRegionOption* UPDStationViewModel::GetSelectedRegion() const
{
	return SelectedRegionId.IsNone() ? nullptr : Regions.FindByPredicate([this](const auto& Region) { return Region.Id == SelectedRegionId; });
}

bool UPDStationViewModel::RequestRegion(FName RegionId)
{
	const auto* Region=Regions.FindByPredicate([RegionId](const auto& Entry){return Entry.Id==RegionId;});
	auto* Controller=BoundController.Get();
	if (RegionId.IsNone() || !CanSelectRegion() || !Controller || !Controller->IsLocalController() || !Region || !Region->bAvailable) return false;
	PendingRegionId=RegionId; PendingSelectionId=FGuid::NewGuid(); NoticeText=FText::GetEmpty();
	Controller->GetWorld()->GetTimerManager().SetTimer(SelectionTimeout,this,&ThisClass::HandleSelectionTimeout,15.f,false);
	OnStationViewChanged.Broadcast();
	// 서버에 지역 ID만 전달한다. 맵 이동/선택 확정/준비 해제는 코어가 처리한다.
	Controller->RequestSelectStationRegion(RegionId);
	return true;
}

void UPDStationViewModel::HandleRegionResult(const FPDRegionAccessResult& Result)
{
	if (!IsSelectionPending() || PendingRegionId.IsNone() || PendingRegionId!=Result.RegionId) return;
	const bool bSuccess=Result.Code==EPDRegionAccessCode::Allowed;
	CompleteSelectionRequest(PendingSelectionId,bSuccess,RegionAccessText(Result,Result.Code!=EPDRegionAccessCode::Unavailable));
	// 성공/실패 알림만으로 지역을 바꾸지 않고 현재 GameState의 확정 상태를 다시 읽는다.
	Refresh();
}
