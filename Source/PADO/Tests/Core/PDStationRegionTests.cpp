#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/PDPlayerController.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "GameFramework/PlayerState.h"
#include "Misc/AutomationTest.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"

namespace PDStationRegionTests
{
	/** 시험 중 CDO만 바꾸며 파일 저장 없이 원래 프로젝트 설정을 반드시 복구합니다. */
	struct FSettingsGuard
	{
		UPDGameFlowSettings* Settings = GetMutableDefault<UPDGameFlowSettings>();
		TArray<FPDRegionDefinition> Original = Settings->Regions;
		FName OriginalDefault = Settings->DefaultRegionId;
		FSettingsGuard()
		{
			FPDRegionDefinition First;
			First.RegionId = TEXT("Test_First");
			First.DisplayName = FText::FromString(TEXT("첫 시험 지역"));
			First.Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry")));
			First.bDefaultUnlocked = true;
			First.bIsAvailable = true;
			FPDRegionDefinition Locked = First;
			Locked.RegionId = TEXT("Test_Locked");
			Locked.bDefaultUnlocked = false;
			FPDRegionDefinition Future = Locked;
			Future.RegionId = TEXT("Test_Future");
			Future.bIsAvailable = false;
			Future.Level.Reset();
			Settings->Regions = {First, Locked, Future};
			Settings->DefaultRegionId = First.RegionId;
		}
		~FSettingsGuard()
		{
			Settings->Regions = MoveTemp(Original);
			Settings->DefaultRegionId = OriginalDefault;
		}
	};

	/** NPC 구현을 바꾸지 않고 기존 복원 API로 해금 상태와 변경 Delegate를 재현합니다. */
	bool Restore(UPDServiceComponent* Services, const TArray<FName>& Regions)
	{
		UDataTable* Quests = NewObject<UDataTable>(Services);
		Quests->RowStruct = FPDServiceQuestData::StaticStruct();
		FPDServiceQuestData Quest;
		Quest.UnlockRegions = {TEXT("Test_Locked"), TEXT("Test_Future")};
		Quests->AddRow(TEXT("Q_Test"), Quest);
		UDataTable* Research = NewObject<UDataTable>(Services);
		Research->RowStruct = FPDServiceResearchData::StaticStruct();
		FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceQuests"))
			->SetPropertyValue_InContainer(Services, FSoftObjectPtr(Quests));
		FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceResearch"))
			->SetPropertyValue_InContainer(Services, FSoftObjectPtr(Research));
		if (!Services->OnProgressCommitted.IsBound())
		{
			Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&) {});
		}
		FPDServicePersistenceContext Context;
		Context.SessionId = FGuid::NewGuid();
		Context.ProfileId = FGuid::NewGuid();
		Context.RestoreGenerationId = FGuid::NewGuid();
		const FPDServiceRestoreResult Begun = Services->BeginProgressRestore(Context);
		Context.RequestContextId = Begun.RequestContextId;
		FPDServiceProgressData Data;
		Data.UnlockedRegions = Regions;
		const FPDServiceRestoreResult Prepared = Services->PrepareProgressRestore(Context, Data);
		if (Prepared.Code != EPDServiceRestoreCode::Success)
		{
			return false;
		}
		/** 빈 신규 진행도 NoChange 적용 뒤 Complete까지 진행해야 복원 완료입니다. */
		const EPDServiceRestoreCode Applied = Services->ApplyPreparedProgressRestore(Context, Prepared.PreparationId).Code;
		return (Applied == EPDServiceRestoreCode::Success || Applied == EPDServiceRestoreCode::NoChange)
			&& Services->CompleteProgressRestore(Context, Prepared.PreparationId).Code == EPDServiceRestoreCode::Success;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRegionSettingsTest, "PADO.Core.Station.RegionSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 중복·기본 ID 누락·미제공·누락 맵을 검사하고 ID와 맵 경로가 독립임을 검증합니다. */
