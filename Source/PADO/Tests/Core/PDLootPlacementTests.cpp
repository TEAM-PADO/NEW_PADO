#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Raid/PDLootPlacementComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLootPlacementTest, "PADO.Core.Raid.LootPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 건물별 공간 제한과 중복 알림을 검사합니다. */
bool FPDLootPlacementTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("상자 배치 시험 월드"), World)) { return false; }
	UPDLootPlacementSettings* Settings = GetMutableDefault<UPDLootPlacementSettings>();
	const TArray<FPDLootBuildingRule> OriginalRules = Settings->BuildingRules;
	Settings->BuildingRules.Reset();
	FPDLootBuildingRule Rule;
	Rule.BuildingClass = AStaticMeshActor::StaticClass();
	Rule.BoxClass = APDLootBoxActor::StaticClass();
	FPDLootCountRange FixedRange;
	FixedRange.MinBoxCount = 2;
	FixedRange.MaxBoxCount = 2;
	Rule.PlayerCountRanges.Init(FixedRange, 4);
	FPDLootCountRange FoundRange;
	TestFalse(TEXT("범위를 벗어난 시작 인원 거절"), Rule.TryGetCountRange(5, FoundRange));
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		Rule.PlayerCountRanges[Players - 1].MinBoxCount = Players;
		Rule.PlayerCountRanges[Players - 1].MaxBoxCount = Players + 2;
	}
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		TestTrue(TEXT("시작 인원별 범위 조회"), Rule.TryGetCountRange(Players, FoundRange));
		TestEqual(TEXT("해당 인원의 최소값"), FoundRange.MinBoxCount, Players);
		TestEqual(TEXT("해당 인원의 최대값"), FoundRange.MaxBoxCount, Players + 2);
	}
	Rule.PlayerCountRanges[0].MinBoxCount = 0;
	TestFalse(TEXT("빈 건물 허용 범위 거절"), Rule.TryGetCountRange(1, FoundRange));
	Rule.PlayerCountRanges.Init(FixedRange, 4);
	Rule.PlayerCountRanges[0].MaxBoxCount = 1;
	TestFalse(TEXT("최소보다 작은 최대 거절"), Rule.TryGetCountRange(1, FoundRange));
	Rule.PlayerCountRanges.Init(FixedRange, 3);
	TestFalse(TEXT("인원별 범위 누락 거절"), Rule.TryGetCountRange(1, FoundRange));
	Rule.PlayerCountRanges.Init(FixedRange, 4);
	Settings->BuildingRules.Add(Rule);

	for (int32 BuildingIndex = 0; BuildingIndex < 2; ++BuildingIndex)
	{
		AActor* Building = World->SpawnActor<AStaticMeshActor>();
		for (int32 CandidateIndex = 0; CandidateIndex < 3; ++CandidateIndex)
		{
			USceneComponent* Candidate = NewObject<USceneComponent>(Building);
			Building->AddInstanceComponent(Candidate);
			Candidate->RegisterComponent();
			Candidate->SetWorldLocation(FVector(BuildingIndex * 1000.0, CandidateIndex * 150.0, 300.0));
			Candidate->ComponentTags = {TEXT("LootCandidate"), TEXT("LootCandidate.Schema=1"),
				FName(*FString::Printf(TEXT("LootCandidate.Id=Candidate%d"), CandidateIndex)),
				FName(*FString::Printf(TEXT("LootCandidate.Area=Room%d"), CandidateIndex == 2 ? 1 : 0)),
				TEXT("LootCandidate.MaxPerArea=1")};
		}
	}
	AActor* Owner = World->SpawnActor<AActor>();
	UPDLootPlacementComponent* Placement = NewObject<UPDLootPlacementComponent>(Owner);
	Placement->RegisterComponent();
	const FGuid RaidId = FGuid::NewGuid();
	Placement->HandleRaidStarted(FGuid(), 2);
	Placement->HandleRaidStarted(RaidId, 0);
	int32 InvalidCount = 0;
	for (TActorIterator<APDLootBoxActor> It(World); It; ++It) { ++InvalidCount; }
	TestEqual(TEXT("유효하지 않은 레이드 정보는 생성하지 않음"), InvalidCount, 0);
	Placement->HandleRaidStarted(RaidId, 2);
	Placement->HandleRaidStarted(RaidId, 1);
	int32 Count = 0;
	int32 SecondAreaCount = 0;
	for (TActorIterator<APDLootBoxActor> It(World); It; ++It)
	{
		++Count;
		if (FMath::IsNearlyEqual(It->GetActorLocation().Y, 300.0)) { ++SecondAreaCount; }
		TestTrue(TEXT("배분 전 상자는 비어 있음"), It->GetLootContainer()->GetContainer().IsEmpty());
		TestTrue(TEXT("서버 상자 복제"), It->GetIsReplicated());
	}
	TestEqual(TEXT("두 건물 각각 서로 다른 두 공간에 생성"), Count, 4);
	TestEqual(TEXT("각 건물의 두 번째 공간에서도 하나씩 선택"), SecondAreaCount, 2);
	Placement->HandleRaidStarted(RaidId, 2);
	int32 RepeatedCount = 0;
	for (TActorIterator<APDLootBoxActor> It(World); It; ++It) { ++RepeatedCount; }
	TestEqual(TEXT("같은 레이드 알림은 재생성하지 않음"), RepeatedCount, Count);
	if (OriginalRules.Num() > 0)
	{
		UClass* ActualBoxClass = OriginalRules[0].BoxClass.LoadSynchronous();
		if (TestNotNull(TEXT("실제 보급 상자 BP 로드"), ActualBoxClass))
		{
			Settings->BuildingRules[0].BoxClass = ActualBoxClass;
			Settings->BuildingRules[0].PlayerCountRanges.Init(FPDLootCountRange(), 4);
			Placement->HandleRaidStarted(FGuid::NewGuid(), 2);
			int32 ActualBoxes = 0;
			for (TActorIterator<APDLootBoxActor> It(World); It; ++It)
			{
				if (!It->IsA(ActualBoxClass)) { continue; }
				++ActualBoxes;
				FVector Origin, Extent;
				It->GetActorBounds(false, Origin, Extent);
				TestTrue(TEXT("실제 메시 하단이 후보의 바닥 높이에 맞음"), FMath::IsNearlyEqual(Origin.Z - Extent.Z, 300.0, 0.1));
			}
			TestEqual(TEXT("실제 보급 상자도 건물별로 한 개 생성"), ActualBoxes, 2);
		}
	}
	/** @brief 실제 생성에서도 인원별 범위와 건물별 독립 추첨을 확인합니다. */
	for (TActorIterator<APDLootBoxActor> It(World); It; ++It) { It->Destroy(); }
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		TInlineComponentArray<USceneComponent*> Components(*It);
		const USceneComponent* FirstCandidate = nullptr;
		for (const USceneComponent* Component : Components)
		{
			if (Component->ComponentHasTag(TEXT("LootCandidate"))) { FirstCandidate = Component; break; }
		}
		if (!FirstCandidate) { continue; }
		const double BuildingX = FirstCandidate->GetComponentLocation().X;
		for (int32 AreaIndex = 2; AreaIndex < 6; ++AreaIndex)
		{
			USceneComponent* Candidate = NewObject<USceneComponent>(*It);
			It->AddInstanceComponent(Candidate);
			Candidate->RegisterComponent();
			Candidate->SetWorldLocation(FVector(BuildingX, (AreaIndex + 1) * 150.0, 300.0));
			Candidate->ComponentTags = {TEXT("LootCandidate"), TEXT("LootCandidate.Schema=1"),
				FName(*FString::Printf(TEXT("LootCandidate.Id=Extra%d"), AreaIndex)),
				FName(*FString::Printf(TEXT("LootCandidate.Area=Room%d"), AreaIndex)), TEXT("LootCandidate.MaxPerArea=1")};
		}
	}
	Settings->BuildingRules[0].BoxClass = APDLootBoxActor::StaticClass();
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		Settings->BuildingRules[0].PlayerCountRanges[Players - 1].MinBoxCount = Players;
		Settings->BuildingRules[0].PlayerCountRanges[Players - 1].MaxBoxCount = Players + 2;
	}
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		for (int32 Trial = 0; Trial < 4; ++Trial)
		{
			Placement->HandleRaidStarted(FGuid::NewGuid(), Players);
			TArray<APDLootBoxActor*> Boxes;
			int32 BuildingCounts[2] = {0, 0};
			TSet<FVector> Positions;
			for (TActorIterator<APDLootBoxActor> It(World); It; ++It)
			{
				Boxes.Add(*It);
				const FVector Position = It->GetActorLocation();
				++BuildingCounts[FMath::IsNearlyZero(Position.X) ? 0 : 1];
				TestFalse(TEXT("같은 건물의 같은 공간은 중복 생성하지 않음"), Positions.Contains(Position));
				Positions.Add(Position);
			}
			for (int32 BuildingCount : BuildingCounts)
			{
				TestTrue(TEXT("모든 건물의 생성 수가 해당 시작 인원 범위 안에 있음"),
					BuildingCount >= Players && BuildingCount <= Players + 2);
			}
			for (APDLootBoxActor* Box : Boxes) { Box->Destroy(); }
		}
	}
	Settings->BuildingRules = OriginalRules;
	TestTrue(TEXT("실제 상자 배치 건물 설정이 존재함"), !OriginalRules.IsEmpty());
	for (int32 RuleIndex = 0; RuleIndex < OriginalRules.Num(); ++RuleIndex)
	{
		const FPDLootBuildingRule& ConfiguredRule = OriginalRules[RuleIndex];
		for (int32 Players = 1; Players <= 4; ++Players)
		{
			TestTrue(TEXT("실제 설정의 1~4인 범위 유효"), ConfiguredRule.TryGetCountRange(Players, FoundRange));
		}
		UClass* BuildingClass = ConfiguredRule.BuildingClass.LoadSynchronous();
		TestNotNull(TEXT("실제 건물 BP 로드"), BuildingClass);
		TestNotNull(TEXT("시험 상자 BP 로드"), ConfiguredRule.BoxClass.LoadSynchronous());
		if (!BuildingClass) { continue; }
		const FVector Location(100000.0 + RuleIndex * 50000.0, 100000.0, 10000.0);
		AActor* Building = World->SpawnActor<AActor>(BuildingClass, Location, FRotator::ZeroRotator);
		if (!TestNotNull(TEXT("실제 건물 BP 생성"), Building)) { continue; }
		int32 Candidates = 0;
		TInlineComponentArray<USceneComponent*> ActualComponents(Building);
		for (const USceneComponent* Component : ActualComponents)
		{
			if (Component && Component->ComponentHasTag(TEXT("LootCandidate"))) { ++Candidates; }
		}
		int32 RequiredCandidates = 1;
		for (const auto& Range : ConfiguredRule.PlayerCountRanges) RequiredCandidates=FMath::Max(RequiredCandidates,Range.MaxBoxCount);
		TestTrue(TEXT("건물 BP에 설정된 최대 상자를 배치할 후보가 있음"), Candidates>=RequiredCandidates);
	}
	/** @brief 실제 건물 BP에서 각 인원 범위의 최대 수량까지 배치할 공간이 있는지 확인합니다. */
	for (FPDLootBuildingRule& ConfiguredRule : Settings->BuildingRules)
	{
		for (FPDLootCountRange& Range : ConfiguredRule.PlayerCountRanges) { Range.MinBoxCount = Range.MaxBoxCount; }
	}
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		int32 ExpectedBoxes = 0;
		for (const FPDLootBuildingRule& ConfiguredRule : Settings->BuildingRules)
		{
			if (ConfiguredRule.TryGetCountRange(Players, FoundRange)) { ExpectedBoxes += FoundRange.MaxBoxCount; }
		}
		Placement->HandleRaidStarted(FGuid::NewGuid(), Players);
		TArray<APDLootBoxActor*> Boxes;
		for (TActorIterator<APDLootBoxActor> It(World); It; ++It) { Boxes.Add(*It); }
		TestEqual(TEXT("모든 실제 건물 BP에서 인원별 최대 수량 배치"), Boxes.Num(), ExpectedBoxes);
		for (APDLootBoxActor* Box : Boxes) { Box->Destroy(); }
	}
	Settings->BuildingRules = OriginalRules;
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
