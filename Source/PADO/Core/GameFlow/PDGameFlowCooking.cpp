#include "Core/GameFlow/PDGameFlowSettings.h"

#if WITH_EDITOR
#include "PADO.h"
#include "Engine/AssetManager.h"
#include "Engine/AssetManagerSettings.h"
#include "HAL/IConsoleManager.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Settings/ProjectPackagingSettings.h"

namespace PDGameFlowCooking
{
	/** @brief 설정이나 에셋을 저장하지 않고 실제 쿠킹과 같은 검사·목록을 출력합니다. */
	FAutoConsoleCommand Check(TEXT("PD.Cook.Check"), TEXT("지역 배포 패키지와 외부 공유 자원·Packaging 제외 충돌 검사"),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			TArray<FName> Packages;
			TArray<FText> Errors;
			const bool bValid = GetDefault<UPDGameFlowSettings>()->GetCookPackages(Packages, Errors);
			for (const FName Package : Packages)
			{
				UE_LOG(LogPDSession, Display, TEXT("PD.Cook.Package: %s"), *Package.ToString());
			}
			for (const FText& Error : Errors) { UE_LOG(LogPDSession, Warning, TEXT("PD.Cook.Invalid: %s"), *Error.ToString()); }
			UE_LOG(LogPDSession, Display, TEXT("PD.Cook.Check: Valid=%d Roots=%d Errors=%d"), bValid, Packages.Num(), Errors.Num());
		}));
}

bool UPDGameFlowSettings::GetCookPackages(TArray<FName>& OutPackages, TArray<FText>& OutErrors) const
{
	OutPackages.Reset();
	if (!ValidateConfiguration(OutErrors)) { return false; }
	OutPackages.AddUnique(FName(*MainMenuMap.ToSoftObjectPath().GetLongPackageName()));
	OutPackages.AddUnique(FName(*StationMap.ToSoftObjectPath().GetLongPackageName()));
	TArray<FSoftObjectPath> CommonAssets;
	FString CommonError;
	if (!ResolveAssetList(TEXT("CommonCookAssets"), CommonCookAssets, CommonAssets, CommonError))
	{
		OutErrors.Add(FText::FromString(CommonError));
	}
	for (const FSoftObjectPath& Asset : CommonAssets) { OutPackages.AddUnique(FName(*Asset.GetLongPackageName())); }
	for (const FPDRegionDefinition& Region : Regions)
	{
		if (!Region.bIsAvailable) { continue; }
		OutPackages.AddUnique(FName(*Region.Level.ToSoftObjectPath().GetLongPackageName()));
		TArray<FSoftObjectPath> Assets;
		FString Error;
		/** @brief 두 목록은 동일한 경로 검사를 사용하되 외부 공유 목록은 런타임 사전 로딩에 전달하지 않습니다. */
		for (const auto* List : {&Region.RequiredAssets, &Region.ExternallySharedAssets})
		{
			if (!ResolveAssetList(Region.RegionId, *List, Assets, Error))
			{
				OutErrors.Add(FText::FromString(Error));
			}
			for (const FSoftObjectPath& Asset : Assets) { OutPackages.AddUnique(FName(*Asset.GetLongPackageName())); }
		}
		for (const TSoftObjectPtr<UObject>& Asset : Region.ExternallySharedAssets)
		{
			const FString Package = Asset.ToSoftObjectPath().GetLongPackageName();
			if (Package.IsEmpty() || FPackageName::DoesPackageExist(Package)) { continue; }
			FString Filename;
			if (FPackageName::TryConvertLongPackageNameToFilename(Package, Filename, FPackageName::GetAssetPackageExtension()))
			{
				OutErrors.Add(FText::FromString(FString::Printf(
					TEXT("지역 %s의 별도 공유 원본이 없습니다. 공유본을 원래 경로에 복사하세요: %s (기대 경로: %s)"),
					*Region.RegionId.ToString(), *Asset.ToSoftObjectPath().ToString(), *FPaths::ConvertRelativePathToFull(Filename))));
			}
		}
	}
	const UProjectPackagingSettings* Packaging = GetDefault<UProjectPackagingSettings>();
	if (Packaging->bCookAll)
	{
		OutErrors.Add(FText::FromString(TEXT("지역별 배포에서는 Packaging의 Cook everything을 꺼야 합니다. 전체 콘텐츠 포함은 별도 배포 정책으로 결정하세요.")));
	}
	for (const FDirectoryPath& Excluded : Packaging->DirectoriesToNeverCook)
	{
		FString LocalDirectory, PackageDirectory;
		if (!FPackageName::TryConvertGameRelativePackagePathToLocalPath(Excluded.Path, LocalDirectory)
			|| !FPackageName::TryConvertFilenameToLongPackageName(LocalDirectory, PackageDirectory))
		{
			OutErrors.Add(FText::FromString(FString::Printf(TEXT("Packaging의 제외 폴더 경로가 잘못됐습니다: %s"), *Excluded.Path)));
			continue;
		}
		PackageDirectory.RemoveFromEnd(TEXT("/"));
		for (const FName Package : OutPackages)
		{
			const FString Name = Package.ToString();
			if (Name.Equals(PackageDirectory) || Name.StartsWith(PackageDirectory + TEXT("/")))
			{
				OutErrors.Add(FText::FromString(FString::Printf(TEXT("필수 배포 패키지가 Packaging의 제외 폴더에 있습니다: %s (%s)"), *Name, *Excluded.Path)));
			}
		}
	}
	const UAssetManager* Manager = UAssetManager::GetIfInitialized();
	if (Manager)
	{
		for (const FName Package : OutPackages)
		{
			const EPrimaryAssetCookRule Rule = Manager->GetPackageCookRule(Package);
			if (Rule == EPrimaryAssetCookRule::NeverCook || Rule == EPrimaryAssetCookRule::ProductionNeverCook
				|| Rule == EPrimaryAssetCookRule::DevelopmentAlwaysProductionNeverCook)
			{
				OutErrors.Add(FText::FromString(FString::Printf(TEXT("필수 배포 패키지가 Asset Manager의 배포 제외 규칙과 충돌합니다: %s"), *Package.ToString())));
			}
		}
	}
	const FPrimaryAssetTypeInfo* Items = GetDefault<UAssetManagerSettings>()->PrimaryAssetTypesToScan.FindByPredicate(
		[](const FPrimaryAssetTypeInfo& Info) { return Info.PrimaryAssetType == UPDItemDefinition::PrimaryAssetType; });
	if (!Items || Items->bIsEditorOnly || Items->Rules.CookRule != EPrimaryAssetCookRule::AlwaysCook)
	{
		OutErrors.Add(FText::FromString(TEXT("기존 Item Asset Manager 등록은 런타임 카탈로그를 위해 AlwaysCook이며 Editor Only가 아니어야 합니다.")));
	}
	return OutErrors.IsEmpty();
}