bool FPDRegionSettingsTest::RunTest(const FString& Parameters)
{
	const UPDGameFlowSettings* Configured = GetDefault<UPDGameFlowSettings>();
	FString ConfiguredMap, ConfiguredError;
	TestTrue(TEXT("실제 INI의 지역 목록과 기본 키 로드"), Configured->ValidateRegions(ConfiguredError));
	TestTrue(TEXT("실제 기본 지역의 제공 맵 유효"), Configured->ResolveRegionMap(Configured->DefaultRegionId, ConfiguredMap, ConfiguredError));
	PDStationRegionTests::FSettingsGuard Guard;
	FString Map, Error;
	TestTrue(TEXT("설정 데이터로 지역 정의"), Guard.Settings->ValidateRegions(Error));
	TestTrue(TEXT("임의 ID가 맵 경로와 달라도 해석"), Guard.Settings->ResolveRegionMap(TEXT("Test_First"), Map, Error));
	TestEqual(TEXT("선택 정의의 실제 맵 사용"), Map, FString(TEXT("/Engine/Maps/Entry")));
	TestFalse(TEXT("맵 없는 미제공 지역은 입장 거절"), Guard.Settings->ResolveRegionMap(TEXT("Test_Future"), Map, Error));
	TestTrue(TEXT("실패 시 이전 목적지 제거"), Map.IsEmpty());
	TestFalse(TEXT("미등록 ID 거절"), Guard.Settings->ResolveRegionMap(TEXT("Other"), Map, Error));
	const FPDRegionDefinition Duplicate = Guard.Settings->Regions[0];
	Guard.Settings->Regions.Add(Duplicate);
	TestFalse(TEXT("중복 ID는 임의의 첫 지역으로 대체하지 않음"), Guard.Settings->ValidateRegions(Error));
	Guard.Settings->Regions.Pop();
	Guard.Settings->DefaultRegionId = TEXT("Missing");
	TestFalse(TEXT("기본 지역 누락 거절"), Guard.Settings->ValidateRegions(Error));
	Guard.Settings->DefaultRegionId = TEXT("Test_First");
	Guard.Settings->Regions[0].Level = Guard.Settings->StationMap;
	TestFalse(TEXT("캠프를 레이드로 선택 불가"), Guard.Settings->ResolveRegionMap(TEXT("Test_First"), Map, Error));
	Guard.Settings->Regions[0].Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/Missing/NoMap.NoMap")));
	TestFalse(TEXT("등록됐어도 없는 맵 거절"), Guard.Settings->ResolveRegionMap(TEXT("Test_First"), Map, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationRegionsTest, "PADO.Core.Station.RegionAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실제 NPC 복원·해금 API와 정거장 서버 요청으로 선택·준비·참가자 변경·이벤트를 검증합니다. */
bool FPDStationRegionsTest::RunTest(const FString& Parameters)
{
	using namespace PDStationRegionTests;
	FSettingsGuard Guard;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("지역 시험 월드"), World))
	{
		return false;
	}
	APDStationGameMode* Mode = World->SpawnActor<APDStationGameMode>();
	APDStationGameState* State = World->SpawnActor<APDStationGameState>();
	APDPlayerController* Host = World->SpawnActor<APDPlayerController>();
	APDPlayerController* Guest = World->SpawnActor<APDPlayerController>();
	Mode->GameState = State;
	World->SetGameState(State);
	Mode->HostController = Host;
	for (APDPlayerController* Controller : {Host, Guest})
	{
		Controller->PlayerState = World->SpawnActor<APlayerState>();
		Controller->PlayerState->SetOwner(Controller);
		Mode->RegisterStationParticipant(Controller);
	}
	UPDServiceComponent* HostServices = Host->FindComponentByClass<UPDServiceComponent>();
	UPDServiceComponent* GuestServices = Guest->FindComponentByClass<UPDServiceComponent>();
	TestEqual(TEXT("설정 기본 지역 자동 선택"), State->Snapshot.SelectedRegionId, FName(TEXT("Test_First")));
	TestEqual(TEXT("프로필 준비 전 기본 지역도 출격 거절"), Mode->CheckRegionAccess(TEXT("Test_First")).Code, EPDRegionAccessCode::ProfileNotReady);
	TestTrue(TEXT("호스트 NPC 공개 복원 API"), Restore(HostServices, {TEXT("Test_Locked"), TEXT("Test_Future")}));
	TestTrue(TEXT("참가자 NPC 공개 복원 API"), Restore(GuestServices, {}));
	Host->SetSessionProfileReady(true);
	Guest->SetSessionProfileReady(true);
	Mode->RefreshRegionAccess();
	TestEqual(TEXT("시작 지역은 NPC 목록 없이 기본 해금"), Mode->CheckRegionAccess(TEXT("Test_First")).Code, EPDRegionAccessCode::Allowed);
	TestEqual(TEXT("참가자 지역 선택 거절"), Mode->TrySelectRegion(Guest, TEXT("Test_First")).Code, EPDRegionAccessCode::NotHost);
	const FPDRegionAccessResult Locked = Mode->TrySelectRegion(Host, TEXT("Test_Locked"));
	TestEqual(TEXT("호스트만 해금해도 선택 거절"), Locked.Code, EPDRegionAccessCode::Locked);
	TestTrue(TEXT("미해금 참가자 정확히 전달"), Locked.BlockedPlayers.Num() == 1 && Locked.BlockedPlayers[0] == Guest->PlayerState);
	TestEqual(TEXT("해금 여부와 무관하게 미제공 선택 거절"), Mode->TrySelectRegion(Host, TEXT("Test_Future")).Code, EPDRegionAccessCode::Unavailable);
	TestTrue(TEXT("참가자 해금 복원"), Restore(GuestServices, {TEXT("Test_Locked"), TEXT("Test_Future")}));
	TestEqual(TEXT("NPC 변경 이벤트로 복제 목록 갱신"), State->Snapshot.Regions[1].Access.Code, EPDRegionAccessCode::Allowed);
	TestTrue(TEXT("미제공이어도 전원 해금 확인은 별도 복제"), State->Snapshot.Regions[2].Access.bAllPlayersUnlocked);
	TestEqual(TEXT("전원 해금 뒤에도 미제공 선택 거절"), Mode->TrySelectRegion(Host, TEXT("Test_Future")).Code, EPDRegionAccessCode::Unavailable);
	FString Error, Map;
	TestTrue(TEXT("호스트 준비"), Mode->TrySetPlayerReady(Host, true, Error));
	TestTrue(TEXT("참가자 준비"), Mode->TrySetPlayerReady(Guest, true, Error));
	TestTrue(TEXT("전원 준비와 지역 가능 시 출격 표시"), State->CanHostStartRaid());
	TestEqual(TEXT("전원 해금 지역 선택 허용"), Mode->TrySelectRegion(Host, TEXT("Test_Locked")).Code, EPDRegionAccessCode::Allowed);
	TestFalse(TEXT("실제 지역 변경 시 전원 준비 해제"), State->AreAllPlayersReady());
	Mode->TrySetPlayerReady(Host, true, Error);
	Mode->TrySetPlayerReady(Guest, true, Error);
	Mode->TrySelectRegion(Host, TEXT("Test_Locked"));
	TestTrue(TEXT("동일 지역 재선택은 준비를 해제하지 않음"), State->AreAllPlayersReady());
	TestTrue(TEXT("확정된 선택 정의에서 이동 맵 해석"), Mode->GetSelectedRaidMap(Map, Error));
	TestEqual(TEXT("서버만 목적지 결정"), Map, FString(TEXT("/Engine/Maps/Entry")));
	TestTrue(TEXT("NPC 재복원으로 참가자 해금 제거"), Restore(GuestServices, {}));
	TestFalse(TEXT("해금 상실 이벤트가 준비 해제"), State->AreAllPlayersReady());
	TestFalse(TEXT("기존 선택이라도 최종 이동 재검사에서 거절"), Mode->GetSelectedRaidMap(Map, Error));
	TestTrue(TEXT("실패한 선택 맵은 비움"), Map.IsEmpty());
	TestFalse(TEXT("미해금 상태에서 재준비 거절"), Mode->TrySetPlayerReady(Host, true, Error));
	Mode->TrySelectRegion(Host, TEXT("Test_First"));
	Mode->TrySetPlayerReady(Host, true, Error);
	Mode->TrySetPlayerReady(Guest, true, Error);
	APDPlayerController* NewPlayer = World->SpawnActor<APDPlayerController>();
	NewPlayer->PlayerState = World->SpawnActor<APlayerState>();
	NewPlayer->PlayerState->SetOwner(NewPlayer);
	Mode->RegisterStationParticipant(NewPlayer);
	TestFalse(TEXT("신규 참가 시 기존 준비 해제"), State->Snapshot.Participants[0].bReady);
	TestEqual(TEXT("로딩 중 참가자도 접근 차단 대상"), Mode->CheckRegionAccess(TEXT("Test_First")).Code, EPDRegionAccessCode::ProfileNotReady);
	State->Snapshot.Participants.SetNum(1);
	Mode->RefreshRegionAccess();
	TestEqual(TEXT("솔로도 본인 해금 검사"), Mode->CheckRegionAccess(TEXT("Test_Locked")).Code, EPDRegionAccessCode::Allowed);
	Host->SetSessionProfileReady(false);
	Mode->RefreshRegionAccess();
	TestEqual(TEXT("솔로 복원 미완료 거절"), Mode->CheckRegionAccess(TEXT("Test_First")).Code, EPDRegionAccessCode::ProfileNotReady);
	State->Snapshot.Phase = EPDStationPhase::Starting;
	TestEqual(TEXT("출격 진행 중 선택 변경 거절"), Mode->TrySelectRegion(Host, TEXT("Test_First")).Code, EPDRegionAccessCode::InvalidState);
	Mode->EndPlay(EEndPlayReason::Destroyed);
	TestTrue(TEXT("월드 종료 시 NPC 구독 해제"), Mode->RegionUnlockHandles.IsEmpty());
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
