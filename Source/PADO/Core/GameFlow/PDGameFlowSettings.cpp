#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Misc/PackageName.h"

bool UPDGameFlowSettings::ValidateRegions(FString& OutError) const
{
	OutError.Reset();
	/** 복제 목록이 의도치 않게 커지지 않도록 설정 지역 수를 제한합니다. */
	constexpr int32 MaxRegions = 32;
	TSet<FName> Ids;
	if (Regions.IsEmpty() || Regions.Num() > MaxRegions || DefaultRegionId.IsNone())
	{
		OutError = TEXT("기본 지역과 1~32개의 지역 정의가 필요합니다.");
		return false;
	}
	for (const FPDRegionDefinition& Region : Regions)
	{
		if (Region.RegionId.IsNone() || Ids.Contains(Region.RegionId) || Region.DisplayName.IsEmpty())
		{
			OutError = TEXT("지역 ID·표시 이름이 비어 있거나 ID가 중복됐습니다.");
			return false;
		}
		Ids.Add(Region.RegionId);
	}
	if (!Ids.Contains(DefaultRegionId))
	{
		OutError = TEXT("기본 지역 ID가 지역 목록에 등록되지 않았습니다.");
		return false;
	}
	return true;
}

const FPDRegionDefinition* UPDGameFlowSettings::FindRegion(const FName RegionId) const
{
	return Regions.FindByPredicate([RegionId](const FPDRegionDefinition& Region)
	{
		return Region.RegionId == RegionId;
	});
}

bool UPDGameFlowSettings::ResolveRegionMap(const FName RegionId, FString& OutMap, FString& OutError) const
{
	OutMap.Reset();
	if (!ValidateRegions(OutError))
	{
		return false;
	}
	const FPDRegionDefinition* Region = FindRegion(RegionId);
	if (!Region || !Region->bIsAvailable)
	{
		OutError = TEXT("등록되지 않았거나 아직 제공되지 않는 지역입니다.");
		return false;
	}
	const FString Map = Region->Level.ToSoftObjectPath().GetLongPackageName();
	if (Map.IsEmpty() || !FPackageName::IsValidLongPackageName(Map) || !FPackageName::DoesPackageExist(Map)
		|| Map == StationMap.ToSoftObjectPath().GetLongPackageName() || Map == MainMenuMap.ToSoftObjectPath().GetLongPackageName())
	{
		OutError = TEXT("지역에 캠프·메뉴와 다른 유효한 레이드 맵을 지정해야 합니다.");
		return false;
	}
	OutMap = Map;
	return true;
}

FName UPDGameFlowSettings::GetCategoryName() const
{
	return TEXT("Game");
}
