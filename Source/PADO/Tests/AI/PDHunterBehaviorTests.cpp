#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Boss/Hunter/PDHunter.h"
#include "AI/Boss/Hunter/PDHunterAIController.h"
#include "AI/Boss/PDBossArena.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDPlayerState.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterBehaviorTest, "PADO.AI.Hunter.Behavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterSightBoundaryTest, "PADO.AI.Hunter.SightBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterMoveRecoveryTest, "PADO.AI.Hunter.MoveRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDHunterTestRules
{
	constexpr float Step = 0.1f;

	/** 사냥꾼과 전용 AIController. 자동 빙의가 없으면 직접 빙의시킨다. */
	APDHunterAIController* SpawnHunter(UWorld& World, const FActorSpawnParameters& Spawn, APDHunter*& OutHunter)
	{
		OutHunter = World.SpawnActor<APDHunter>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
		if (!OutHunter) return nullptr;
		APDHunterAIController* AI = Cast<APDHunterAIController>(OutHunter->GetController());
		if (!AI)
		{
			AI = World.SpawnActor<APDHunterAIController>(Spawn);
			if (AI) AI->Possess(OutHunter);
		}
		return AI;
	}

	ATPSCharacterBase* SpawnPossessedPlayer(UWorld& World, const FActorSpawnParameters& Spawn, const FVector& Location)
	{
		ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(&World, Location);
		APlayerController* Controller = World.SpawnActor<APlayerController>(Spawn);
		if (!Player || !Controller) return nullptr;
		Controller->Possess(Player);
		return Player;
	}

	/** Visibility 채널을 막는 벽. */
	AActor* SpawnWall(UWorld& World, const FActorSpawnParameters& Spawn, const FVector& Location, const FVector& Extent)
	{
		AActor* Wall = World.SpawnActor<AActor>(Spawn);
		if (!Wall) return nullptr;
		UBoxComponent* Box = NewObject<UBoxComponent>(Wall, TEXT("Wall"));
		Box->SetBoxExtent(Extent);
		Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Wall->SetRootComponent(Box);
		Box->RegisterComponent();
		Wall->SetActorLocation(Location);
		return Wall;
	}
}

