#if WITH_DEV_AUTOMATION_TESTS

#include "PDLevelValidator.h"
#include "AssetRegistry/AssetData.h"
#include "Components/BoxComponent.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "UObject/StrongObjectPtr.h"

namespace PDLevelValidationTests
{
	/** @brief 실제 맵·BP를 저장하지 않고 검사할 구성만 임시 에디터 월드에 배치합니다. */
	struct FFixture
	{
		TStrongObjectPtr<UWorld> World;
		TStrongObjectPtr<UPDGameFlowSettings> Settings{NewObject<UPDGameFlowSettings>()};
		UClass* RaidMode = LoadClass<AGameModeBase>(nullptr, TEXT("/Game/PADO/Core/BP_PDRaidGameMode.BP_PDRaidGameMode_C"));

		FFixture()
		{
			const FString Name = TEXT("PDLevelValidation_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			UPackage* Package = CreatePackage(*(TEXT("/Temp/") + Name));
			const UWorld::InitializationValues Initialization = UWorld::InitializationValues().AllowAudioPlayback(false)
				.CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
			World.Reset(UWorld::CreateWorld(EWorldType::Editor, false, *Name, Package, false, ERHIFeatureLevel::Num, &Initialization));
			World->GetWorldSettings()->DefaultGameMode = RaidMode;
			Settings->MainMenuMap.Reset();
			Settings->StationMap.Reset();
			Settings->Regions.Reset();
			FPDRegionDefinition& Region = Settings->Regions.AddDefaulted_GetRef();
			Region.RegionId = TEXT("TestRegion");
			Region.Level = World.Get();
			Region.bIsAvailable = true;
		}
		~FFixture() { World->DestroyWorld(false); }
		APDRaidExtractionPoint* AddExit(FName Id)
		{
			APDRaidExtractionPoint* Exit = World->SpawnActor<APDRaidExtractionPoint>();
			Exit->ExitId = Id;
			return Exit;
		}
		EDataValidationResult Validate(FDataValidationContext& Context) const
		{
			return UPDLevelValidator::ValidateWorldLayout(*World.Get(), *Settings.Get(), Context);
		}
	};

