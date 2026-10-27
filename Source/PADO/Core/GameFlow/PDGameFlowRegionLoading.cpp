#include "Core/GameFlow/PDGameFlowSubsystem.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"

FGuid UPDGameFlowSubsystem::PrepareRegionAssets(UWorld* RequestWorld, const FName RegionId)
{
	if (RegionAssetRequestId.IsValid() && RegionAssetWorld == RequestWorld && LoadingRegionId == RegionId)
	{
		return RegionAssetRequestId;
	}
	CancelRegionAssetPreparation();
	RegionAssetRequestId = FGuid::NewGuid();
	RegionAssetWorld = RequestWorld;
	LoadingRegionId = RegionId;
	if (!IsValid(RequestWorld) || RequestWorld->bIsTearingDown || RequestWorld->GetGameInstance() != GetGameInstance())
	{
		RegionAssetError = TEXT("현재 GameInstance의 유효한 월드에서만 지역 자원을 준비할 수 있습니다.");
		return RegionAssetRequestId;
	}
	if (!GetDefault<UPDGameFlowSettings>()->ResolveRegionAssets(RegionId, RegionAssetPaths, RegionAssetError))
	{
		return RegionAssetRequestId;
	}
	if (RegionAssetPaths.IsEmpty())
	{
		bRegionAssetsReady = true;
		return RegionAssetRequestId;
	}
	bRegionAssetsPending = true;
	RegionAssetHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(RegionAssetPaths,
		FStreamableDelegate::CreateUObject(this, &ThisClass::CompleteRegionAssetPreparation, RegionAssetRequestId));
	if (!RegionAssetHandle.IsValid())
	{
		bRegionAssetsPending = false;
		RegionAssetError = TEXT("지역 필수 자원의 비동기 로딩 요청을 생성하지 못했습니다.");
	}
	UE_LOG(LogPDSession, Display, TEXT("PD.Region.Prepare: Region=%s Request=%s Assets=%d"),
		*RegionId.ToString(), *RegionAssetRequestId.ToString(), RegionAssetPaths.Num());
	return RegionAssetRequestId;
}

bool UPDGameFlowSubsystem::GetRegionAssetPreparation(const FGuid RequestId, bool& bOutComplete, bool& bOutSuccess, FString& OutError) const
{
	bOutComplete = false;
	bOutSuccess = false;
	OutError.Reset();
	if (!RequestId.IsValid() || RequestId != RegionAssetRequestId || !RegionAssetWorld.IsValid()
		|| RegionAssetWorld->bIsTearingDown || RegionAssetWorld->GetGameInstance() != GetGameInstance()) { return false; }
	bOutComplete = !bRegionAssetsPending;
	bOutSuccess = bRegionAssetsReady;
	OutError = RegionAssetError;
	return true;
}

void UPDGameFlowSubsystem::CompleteRegionAssetPreparation(const FGuid RequestId)
{
	if (RequestId != RegionAssetRequestId || !bRegionAssetsPending) { return; }
	if (!RegionAssetWorld.IsValid() || RegionAssetWorld->bIsTearingDown
		|| RegionAssetWorld->GetGameInstance() != GetGameInstance())
	{
		CancelRegionAssetPreparation();
		return;
	}
	bRegionAssetsPending = false;
	for (const FSoftObjectPath& Path : RegionAssetPaths)
	{
		const UObject* Asset = Path.ResolveObject();
		if (!IsValid(Asset) || Asset->IsA<UWorld>())
		{
			RegionAssetError = FString::Printf(TEXT("지역 필수 자원을 찾지 못했거나 월드가 지정됐습니다: %s"), *Path.ToString());
			UE_LOG(LogPDSession, Warning, TEXT("PD.Region.PrepareFailed: %s"), *RegionAssetError);
			return;
		}
	}
	bRegionAssetsReady = true;
	UE_LOG(LogPDSession, Display, TEXT("PD.Region.Prepared: Region=%s Request=%s"), *LoadingRegionId.ToString(), *RequestId.ToString());
}

void UPDGameFlowSubsystem::CancelRegionAssetPreparation()
{
	/** CancelHandle 도중 콜백이 실행돼도 이전 요청을 반영할 수 없도록 먼저 세대를 폐기합니다. */
	RegionAssetRequestId.Invalidate();
	bRegionAssetsPending = false;
	bRegionAssetsReady = false;
	if (RegionAssetHandle.IsValid())
	{
		RegionAssetHandle->CancelHandle();
		RegionAssetHandle.Reset();
	}
	RegionAssetWorld.Reset();
	RegionAssetPaths.Reset();
	LoadingRegionId = NAME_None;
	RegionAssetError.Reset();
}

void UPDGameFlowSubsystem::HandleRegionWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
{
	if (RegionAssetWorld == World) { CancelRegionAssetPreparation(); }
}