void UPDGameFlowSettings::AppendCookPackages(TConstArrayView<const ITargetPlatform*> TargetPlatforms,
	TArray<FName>& PackagesToCook, TArray<FName>& PackagesToNeverCook)
{
	TArray<FName> Packages;
	TArray<FText> Errors;
	bool bValid = GetDefault<UPDGameFlowSettings>()->GetCookPackages(Packages, Errors);
	int32 ProviderConflicts = 0;
	for (const FText& Error : Errors) { UE_LOG(LogPDSession, Error, TEXT("PD.Cook.Invalid: %s"), *Error.ToString()); }
	for (const FName Package : Packages)
	{
		if (PackagesToNeverCook.Contains(Package))
		{
			bValid = false;
			++ProviderConflicts;
			UE_LOG(LogPDSession, Error, TEXT("PD.Cook.Invalid: Required package is excluded by an existing cook provider: %s"), *Package.ToString());
			continue;
		}
		PackagesToCook.AddUnique(Package);
		UE_LOG(LogPDSession, Display, TEXT("PD.Cook.Include: %s"), *Package.ToString());
	}
	/** @brief 오류는 쿠커에 보고하며 기존 Asset Manager·Packaging의 제외 결정을 강제로 해제하지 않습니다. */
	UE_LOG(LogPDSession, Display, TEXT("PD.Cook.Collect: Valid=%d Roots=%d Errors=%d"), bValid, Packages.Num(), Errors.Num() + ProviderConflicts);
}
#endif
