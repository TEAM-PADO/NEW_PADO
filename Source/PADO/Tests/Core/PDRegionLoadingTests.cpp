#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Character/PDPlayerController.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace PDRegionLoadingTests
{
	/** 실제 저장·세션·INI를 수정하지 않고 지역 CDO와 시험 월드의 수명만 관리합니다. */
	struct FContext
	{
		UPDGameFlowSettings* Settings = GetMutableDefault<UPDGameFlowSettings>();
		TArray<FPDRegionDefinition> OriginalRegions = Settings->Regions;
		FName OriginalDefault = Settings->DefaultRegionId;
		TStrongObjectPtr<UGameInstance> Instance{NewObject<UGameInstance>()};
		TStrongObjectPtr<UPDGameFlowSubsystem> Flow{NewObject<UPDGameFlowSubsystem>(Instance.Get())};
		FWorldContext* WorldContext = nullptr;
		UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
		FContext()
		{
			if (World) { World->SetGameInstance(Instance.Get()); }
			FPDRegionDefinition Region;
			Region.RegionId = TEXT("Test_RegionLoading");
			Region.DisplayName = FText::FromString(TEXT("자원 준비 시험 지역"));
			Region.Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry")));
			Region.bIsAvailable = true;
			Region.bDefaultUnlocked = true;
			Settings->Regions = {Region};
			Settings->DefaultRegionId = Region.RegionId;
		}
		~FContext()
		{
			Flow->CancelRegionAssetPreparation();
			Settings->Regions = MoveTemp(OriginalRegions);
			Settings->DefaultRegionId = OriginalDefault;
			PDTestWorldUtils::DestroyTestWorld(World);
		}
	};

	/** 엔진의 작은 기본 메시로 실제 비동기 완료를 기다립니다. 사용자 맵·물품·저장 파일은 사용하지 않습니다. */
	class FAsyncLoad final : public IAutomationLatentCommand
	{
	public:
		explicit FAsyncLoad(FAutomationTestBase* InTest) : Test(InTest), Context(MakeUnique<FContext>())
		{
			Context->Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")))};
			RequestId = Context->Flow->PrepareRegionAssets(Context->World, Context->Settings->DefaultRegionId);
		}
		virtual bool Update() override
		{
			bool bComplete = false, bSuccess = false;
			FString Error;
			if (!Context->Flow->GetRegionAssetPreparation(RequestId, bComplete, bSuccess, Error))
			{
				Test->AddError(TEXT("비동기 준비 요청을 조회하지 못했습니다."));
				return true;
			}
			if (!bComplete && FPlatformTime::Seconds() - Started < 15.0) { return false; }
			Test->TestTrue(TEXT("실제 비동기 요청 완료"), bComplete);
			Test->TestTrue(TEXT("필수 객체가 준비된 뒤에만 성공"), bSuccess);
			Test->TestEqual(TEXT("같은 월드·지역은 핸들 중복 생성 없이 재사용"),
				Context->Flow->PrepareRegionAssets(Context->World, Context->Settings->DefaultRegionId), RequestId);
			Context->Flow->CancelRegionAssetPreparation();
			Test->TestFalse(TEXT("취소된 요청은 조회 불가"), Context->Flow->GetRegionAssetPreparation(RequestId, bComplete, bSuccess, Error));
			return true;
		}
	private:
		FAutomationTestBase* Test;
		TUniquePtr<FContext> Context;
		FGuid RequestId;
		double Started = FPlatformTime::Seconds();
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionLoadingTest, "PADO.Core.RegionLoading.SettingsAndLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 필수 목록 검사·빈 목록·실패·중복·다른 월드 정리·이전 완료 콜백의 격리를 검사합니다. */
bool FPDRegionLoadingTest::RunTest(const FString& Parameters)
{
	PDRegionLoadingTests::FContext Context;
	if (!TestNotNull(TEXT("자원 준비 시험 월드"), Context.World)) { return false; }
	TArray<FSoftObjectPath> Assets;
	FString Error;
	const FName RegionId = Context.Settings->DefaultRegionId;
	TestTrue(TEXT("필수 목록이 비어 있어도 기존 맵 이동 지원"), Context.Settings->ResolveRegionAssets(RegionId, Assets, Error));
	const FGuid First = Context.Flow->PrepareRegionAssets(Context.World, RegionId);
	bool bComplete = false, bSuccess = false;
	TestTrue(TEXT("빈 목록의 준비 조회"), Context.Flow->GetRegionAssetPreparation(First, bComplete, bSuccess, Error));
	TestTrue(TEXT("빈 목록은 즉시 완료·성공"), bComplete && bSuccess);
	Context.Flow->HandleRegionWorldCleanup(nullptr, false, false);
	TestTrue(TEXT("다른 월드 정리는 현재 준비에 영향 없음"), Context.Flow->GetRegionAssetPreparation(First, bComplete, bSuccess, Error));
	Context.Flow->HandleRegionWorldCleanup(Context.World, false, false);
	TestFalse(TEXT("소유 월드 종료 시 요청 무효화"), Context.Flow->GetRegionAssetPreparation(First, bComplete, bSuccess, Error));
	const FGuid Second = Context.Flow->PrepareRegionAssets(Context.World, RegionId);
	Context.Flow->CompleteRegionAssetPreparation(First);
	TestTrue(TEXT("이전 완료가 새 요청을 바꾸지 않음"), Context.Flow->GetRegionAssetPreparation(Second, bComplete, bSuccess, Error) && bSuccess);
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>()};
	TestFalse(TEXT("빈 필수 경로는 오류"), Context.Settings->ResolveRegionAssets(RegionId, Assets, Error));
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>(Context.Settings->Regions[0].Level.ToSoftObjectPath())};
	TestFalse(TEXT("맵을 필수 자원 목록에 넣지 않음"), Context.Settings->ResolveRegionAssets(RegionId, Assets, Error));
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube"))),
		TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")))};
	TestTrue(TEXT("중복 경로 접수"), Context.Settings->ResolveRegionAssets(RegionId, Assets, Error));
	TestEqual(TEXT("동일 자원은 한 번만 요청"), Assets.Num(), 1);
	FPDRegionDefinition Future;
	Future.RegionId = TEXT("Future_Region");
	Future.DisplayName = FText::FromString(TEXT("미제공 지역"));
	Context.Settings->Regions.Add(Future);
	TArray<FText> Errors;
	TestTrue(TEXT("미제공 지역의 빈 맵은 설정 오류가 아님"), Context.Settings->ValidateConfiguration(Errors));
	Context.Flow->CancelRegionAssetPreparation();
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Game/Missing/Required.Required")))};
	const FGuid Failed = Context.Flow->PrepareRegionAssets(Context.World, RegionId);
	TestTrue(TEXT("설정 오류도 실패 결과로 조회"), Context.Flow->GetRegionAssetPreparation(Failed, bComplete, bSuccess, Error));
	TestTrue(TEXT("설정 오류는 성공이 아닌 완료·실패"), bComplete && !bSuccess && !Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionLoadingAsyncTest, "PADO.Core.RegionLoading.AsyncLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 엔진 StreamableManager를 통한 실제 비동기 로딩·핸들 수명을 검사합니다. */
bool FPDRegionLoadingAsyncTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDRegionLoadingTests::FAsyncLoad(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionLoadingGateTest, "PADO.Core.RegionLoading.ServerGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 서버는 현재 대기 명단의 최초 응답만 사용하고 출격 기록 전 실패를 별도로 처리합니다. */
bool FPDRegionLoadingGateTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("준비 응답 시험 월드"), World)) { return false; }
	APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
	APDPlayerController* Player = World->SpawnActor<APDPlayerController>();
	/** 간소 시험 월드는 컴포넌트 초기화를 생략하므로 실제 게임의 Controller 등록을 명시적으로 재현합니다. */
	World->AddController(Player);
	FindFProperty<FNameProperty>(AGameMode::StaticClass(), TEXT("MatchState"))->SetPropertyValue_InContainer(Mode, MatchState::WaitingToStart);
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Player, true);
	Mode->RegionPreparationId = FGuid::NewGuid();
	Mode->RegionPreparedPlayers.Add(Player, false);
	Mode->NotifyRegionAssetsPrepared(Player, FGuid::NewGuid(), true, FString());
	TestFalse(TEXT("다른 출격 세대의 ACK 무시"), Mode->RegionPreparedPlayers.FindRef(Player));
	Mode->NotifyRegionAssetsPrepared(Player, Mode->RegionPreparationId, true, FString());
	TestTrue(TEXT("현재 소유 참가자의 ACK 접수"), Mode->RegionPreparedPlayers.FindRef(Player));
	Mode->NotifyRegionAssetsPrepared(Player, Mode->RegionPreparationId, false, TEXT("늦은 중복 실패"));
	TestTrue(TEXT("최초 성공 뒤 중복 실패는 상태를 덮지 않음"), Mode->RegionPreparationFailures.IsEmpty());
	Mode->RegionPreparedPlayers[Player] = false;
	Mode->NotifyRegionAssetsPrepared(Player, Mode->RegionPreparationId, false, TEXT("필수 자원 누락"));
	TestTrue(TEXT("실패는 다음 Tick 이탈 대상으로 보관"), Mode->RegionPreparationFailures.Contains(Player));
	TestFalse(TEXT("자원 실패가 출격 기록을 생성하지 않음"), Mode->bRaidStartSaveRequested);
	Mode->NotifyRegionAssetsPrepared(Player, Mode->RegionPreparationId, true, FString());
	TestFalse(TEXT("실패 뒤 늦은 성공으로 시작하지 않음"), Mode->RegionPreparedPlayers.FindRef(Player));
	Mode->QueueRegionPreparationFailure(nullptr, TEXT("서버 로딩 실패"), true);
	TestTrue(TEXT("서버 실패는 전체 종료 대상"), Mode->bRegionPreparationServerFailed);
	TestTrue(TEXT("제한 시간 초과 사유 보관"), Mode->RegionPreparationTimeouts.Contains(Player));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionMeasurementTest, "PADO.Core.RegionLoading.Measurement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 빈 목록·비동기 요청·실패·취소의 계측을 검사하며 사용자 자원과 파일은 변경하지 않습니다. */