/** 지각·NavMesh 없이 보이는 대상 목록과 시간만 넣어 대기→발견→추격→수색→귀환→재교전 판단을 검증한다. */
bool FPDHunterBehaviorTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("사냥꾼 시험 월드"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 시작 인원별 최대 체력.
	const float ExpectedMaxHealth[] = {1600.0f, 2720.0f, 3840.0f, 4960.0f};
	for (int32 Count = 1; Count <= 4; ++Count)
	{
		APDHunter* Sample = World->SpawnActor<APDHunter>(Spawn);
		UPDAbilitySystemComponent* SampleASC = Sample ? Sample->GetPDAbilitySystemComponent() : nullptr;
		if (!SampleASC || !Sample->InitializeForRaid(Count))
		{
			AddError(FString::Printf(TEXT("%d인 사냥꾼 초기화 실패"), Count));
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		TestEqual(FString::Printf(TEXT("%d인 최대 체력"), Count),
			SampleASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()), ExpectedMaxHealth[Count - 1]);
		Sample->Destroy();
	}

	APDHunter* Hunter = World->SpawnActor<APDHunter>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* PlayerA = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(2000, 0, 0));
	ATPSCharacterBase* PlayerB = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(300, 0, 0));
	APlayerController* ControllerA = World->SpawnActor<APlayerController>(Spawn);
	APlayerController* ControllerB = World->SpawnActor<APlayerController>(Spawn);
	if (!Hunter || !Park || !PlayerA || !PlayerB || !ControllerA || !ControllerB)
	{
		AddError(TEXT("사냥꾼 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDHunterAIController* AI = Cast<APDHunterAIController>(Hunter->GetController());
	if (!AI)
	{
		AI = World->SpawnActor<APDHunterAIController>(Spawn);
		if (AI) AI->Possess(Hunter);
	}
	UPDAbilitySystemComponent* HunterASC = Hunter->GetPDAbilitySystemComponent();
	if (!TestNotNull(TEXT("전용 AIController"), AI) || !TestNotNull(TEXT("사냥꾼 ASC"), HunterASC))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	ControllerA->Possess(PlayerA);
	ControllerB->Possess(PlayerB);
	// 기본 Box 5000의 1/4: 가로·세로 ±12.5m 공원.
	Park->SetActorScale3D(FVector(0.25f, 0.25f, 1.0f));
	Hunter->Park = Park;
	// 시작 위치 기록과 보스 공통의 피해 참여·사망 구독은 BeginPlay에서 연결된다.
	Hunter->DispatchBeginPlay();

	auto Run = [AI](const TArray<AActor*>& Visible, const float Seconds)
	{
		const int32 Steps = FMath::RoundToInt(Seconds / PDHunterTestRules::Step);
		for (int32 Index = 0; Index < Steps; ++Index) AI->UpdateBehavior(Visible, PDHunterTestRules::Step);
	};
	const TArray<AActor*> None;
	const TArray<AActor*> OnlyA = {PlayerA};
	const TArray<AActor*> Both = {PlayerA, PlayerB};

	Run(OnlyA, 1.0f);
	TestEqual(TEXT("레이드 초기화 전에는 발견해도 대기"), AI->GetBehavior(), EPDHunterBehavior::Idle);
	TestTrue(TEXT("1인 레이드 초기화"), Hunter->InitializeForRaid(1));

	// 공원 밖 플레이어는 보더라도 전투를 시작하지 않는다.
	Run(OnlyA, 1.0f);
	TestEqual(TEXT("공원 밖 목격은 대기 유지"), AI->GetBehavior(), EPDHunterBehavior::Idle);

	// 공원 안 30m 이내 0.5초 목격.
	PlayerA->SetActorLocation(FVector(1000, 0, 0));
	Run(OnlyA, 0.4f);
	TestEqual(TEXT("0.4초 목격은 대기"), AI->GetBehavior(), EPDHunterBehavior::Idle);
	Run(OnlyA, 0.1f);
	TestEqual(TEXT("0.5초 목격으로 추격"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	TestEqual(TEXT("교전 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Engaged);
	TestTrue(TEXT("발견한 플레이어가 표적"), AI->GetCurrentTarget() == PlayerA);

	// 더 가까운 플레이어가 생겨도 10초 유지.
	Run(Both, 9.4f);
	TestTrue(TEXT("유지시간 안에는 같은 표적"), AI->GetCurrentTarget() == PlayerA);
	Run(Both, 0.7f);
	TestTrue(TEXT("유지시간이 끝나면 가장 가까운 플레이어"), AI->GetCurrentTarget() == PlayerB);

	// 탈출·접속 종료로 조작할 수 없게 된 표적은 즉시 재선정한다.
	APlayerState* PlayerStateB = PlayerB->GetPlayerState();
	ControllerB->UnPossess();
	Run(Both, 0.1f);
	TestTrue(TEXT("표적 무효화 시 즉시 재선정"), AI->GetCurrentTarget() == PlayerA);
	TestTrue(TEXT("재선정 표적의 유지시간 시작"), AI->IsTargetLocked());

	// 시야 상실 → 마지막 목격 위치 수색 → 공원 귀환.
	Hunter->SetActorLocation(FVector(1500, 0, 0));
	Run(None, 0.1f);
	TestEqual(TEXT("시야 상실 시 수색"), AI->GetBehavior(), EPDHunterBehavior::Search);
	Run(None, 3.8f);
	TestEqual(TEXT("수색 시간 동안 수색 유지"), AI->GetBehavior(), EPDHunterBehavior::Search);
	Run(None, 0.3f);
	TestEqual(TEXT("찾지 못하면 귀환"), AI->GetBehavior(), EPDHunterBehavior::Return);
	TestEqual(TEXT("귀환 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Returning);
	Run(None, 3.0f);
	TestEqual(TEXT("경로 이동 실패에도 귀환을 다시 시도"), AI->GetBehavior(), EPDHunterBehavior::Return);

	// 귀환 중 유효 피격은 공격자와 재교전한다.
	UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(PlayerA->GetPlayerState())->GetPDAbilitySystemComponent();
	UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 10.0f, PlayerA);
	TestEqual(TEXT("귀환 중 피격으로 재교전"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	TestEqual(TEXT("재교전 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Engaged);
	TestTrue(TEXT("공격자가 표적"), AI->GetCurrentTarget() == PlayerA);
	TestEqual(TEXT("피해 반영"), HunterASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 1590.0f);
	TestEqual(TEXT("피해 참여 기록"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 10.0f);

	// 다시 놓치고 귀환을 마치면 체력은 유지하고 피해 참여만 정리한다.
	Run(None, 4.2f);
	TestEqual(TEXT("다시 귀환"), AI->GetBehavior(), EPDHunterBehavior::Return);
	Hunter->SetActorLocation(FVector::ZeroVector);
	Run(None, 0.1f);
	TestEqual(TEXT("귀환 완료 후 대기"), AI->GetBehavior(), EPDHunterBehavior::Idle);
	TestEqual(TEXT("대기 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Dormant);
	TestEqual(TEXT("귀환 후 남은 체력 유지"), HunterASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 1590.0f);
	TestEqual(TEXT("귀환 후 피해 참여 정리"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 0.0f);

	// 대기에서 다시 발견하면 남은 체력으로 재교전하고, 덫 반응용 우선 표적 전환은 유지시간을 다시 센다.
	Run(OnlyA, 0.5f);
	TestEqual(TEXT("재발견으로 재교전"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	// 시험용 PlayerController에는 PlayerState가 없어 재빙의가 몸의 PlayerState를 비운다. 실제 접속처럼 되돌린다.
	ControllerB->Possess(PlayerB);
	PlayerB->SetPlayerState(PlayerStateB);
	TestTrue(TEXT("우선 표적 전환"), AI->SetPriorityTarget(PlayerB));
	TestTrue(TEXT("우선 표적이 현재 표적"), AI->GetCurrentTarget() == PlayerB);
	Run(Both, 9.9f);
	TestTrue(TEXT("우선 표적도 10초 유지"), AI->GetCurrentTarget() == PlayerB);

	// 처치되면 행동을 멈춘다.
	UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 5000.0f, PlayerA);
	PDTestWorldUtils::AdvanceTimers(*World, 0.1f);
	TestEqual(TEXT("처치 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Dead);
	TestEqual(TEXT("처치 후 행동 정지"), AI->GetBehavior(), EPDHunterBehavior::Stopped);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 실제 수집 경로(RefreshBehavior → UPDAITargetSensingComponent::CollectVisibleTargets)로 시야 경계를 검증한다.
 * 한계: 지각 시스템의 Sight 쿼리는 시험 월드에서 돌지 않으므로, 감지 컴포넌트가 직접 수행하는
 * 시야 반경·시야각·Visibility 선 검사 경로만 사용한다. NavMesh 이동은 하지 않는다.
 */
bool FPDHunterSightBoundaryTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("시야 경계 시험 월드"), World)) return false;
	// 지각 컴포넌트가 시야 설정을 등록하려면 AI 지각 시스템이 있어야 한다. 컨트롤러 생성 전에 만든다.
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* PlayerA = SpawnPossessedPlayer(*World, Spawn, FVector(3500, 0, 0));
	if (!AI || !Park || !PlayerA)
	{
		AddError(TEXT("시야 경계 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	// 기본 Box: 가로·세로 ±50m 공원.
	Hunter->Park = Park;
	Hunter->DispatchBeginPlay();
	TestTrue(TEXT("1인 레이드 초기화"), Hunter->InitializeForRaid(1));
	auto Refresh = [AI](const float Seconds)
	{
		const int32 Steps = FMath::RoundToInt(Seconds / Step);
		for (int32 Index = 0; Index < Steps; ++Index) AI->RefreshBehavior(0.1f);
	};

	// 최초 발견은 30m 이내만. 공원 안 35m 플레이어는 보이더라도 교전하지 않는다.
	Refresh(1.0f);
	TestEqual(TEXT("공원 안 35m는 발견하지 않음"), AI->GetBehavior(), EPDHunterBehavior::Idle);
	PlayerA->SetActorLocation(FVector(2500, 0, 0));
	Refresh(0.5f);
	TestEqual(TEXT("25m 0.5초 목격으로 교전"), AI->GetBehavior(), EPDHunterBehavior::Chase);

	// 교전 중에는 발견 거리를 넘어 공원 밖으로 달아나도 가려지지 않으면 계속 본다.
	PlayerA->SetActorLocation(FVector(4500, 0, 0));
	Refresh(0.1f);
	TestTrue(TEXT("45m 표적을 계속 봄"), AI->IsTargetVisible());
	PlayerA->SetActorLocation(FVector(8000, 0, 0));
	Refresh(0.1f);
	TestFalse(TEXT("80m 위치는 공원 밖"), Hunter->IsInsidePark(PlayerA->GetActorLocation()));
	TestTrue(TEXT("공원 밖 80m 표적을 계속 봄"), AI->IsTargetVisible());
	TestEqual(TEXT("공원 밖 추격 유지"), AI->GetBehavior(), EPDHunterBehavior::Chase);

	// 실제로 가려지면 마지막 목격 위치를 수색한다.
	if (!SpawnWall(*World, Spawn, FVector(6000, 0, 0), FVector(50, 2000, 2000)))
	{
		AddError(TEXT("벽 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	PlayerA->SetActorLocation(FVector(8500, 0, 0));
	Refresh(0.1f);
	TestEqual(TEXT("벽에 가려지면 수색"), AI->GetBehavior(), EPDHunterBehavior::Search);
	TestTrue(TEXT("마지막 목격 위치는 가려지기 전 위치"),
		AI->TargetSensing->GetLastSeenLocation().Equals(FVector(8000, 0, 0), 1.0f));

	// 공원 참조가 없으면 보이는 플레이어가 있어도 시야로 교전을 시작하지 않고 경고를 남긴다. 피격 교전은 유지한다.
	APDHunter* Unassigned = nullptr;
	APDHunterAIController* UnassignedAI = SpawnHunter(*World, Spawn, Unassigned);
	ATPSCharacterBase* PlayerB = SpawnPossessedPlayer(*World, Spawn, FVector(1000, 0, 0));
	if (!UnassignedAI || !PlayerB)
	{
		AddError(TEXT("공원 미지정 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	// 첫 사냥꾼의 캡슐이 시야 선을 가리지 않도록 옆 줄에 둔다.
	Unassigned->SetActorLocation(FVector(0, 5000, 0));
	PlayerB->SetActorLocation(FVector(1000, 5000, 0));
	AddExpectedMessagePlain(TEXT("Hunter Park is not assigned"), ELogVerbosity::Warning);
	Unassigned->DispatchBeginPlay();
	TestTrue(TEXT("공원 미지정 사냥꾼 초기화"), Unassigned->InitializeForRaid(1));
	TestFalse(TEXT("공원 미지정이면 공원 안으로 보지 않음"), Unassigned->IsInsidePark(Unassigned->GetActorLocation()));
	for (int32 Index = 0; Index < 10; ++Index) UnassignedAI->RefreshBehavior(0.1f);
	TestEqual(TEXT("공원 미지정이면 시야 교전 없음"), UnassignedAI->GetBehavior(), EPDHunterBehavior::Idle);
	UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(PlayerB->GetPlayerState())->GetPDAbilitySystemComponent();
	UPDGE_Damage::ApplyDamage(*PlayerASC, *Unassigned->GetPDAbilitySystemComponent(), 10.0f, PlayerB);
	TestEqual(TEXT("공원 미지정이어도 유효 피격은 교전"), UnassignedAI->GetBehavior(), EPDHunterBehavior::Chase);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 이동 요청 완료·실패·중단과 재요청 간격, 다른 층 도착 판정을 행동 상태·교전 단계·피해 참여·재요청 예약으로 확인한다.
 * 한계: 시험 월드에는 NavMesh가 없어 이동 요청이 모두 즉시 실패하고 실제 경로 추종도 일어나지 않는다.
 * - 경로 추종이 진행 중인 상황은 요청 ID만 넣어 흉내 내고(SimulatePendingMove), 완료 알림은 OnMoveCompleted로 직접 보낸다.
 * - 경로 추종 컴포넌트가 실제로 움직이지 않았으므로 DidMoveReachGoal은 항상 거짓이다. 따라서 성공 알림은
 *   "부분 경로 끝 도착"과 같은 경우가 되고, 완전한 경로로 도착한 경우(즉시 재추격)는 이 시험으로 확인하지 못한다.
 */
bool FPDHunterMoveRecoveryTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("이동 복구 시험 월드"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* PlayerA = SpawnPossessedPlayer(*World, Spawn, FVector(1000, 0, 0));
	if (!AI || !Park || !PlayerA)
	{
		AddError(TEXT("이동 복구 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Hunter->Park = Park;
	Hunter->DispatchBeginPlay();
	TestTrue(TEXT("1인 레이드 초기화"), Hunter->InitializeForRaid(1));
	auto Run = [AI](const TArray<AActor*>& Visible, const float Seconds)
	{
		const int32 Steps = FMath::RoundToInt(Seconds / Step);
		for (int32 Index = 0; Index < Steps; ++Index) AI->UpdateBehavior(Visible, Step);
	};
	// 방금 보낸 이동 요청이 경로 추종으로 진행 중인 것처럼 만든다. 요청을 보낸 직후에만 부른다.
	auto SimulatePendingMove = [AI](const uint32 RequestID)
	{
		AI->ActiveMoveRequestID = FAIRequestID(RequestID);
		AI->bMoveEnded = false;
	};
	const TArray<AActor*> None;
	const TArray<AActor*> OnlyA = {PlayerA};
	const FPathFollowingResult Aborted(FPathFollowingResultFlags::UserAbort);
	const FPathFollowingResult Success(FPathFollowingResultFlags::Success);

	Run(OnlyA, 0.5f);
	TestEqual(TEXT("교전 시작"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	// 교전 중 피격은 표적을 바꾸지 않고 피해 참여만 남긴다. 귀환 완료 판정 확인에 쓴다.
	UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(PlayerA->GetPlayerState())->GetPDAbilitySystemComponent();
	UPDGE_Damage::ApplyDamage(*PlayerASC, *Hunter->GetPDAbilitySystemComponent(), 10.0f, PlayerA);
	TestEqual(TEXT("피해 참여 기록"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 10.0f);

	// 추격: 사거리 밖 표적으로 추격 요청을 보낸 뒤, 목적지 도착이 아닌 성공 알림(부분 경로 끝)을 받으면
	// 표적이 여전히 사거리 밖이므로 재요청 간격을 두고, 그동안 다시 요청하지 않는다.
	PlayerA->SetActorLocation(FVector(5000, 0, 0));
	Run(OnlyA, 0.1f);
	SimulatePendingMove(70);
	Run(OnlyA, 0.5f);
	TestEqual(TEXT("추격 이동 중에는 재요청 예약 없음"), AI->NextChaseMoveTime, 0.0f);
	AI->OnMoveCompleted(FAIRequestID(69), Success);
	Run(OnlyA, 0.1f);
	TestEqual(TEXT("이전 요청의 완료는 무시"), AI->NextChaseMoveTime, 0.0f);
	AI->OnMoveCompleted(FAIRequestID(70), Success);
	Run(OnlyA, 0.1f);
	const float ChaseRetry = AI->NextChaseMoveTime;
	TestTrue(TEXT("부분 경로 끝에서 사거리 밖이면 재요청 대기"), ChaseRetry > AI->BehaviorTime);
	Run(OnlyA, 0.7f);
	TestEqual(TEXT("대기 중에는 다시 요청하지 않음"), AI->NextChaseMoveTime, ChaseRetry);
	Run(OnlyA, 0.5f);
	TestTrue(TEXT("대기 후 다시 요청하고 다음 대기를 둠"), AI->NextChaseMoveTime > ChaseRetry);
	TestEqual(TEXT("추격 유지"), AI->GetBehavior(), EPDHunterBehavior::Chase);

	// 수색: 이동 중에는 수색 시간을 세지 않고, 이전 요청의 완료와 위층의 같은 수평 위치는 도착이 아니다.
	Hunter->SetActorLocation(FVector(2000, 0, 0));
	Run(None, 0.1f);
	TestEqual(TEXT("시야 상실 시 수색"), AI->GetBehavior(), EPDHunterBehavior::Search);
	SimulatePendingMove(77);
	Run(None, 4.1f);
	TestEqual(TEXT("이동 중에는 수색을 끝내지 않음"), AI->GetBehavior(), EPDHunterBehavior::Search);
	AI->OnMoveCompleted(FAIRequestID(76), Success);
	Run(None, 4.1f);
	TestEqual(TEXT("이전 요청의 완료로 수색을 진행하지 않음"), AI->GetBehavior(), EPDHunterBehavior::Search);
	Hunter->SetActorLocation(FVector(5000, 0, 400));
	Run(None, 4.1f);
	TestEqual(TEXT("마지막 목격 위치 바로 위층은 도착이 아님"), AI->GetBehavior(), EPDHunterBehavior::Search);
	// 현재 요청이 중단되면 더 다가가지 못한 자리에서 살핀 뒤 귀환한다.
	AI->OnMoveCompleted(FAIRequestID(77), Aborted);
	// 귀환 요청을 보낸 바로 그 판단에서 멈춰야 진행 중인 귀환 이동을 흉내 낼 수 있다.
	for (int32 Index = 0; Index < 41 && AI->GetBehavior() != EPDHunterBehavior::Return; ++Index)
	{
		AI->UpdateBehavior(None, Step);
	}
	TestEqual(TEXT("중단된 자리에서 수색 후 귀환"), AI->GetBehavior(), EPDHunterBehavior::Return);
	TestEqual(TEXT("귀환 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Returning);

	// 귀환: 방금 보낸 귀환 요청이 진행 중이면 재요청을 예약하지 않는다.
	SimulatePendingMove(78);
	Run(None, 1.0f);
	TestEqual(TEXT("귀환 이동 중에는 재요청 예약 없음"), AI->NextReturnMoveTime, 0.0f);
	// 집에서 먼 성공 알림(부분 경로 끝)은 귀환 완료가 아니다. 피해 참여를 유지하고 재요청 간격을 둔다.
	AI->OnMoveCompleted(FAIRequestID(78), Success);
	Run(None, 0.1f);
	TestEqual(TEXT("집에서 먼 성공 알림으로 귀환을 끝내지 않음"), AI->GetBehavior(), EPDHunterBehavior::Return);
	TestEqual(TEXT("귀환 단계 유지"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Returning);
	TestEqual(TEXT("귀환 전에는 피해 참여 유지"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 10.0f);
	const float ReturnRetry = AI->NextReturnMoveTime;
	TestTrue(TEXT("부분 경로 끝에서 재요청 대기"), ReturnRetry > AI->BehaviorTime);
	Run(None, 1.5f);
	TestEqual(TEXT("대기 중에는 다시 요청하지 않음"), AI->NextReturnMoveTime, ReturnRetry);
	Run(None, 0.8f);
	TestTrue(TEXT("대기 후 다시 요청하고 다음 대기를 둠"), AI->NextReturnMoveTime > ReturnRetry);

	// 시작 위치 바로 위층은 귀환 완료가 아니다. 같은 층의 시작 위치에 도착해야 귀환을 마친다.
	Hunter->SetActorLocation(FVector(0, 0, 400));
	Run(None, 0.1f);
	TestEqual(TEXT("시작 위치 위층에서는 귀환 유지"), AI->GetBehavior(), EPDHunterBehavior::Return);
	TestEqual(TEXT("위층에서는 피해 참여 유지"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 10.0f);
	Hunter->SetActorLocation(FVector::ZeroVector);
	Run(None, 0.1f);
	TestEqual(TEXT("시작 위치 도착으로 귀환 종료"), AI->GetBehavior(), EPDHunterBehavior::Idle);
	TestEqual(TEXT("대기 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Dormant);
	TestEqual(TEXT("귀환 완료 후 피해 참여 정리"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 0.0f);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
