#include "Core/GameFlow/PDGameFlowSubsystem.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"

#if !UE_BUILD_SHIPPING
namespace PDRegionLoadingDebug
{
	FAutoConsoleCommandWithWorld Status(TEXT("PD.Region.Status"), TEXT("지역 필수 자원 준비의 마지막 실행·경과 시간 출력"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (World && World->GetGameInstance())
			{
				if (UPDGameFlowSubsystem* Flow = World->GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>())
				{
					Flow->LogRegionAssetPreparation();
				}
			}
		}));
}
#endif

FGuid UPDGameFlowSubsystem::PrepareRegionAssets(UWorld* RequestWorld, const FName RegionId)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PD_Region_PrepareRequest);
	if (RegionAssetRequestId.IsValid() && RegionAssetWorld == RequestWorld && LoadingRegionId == RegionId)
	{
		return RegionAssetRequestId;
	}
	CancelRegionAssetPreparation();
	RegionAssetRequestId = FGuid::NewGuid();
	RegionAssetWorld = RequestWorld;
	LoadingRegionId = RegionId;
	RegionAssetStartedAt = FPlatformTime::Seconds();
	bRegionAssetMeasurementOpen = true;
	const FString TraceName = FString::Printf(TEXT("PD.Region.Prepare %s %s"), *RegionId.ToString(), *RegionAssetRequestId.ToString());
	RegionAssetTraceId = TRACE_BEGIN_REGION_WITH_ID(*TraceName, TEXT("PADO.Loading"));
	UE_LOG(LogPDSession, Display, TEXT("PD.Region.Prepare: Region=%s Request=%s World=%s NetMode=%d"),
		*RegionId.ToString(), *RegionAssetRequestId.ToString(), *GetNameSafe(RequestWorld),
		IsValid(RequestWorld) ? int32(RequestWorld->GetNetMode()) : -1);
	TRACE_BOOKMARK(TEXT("PD.Region.Begin Region=%s Request=%s"), *RegionId.ToString(), *RegionAssetRequestId.ToString());
	if (!IsValid(RequestWorld) || RequestWorld->bIsTearingDown || RequestWorld->GetGameInstance() != GetGameInstance())
	{
		RegionAssetError = TEXT("현재 GameInstance의 유효한 월드에서만 지역 자원을 준비할 수 있습니다.");
		FinishRegionAssetMeasurement(TEXT("Failed"));
		return RegionAssetRequestId;
	}
	if (!GetDefault<UPDGameFlowSettings>()->ResolveRegionAssets(RegionId, RegionAssetPaths, RegionAssetError))
	{
		FinishRegionAssetMeasurement(TEXT("Failed"));
		return RegionAssetRequestId;
	}
	for (const FSoftObjectPath& Path : RegionAssetPaths)
	{
		const bool bLoaded = IsValid(Path.ResolveObject());
		RegionAssetsAlreadyLoaded += bLoaded ? 1 : 0;
		UE_LOG(LogPDSession, Display, TEXT("PD.Region.Asset: Request=%s Path=%s AlreadyLoaded=%d"),
			*RegionAssetRequestId.ToString(), *Path.ToString(), bLoaded);
	}
	if (RegionAssetPaths.IsEmpty())
	{
		bRegionAssetsReady = true;
		FinishRegionAssetMeasurement(TEXT("Empty"));
		return RegionAssetRequestId;
	}
	bRegionAssetsPending = true;
	bRegionAsyncLoadRequested = true;
	RegionAssetHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(RegionAssetPaths,
		FStreamableDelegate::CreateUObject(this, &ThisClass::CompleteRegionAssetPreparation, RegionAssetRequestId));
	if (!RegionAssetHandle.IsValid())
	{
		bRegionAssetsPending = false;
		RegionAssetError = TEXT("지역 필수 자원의 비동기 로딩 요청을 생성하지 못했습니다.");
		FinishRegionAssetMeasurement(TEXT("Failed"));
	}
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
	TRACE_CPUPROFILER_EVENT_SCOPE(PD_Region_CompleteRequest);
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
			FinishRegionAssetMeasurement(TEXT("Failed"));
			return;
		}
	}
	bRegionAssetsReady = true;
	FinishRegionAssetMeasurement(TEXT("Ready"));
	UE_LOG(LogPDSession, Display, TEXT("PD.Region.Prepared: Region=%s Request=%s"), *LoadingRegionId.ToString(), *RequestId.ToString());
}

void UPDGameFlowSubsystem::CancelRegionAssetPreparation()
{
	FinishRegionAssetMeasurement(TEXT("Cancelled"));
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
	RegionAssetStartedAt = 0.0;
	RegionAssetElapsedMs = 0.0;
	RegionAssetTraceId = 0;
	RegionAssetsAlreadyLoaded = 0;
	bRegionAsyncLoadRequested = false;
	RegionAssetOutcome.Reset();
}

void UPDGameFlowSubsystem::FinishRegionAssetMeasurement(const TCHAR* Outcome)
{
	if (!bRegionAssetMeasurementOpen) { return; }
	bRegionAssetMeasurementOpen = false;
	RegionAssetElapsedMs = FMath::Max(0.0, (FPlatformTime::Seconds() - RegionAssetStartedAt) * 1000.0);
	RegionAssetOutcome = Outcome;
	TRACE_END_REGION_WITH_ID(RegionAssetTraceId);
	RegionAssetTraceId = 0;
	UE_LOG(LogPDSession, Display, TEXT("PD.Region.Measure.End: Region=%s Request=%s World=%s NetMode=%d Outcome=%s Assets=%d AlreadyLoaded=%d AsyncRequested=%d ElapsedMs=%.3f Error=%s"),
		*LoadingRegionId.ToString(), *RegionAssetRequestId.ToString(), *GetNameSafe(RegionAssetWorld.Get()),
		RegionAssetWorld.IsValid() ? int32(RegionAssetWorld->GetNetMode()) : -1,
		Outcome, RegionAssetPaths.Num(), RegionAssetsAlreadyLoaded,
		bRegionAsyncLoadRequested, RegionAssetElapsedMs, *RegionAssetError);
	TRACE_BOOKMARK(TEXT("PD.Region.End Request=%s Outcome=%s ElapsedMs=%.3f"), *RegionAssetRequestId.ToString(), Outcome, RegionAssetElapsedMs);
}

#if !UE_BUILD_SHIPPING
void UPDGameFlowSubsystem::LogRegionAssetPreparation() const
{
	const double ElapsedMs = bRegionAssetMeasurementOpen ? (FPlatformTime::Seconds() - RegionAssetStartedAt) * 1000.0 : RegionAssetElapsedMs;
	UE_LOG(LogPDSession, Display, TEXT("PD.Region.Status: Request=%s Region=%s Pending=%d Ready=%d Outcome=%s Assets=%d AlreadyLoaded=%d AsyncRequested=%d ElapsedMs=%.3f Error=%s"),
		*RegionAssetRequestId.ToString(), *LoadingRegionId.ToString(),
		bRegionAssetsPending, bRegionAssetsReady, RegionAssetRequestId.IsValid() ? (bRegionAssetMeasurementOpen ? TEXT("Pending") : *RegionAssetOutcome) : TEXT("NoRequest"),
		RegionAssetPaths.Num(), RegionAssetsAlreadyLoaded, bRegionAsyncLoadRequested, ElapsedMs, *RegionAssetError);
}
#endif

void UPDGameFlowSubsystem::HandleRegionWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
{
	if (RegionAssetWorld == World) { CancelRegionAssetPreparation(); }
}