	bool Contains(const FDataValidationContext& Context, const TCHAR* Code)
	{
		return Context.GetIssues().ContainsByPredicate([Code](const FDataValidationContext::FIssue& Issue)
		{
			return (Issue.TokenizedMessage ? Issue.TokenizedMessage->ToText() : Issue.Message).ToString().Contains(Code);
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLevelLayoutTest, "PADO.Editor.LevelValidation.Layout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 제공 맵의 정상 구성·복수 탈출구와 잘못된 GameMode·필수 참조를 구분합니다. */
bool FPDLevelLayoutTest::RunTest(const FString& Parameters)
{
	using namespace PDLevelValidationTests;
	FFixture F;
	if (!TestNotNull(TEXT("기존 레이드 GameMode BP"), F.RaidMode)) { return false; }
	F.World->SpawnActor<APlayerStart>();
	F.AddExit(TEXT("Exit_A"));
	F.AddExit(TEXT("Exit_B"));
	const bool bDirty = F.World->GetOutermost()->IsDirty();
	FDataValidationContext Valid;
	TestTrue(TEXT("정상 구성과 여러 탈출구 허용"), F.Validate(Valid) == EDataValidationResult::Valid);
	TestEqual(TEXT("정상 구성 오류 없음"), Valid.GetNumErrors(), uint32(0));
	TestEqual(TEXT("검사가 패키지 저장 상태를 바꾸지 않음"), F.World->GetOutermost()->IsDirty(), bDirty);
	F.World->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
	FDataValidationContext WrongMode;
	TestTrue(TEXT("다른 GameMode는 오류"), F.Validate(WrongMode) == EDataValidationResult::Invalid && Contains(WrongMode, TEXT("PD.Level.GameMode")));
	F.World->GetWorldSettings()->DefaultGameMode = APDRaidGameMode::StaticClass();
	FDataValidationContext WrongReferences;
	F.Validate(WrongReferences);
	TestTrue(TEXT("기본 Controller·State 참조 오류 검사"), Contains(WrongReferences, TEXT("PD.Level.GameModeReferences")));
	F.Settings->Regions.Reset();
	F.Settings->StationMap = F.World.Get();
	F.World->GetWorldSettings()->DefaultGameMode = LoadClass<AGameModeBase>(nullptr, TEXT("/Game/PADO/Core/BP_PDStationGameMode.BP_PDStationGameMode_C"));
	FDataValidationContext Station;
	TestTrue(TEXT("캠프는 캠프 GameMode 기준"), F.Validate(Station) == EDataValidationResult::Valid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLevelExtractionValidationTest, "PADO.Editor.LevelValidation.Extraction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 탈출구 누락·ID·체류 시간·충돌 구성 오류를 같은 검사에서 수집합니다. */
bool FPDLevelExtractionValidationTest::RunTest(const FString& Parameters)
{
	using namespace PDLevelValidationTests;
	FFixture F;
	FDataValidationContext Missing;
	F.Validate(Missing);
	TestTrue(TEXT("시작 위치와 탈출구 누락"), Contains(Missing, TEXT("PD.Level.PlayerStart")) && Contains(Missing, TEXT("PD.Level.ExtractionMissing")));
	F.World->SpawnActor<APlayerStart>();
	APDRaidExtractionPoint* A = F.AddExit(NAME_None);
	APDRaidExtractionPoint* B = F.AddExit(TEXT("Duplicate"));
	F.AddExit(TEXT("Duplicate"));
	A->ExtractionDuration = 0.f;
	B->ExtractionBox->SetGenerateOverlapEvents(false);
	FDataValidationContext Invalid;
	F.Validate(Invalid);
	TestTrue(TEXT("비어 있거나 중복인 ID"), Contains(Invalid, TEXT("PD.Level.ExitId")));
	TestTrue(TEXT("유효하지 않은 체류 시간"), Contains(Invalid, TEXT("PD.Level.ExitDuration")));
	TestTrue(TEXT("진입 감지가 안 되는 트리거"), Contains(Invalid, TEXT("PD.Level.ExitTrigger")));
	TestFalse(TEXT("탈출구가 있으면 누락 오류를 중복 출력하지 않음"), Contains(Invalid, TEXT("PD.Level.ExtractionMissing")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLevelValidationScopeTest, "PADO.Editor.LevelValidation.Scope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 미제공·미등록·플레이 월드를 제외하고 메뉴에 전투 레벨 조건을 강제하지 않습니다. */
bool FPDLevelValidationScopeTest::RunTest(const FString& Parameters)
{
	using namespace PDLevelValidationTests;
	FFixture F;
	F.Settings->Regions[0].bIsAvailable = false;
	FDataValidationContext Unavailable;
	TestTrue(TEXT("미제공 지역은 제외"), F.Validate(Unavailable) == EDataValidationResult::NotValidated);
	F.Settings->Regions.Reset();
	FDataValidationContext Unregistered;
	TestTrue(TEXT("미등록 테스트 맵은 제외"), F.Validate(Unregistered) == EDataValidationResult::NotValidated);
	F.Settings->MainMenuMap = F.World.Get();
	FDataValidationContext Menu;
	TestTrue(TEXT("메뉴에는 시작 위치·탈출구를 강제하지 않음"), F.Validate(Menu) == EDataValidationResult::Valid && Menu.GetNumErrors() == 0);
	F.World->WorldType = EWorldType::PIE;
	TestFalse(TEXT("PIE 월드는 제외"), UPDLevelValidator::IsConfiguredWorld(*F.World.Get(), *F.Settings.Get()));
	F.World->WorldType = EWorldType::Editor;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLevelValidationStreamingTest, "PADO.Editor.LevelValidation.PartialWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 미로드 구역이 있으면 액터 부재를 전체 맵 오류로 단정하지 않고 검사 범위를 알립니다. */
bool FPDLevelValidationStreamingTest::RunTest(const FString& Parameters)
{
	using namespace PDLevelValidationTests;
	FFixture F;
	F.World->AddStreamingLevel(NewObject<ULevelStreamingDynamic>(F.World.Get()));
	FDataValidationContext Partial;
	TestTrue(TEXT("부분 월드의 누락은 경고로 구분"), F.Validate(Partial) == EDataValidationResult::Valid);
	TestTrue(TEXT("검사 범위와 누락 경고 명시"), Contains(Partial, TEXT("PD.Level.PartialWorld"))
		&& Contains(Partial, TEXT("PD.Level.PlayerStart")) && Contains(Partial, TEXT("PD.Level.ExtractionMissing")));
	TestEqual(TEXT("누락 경고 3개"), Partial.GetNumWarnings(), uint32(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLevelValidationEntryTest, "PADO.Editor.LevelValidation.EntryPoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 실제 Data Validation 진입점과 에디터 명령 등록·기존 설정 검사 재사용을 확인합니다. */
bool FPDLevelValidationEntryTest::RunTest(const FString& Parameters)
{
	TestNotNull(TEXT("Map Check 결합 명령 등록"), IConsoleManager::Get().FindConsoleObject(TEXT("PD.Level.Check")));
	UPDLevelValidator* Validator = NewObject<UPDLevelValidator>();
	UWorld* Menu = GetDefault<UPDGameFlowSettings>()->MainMenuMap.LoadSynchronous();
	if (!TestNotNull(TEXT("설정된 메뉴 에셋"), Menu)) { return false; }
	FDataValidationContext AssetContext;
	TestTrue(TEXT("실제 메뉴 에셋의 기본 검증 진입점"), Validator->ValidateLoadedAsset(FAssetData(Menu), Menu, AssetContext) == EDataValidationResult::Valid);
	PDLevelValidationTests::FFixture F;
	F.Settings->DefaultRegionId = NAME_None;
	FDataValidationContext Configuration;
	TestTrue(TEXT("설정 오류는 기존 검사 결과로 반환"), UPDLevelValidator::ValidateConfiguredWorld(*F.World.Get(), *F.Settings.Get(), Configuration) == EDataValidationResult::Invalid);
	return true;
}

#endif