bool FPDRegionMeasurementTest::RunTest(const FString& Parameters)
{
	PDRegionLoadingTests::FContext Context;
	if (!TestNotNull(TEXT("계측 시험 월드"), Context.World)) { return false; }
	const FName Region = Context.Settings->DefaultRegionId;
	Context.Flow->PrepareRegionAssets(Context.World, Region);
	TestEqual(TEXT("빈 목록은 로딩 성공과 구분"), Context.Flow->RegionAssetOutcome, FString(TEXT("Empty")));
	TestFalse(TEXT("빈 목록은 비동기 호출 없음"), Context.Flow->bRegionAsyncLoadRequested);
	TestFalse(TEXT("즉시 결과도 계측 종료"), Context.Flow->bRegionAssetMeasurementOpen);
	TestTrue(TEXT("경과 시간은 음수가 아님"), Context.Flow->RegionAssetElapsedMs >= 0.0);
	const double Elapsed = Context.Flow->RegionAssetElapsedMs;
	Context.Flow->FinishRegionAssetMeasurement(TEXT("Cancelled"));
	TestEqual(TEXT("중복 종료는 최초 결과 유지"), Context.Flow->RegionAssetOutcome, FString(TEXT("Empty")));
	TestEqual(TEXT("완료 후 계측 시간이 늘지 않음"), Context.Flow->RegionAssetElapsedMs, Elapsed);
	Context.Flow->CancelRegionAssetPreparation();
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")))};
	Context.Flow->PrepareRegionAssets(Context.World, Region);
	TestTrue(TEXT("다음 요청은 기본 비동기 실행"), Context.Flow->bRegionAsyncLoadRequested);
	Context.Flow->CancelRegionAssetPreparation();
	TestFalse(TEXT("취소는 Insights 구간도 닫음"), Context.Flow->bRegionAssetMeasurementOpen);
	TestFalse(TEXT("취소 후 준비 성공 상태 없음"), Context.Flow->bRegionAssetsReady);
	Context.Settings->Regions[0].RequiredAssets = {TSoftObjectPtr<UObject>()};
	Context.Flow->PrepareRegionAssets(Context.World, Region);
	TestEqual(TEXT("설정 오류를 성공으로 표시하지 않음"), Context.Flow->RegionAssetOutcome, FString(TEXT("Failed")));
	TestFalse(TEXT("실패 구간도 종료"), Context.Flow->bRegionAssetMeasurementOpen);
	return true;
}

#endif
