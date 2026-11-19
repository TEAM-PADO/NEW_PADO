#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Engine/AssetManagerSettings.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Settings/ProjectPackagingSettings.h"
#include "UObject/StrongObjectPtr.h"

namespace PDRegionCookingTests
{
	/** @brief 복제한 설정과 임시 Packaging 검사 값만 사용하며 설정 파일과 콘텐츠는 저장하지 않습니다. */
	struct FContext
	{
		TStrongObjectPtr<UPDGameFlowSettings> Settings{NewObject<UPDGameFlowSettings>()};
		UProjectPackagingSettings* Packaging = GetMutableDefault<UProjectPackagingSettings>();
		bool bOriginalCookAll = Packaging->bCookAll;
		TArray<FDirectoryPath> OriginalExcluded = Packaging->DirectoriesToNeverCook;
		FContext()
		{
			Packaging->bCookAll = false;
			Packaging->DirectoriesToNeverCook.Reset();
			Settings->CommonCookAssets.Reset();
			FPDRegionDefinition Region;
			Region.RegionId = TEXT("CookTest");
			Region.DisplayName = FText::FromString(TEXT("배포 검사 지역"));
			Region.Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry")));
			Region.bIsAvailable = true;
			Settings->Regions = {Region};
			Settings->DefaultRegionId = Region.RegionId;
		}
		~FContext()
		{
			Packaging->bCookAll = bOriginalCookAll;
			Packaging->DirectoriesToNeverCook = MoveTemp(OriginalExcluded);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionCookingCollectionTest, "PADO.Core.RegionCooking.Collection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 메뉴·캠프·제공 지역만 포함하고 로딩·공유 목록의 중복 제거와 새 맵 추가를 검사합니다. */
bool FPDRegionCookingCollectionTest::RunTest(const FString& Parameters)
{
	PDRegionCookingTests::FContext Context;
	TArray<FName> Packages;
	TArray<FText> Errors;
	TestTrue(TEXT("기본 배포 설정 검사"), Context.Settings->GetCookPackages(Packages, Errors));
	TestEqual(TEXT("메뉴·캠프·레이드 세 루트"), Packages.Num(), 3);
	const FSoftObjectPath Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	Context.Settings->CommonCookAssets = {TSoftObjectPtr<UObject>(Cube)};
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>(Cube), TSoftObjectPtr<UObject>(Cube)};
	Context.Settings->Regions[0].ExternallySharedAssets = {TSoftObjectPtr<UObject>(Cube)};
	FPDRegionDefinition Future;
	Future.RegionId = TEXT("Future");
	Future.DisplayName = FText::FromString(TEXT("미제공 지역"));
	Future.Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/Missing/Future.Future")));
	Future.ExternallySharedAssets = {TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Game/Missing/Shared.Shared")))};
	Context.Settings->Regions.Add(Future);
	TestTrue(TEXT("미제공 지역의 미설치 자원은 검사 대상 아님"), Context.Settings->GetCookPackages(Packages, Errors));
	TestEqual(TEXT("공통·필수·공유 목록이 겹쳐도 패키지는 한 번 포함"), Packages.Num(), 4);
	TestFalse(TEXT("미제공 맵을 강제로 포함하지 않음"), Packages.Contains(FName(TEXT("/Game/Missing/Future"))));
	FPDRegionDefinition Next = GetDefault<UPDGameFlowSettings>()->Regions[0];
	Next.RegionId = TEXT("NewAvailable");
	Next.RequiredAssets.Reset();
	Next.ExternallySharedAssets.Reset();
	Context.Settings->Regions.Add(Next);
	TestTrue(TEXT("설정만으로 새 제공 지역 추가"), Context.Settings->GetCookPackages(Packages, Errors));
	TestTrue(TEXT("새 지역 맵을 기존 목록 수정 없이 수집"), Packages.Contains(FName(*Next.Level.ToSoftObjectPath().GetLongPackageName())));
	Context.Settings->Regions[0].RequiredAssets.Reset();
	TestTrue(TEXT("공유 자원만 있어도 배포 검사 성공"), Context.Settings->GetCookPackages(Packages, Errors));
	TArray<FSoftObjectPath> Preload;
	FString Error;
	TestTrue(TEXT("기존 프리로딩 목록 조회"), Context.Settings->ResolveRegionAssets(Context.Settings->DefaultRegionId, Preload, Error));
	TestTrue(TEXT("공유 목록은 사전 로딩하지 않음"), Preload.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionCookingPolicyTest, "PADO.Core.RegionCooking.MissingAndExclusion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 공유본 누락의 복사 경로·원본 설정 보존·제외 폴더 경계·전체 쿠킹 충돌을 검사합니다. */
bool FPDRegionCookingPolicyTest::RunTest(const FString& Parameters)
{
	PDRegionCookingTests::FContext Context;
	TArray<FName> Packages;
	TArray<FText> Errors;
	const FSoftObjectPath Missing(TEXT("/Game/Missing/SharedContent.SharedContent"));
	Context.Settings->CommonCookAssets = {TSoftObjectPtr<UObject>(Missing)};
	TestFalse(TEXT("문자열 경로로 사용하는 공통 데이터 누락도 오류"), Context.Settings->GetCookPackages(Packages, Errors));
	Context.Settings->CommonCookAssets.Reset();
	Context.Settings->Regions[0].ExternallySharedAssets = {TSoftObjectPtr<UObject>(Missing)};
	TestFalse(TEXT("누락 공유본은 배포 성공으로 처리하지 않음"), Context.Settings->GetCookPackages(Packages, Errors));
	TestTrue(TEXT("누락 안내에 원래 Content 복사 경로 포함"), Errors.ContainsByPredicate([](const FText& Error)
		{ return Error.ToString().Contains(TEXT("Content/Missing/SharedContent.uasset")); }));
	TestEqual(TEXT("누락 파일 설정을 임의 삭제하지 않음"), Context.Settings->Regions[0].ExternallySharedAssets[0].ToSoftObjectPath(), Missing);
	Context.Settings->Regions[0].ExternallySharedAssets.Reset();
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")))};
	FDirectoryPath Excluded;
	Excluded.Path = TEXT("/Engine/BasicShapes");
	Context.Packaging->DirectoriesToNeverCook = {Excluded};
	TestFalse(TEXT("필수 자원의 NeverCook 폴더 충돌"), Context.Settings->GetCookPackages(Packages, Errors));
	Excluded.Path = TEXT("/Engine/BasicShapesExtra");
	Context.Packaging->DirectoriesToNeverCook = {Excluded};
	TestTrue(TEXT("비슷한 이름의 다른 폴더는 충돌 아님"), Context.Settings->GetCookPackages(Packages, Errors));
	Context.Packaging->DirectoriesToNeverCook.Reset();
	Context.Packaging->bCookAll = true;
	TestFalse(TEXT("전체 콘텐츠 쿠킹으로 범위가 넓어지면 안내"), Context.Settings->GetCookPackages(Packages, Errors));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionCookingIntegrationTest, "PADO.Core.RegionCooking.EngineAppend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 기존 쿠킹 공급자의 포함·제외 결정을 보존하고 Item의 기존 Asset Manager 규칙을 확인합니다. */
bool FPDRegionCookingIntegrationTest::RunTest(const FString& Parameters)
{
	TArray<FName> RuntimePackages;
	TArray<FText> RuntimeErrors;
	TestTrue(TEXT("Production cook settings collect required gameplay assets"),
		GetDefault<UPDGameFlowSettings>()->GetCookPackages(RuntimePackages, RuntimeErrors));
	TestTrue(TEXT("Packaged extraction, visit and kill quests include their target registry"),
		RuntimePackages.Contains(FName(TEXT("/Game/PADO/NPC/DT_QuestTargets"))));
	const FName Existing(TEXT("/Game/ExistingCookProvider"));
	TArray<FName> Packages{Existing};
	TArray<FName> NeverCook;
	UPDGameFlowSettings::AppendCookPackages({}, Packages, NeverCook);
	TestTrue(TEXT("다른 공급자의 기존 포함 목록 유지"), Packages.Contains(Existing));
	const int32 FirstCount = Packages.Num();
	UPDGameFlowSettings::AppendCookPackages({}, Packages, NeverCook);
	TestEqual(TEXT("중복 콜백이 패키지를 중복 추가하지 않음"), Packages.Num(), FirstCount);
	const FName Menu(*GetDefault<UPDGameFlowSettings>()->MainMenuMap.ToSoftObjectPath().GetLongPackageName());
	Packages = {Existing};
	NeverCook = {Menu};
	AddExpectedError(TEXT("excluded by an existing cook provider"), EAutomationExpectedErrorFlags::Contains, 1);
	UPDGameFlowSettings::AppendCookPackages({}, Packages, NeverCook);
	TestFalse(TEXT("기존 제외 패키지를 강제 포함하지 않음"), Packages.Contains(Menu));
	TestTrue(TEXT("기존 제외 목록을 지우지 않음"), NeverCook.Contains(Menu));
	return true;
}
#endif
