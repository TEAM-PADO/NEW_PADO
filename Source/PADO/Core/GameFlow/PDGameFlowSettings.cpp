#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Misc/PackageName.h"
#include "Engine/World.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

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

bool UPDGameFlowSettings::ResolveRegionAssets(const FName RegionId, TArray<FSoftObjectPath>& OutAssets, FString& OutError) const
{
	OutAssets.Reset();
	FString Map;
	if (!ResolveRegionMap(RegionId, Map, OutError)) { return false; }
	return ResolveAssetList(RegionId, FindRegion(RegionId)->RequiredAssets, OutAssets, OutError);
}

bool UPDGameFlowSettings::ResolveAssetList(const FName ContextId, TConstArrayView<TSoftObjectPtr<UObject>> Assets,
	TArray<FSoftObjectPath>& OutAssets, FString& OutError) const
{
	OutAssets.Reset();
	OutError.Reset();
	constexpr int32 MaxRequiredAssets = 128;
	if (Assets.Num() > MaxRequiredAssets)
	{
		OutError = TEXT("지역의 자원 목록은 각각 128개 이하여야 합니다.");
		return false;
	}
	for (const TSoftObjectPtr<UObject>& Asset : Assets)
	{
		const FSoftObjectPath Path = Asset.ToSoftObjectPath();
		const FString Package = Path.GetLongPackageName();
		if (!Path.IsValid() || !Path.GetSubPathString().IsEmpty() || !FPackageName::DoesPackageExist(Package)
			|| Package == MainMenuMap.ToSoftObjectPath().GetLongPackageName()
			|| Package == StationMap.ToSoftObjectPath().GetLongPackageName()
			|| Regions.ContainsByPredicate([&Package](const FPDRegionDefinition& Entry)
				{ return Entry.Level.ToSoftObjectPath().GetLongPackageName() == Package; }))
		{
			OutAssets.Reset();
			OutError = FString::Printf(TEXT("자원 목록 %s의 경로가 잘못됐거나 패키지가 없거나 월드입니다: %s"), *ContextId.ToString(), *Path.ToString());
			return false;
		}
		OutAssets.AddUnique(Path);
	}
	return true;
}

bool UPDGameFlowSettings::ResolveWorldRegion(const UWorld* World, const FName PreferredRegionId, FName& OutRegionId, FString& OutError) const
{
	OutRegionId = NAME_None;
	OutError.Reset();
	if (!World) { OutError = TEXT("지역을 확인할 월드가 없습니다."); return false; }
	const FString Package = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	for (const FPDRegionDefinition& Region : Regions)
	{
		if ((!PreferredRegionId.IsNone() && Region.RegionId != PreferredRegionId)
			|| !Region.bIsAvailable || Region.Level.ToSoftObjectPath().GetLongPackageName() != Package) { continue; }
		if (!OutRegionId.IsNone()) { OutRegionId = NAME_None; OutError = TEXT("같은 맵을 사용하는 지역이 여럿이므로 서버 선택 ID가 필요합니다."); return false; }
		OutRegionId = Region.RegionId;
	}
	if (OutRegionId.IsNone()) { OutError = TEXT("실제 월드와 일치하는 제공 지역이 없습니다."); return false; }
	return true;
}

bool UPDGameFlowSettings::ValidateConfiguration(TArray<FText>& OutErrors) const
{
	OutErrors.Reset();
	FString Error;
	if (!ValidateRegions(Error)) { OutErrors.Add(FText::FromString(Error)); return false; }
	if (!FMath::IsFinite(RegionLoadTimeoutSeconds) || RegionLoadTimeoutSeconds < 1.0f || RegionLoadTimeoutSeconds > 600.0f)
	{
		OutErrors.Add(FText::FromString(TEXT("지역 자원 준비 제한 시간은 1~600초여야 합니다.")));
	}
	for (const TSoftObjectPtr<UWorld>& Map : { MainMenuMap, StationMap })
	{
		const FString Package = Map.ToSoftObjectPath().GetLongPackageName();
		if (Package.IsEmpty() || !FPackageName::DoesPackageExist(Package))
		{
			OutErrors.Add(FText::FromString(FString::Printf(TEXT("메뉴 또는 캠프 맵 경로가 없습니다: %s"), *Package)));
		}
	}
	if (MainMenuMap.ToSoftObjectPath() == StationMap.ToSoftObjectPath())
	{
		OutErrors.Add(FText::FromString(TEXT("메뉴와 캠프는 다른 맵이어야 합니다.")));
	}
	for (const FPDRegionDefinition& Region : Regions)
	{
		TArray<FSoftObjectPath> Assets;
		if (Region.bIsAvailable && !ResolveRegionAssets(Region.RegionId, Assets, Error))
		{
			OutErrors.Add(FText::FromString(FString::Printf(TEXT("%s: %s"), *Region.RegionId.ToString(), *Error)));
		}
	}
	return OutErrors.IsEmpty();
}

#if WITH_EDITOR
EDataValidationResult UPDGameFlowSettings::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult ParentResult = Super::IsDataValid(Context);
	TArray<FText> Errors;
	TArray<FName> Packages;
	GetCookPackages(Packages, Errors);
	for (const FText& Error : Errors) { Context.AddError(Error); }
	return !Errors.IsEmpty() || ParentResult == EDataValidationResult::Invalid
		? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
