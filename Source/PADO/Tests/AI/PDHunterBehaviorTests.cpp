#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Boss/Hunter/PDHunter.h"
#include "AI/Boss/Hunter/PDHunterAIController.h"
#include "AI/Boss/Hunter/PDHunterCombatComponent.h"
#include "AI/Boss/Hunter/PDHunterTrap.h"
#include "AI/Boss/Hunter/PDHunterTrapComponent.h"
#include "AI/Boss/PDBossArena.h"
#include "Misc/ScopeExit.h"
#include "AI/Components/PDAIThreatMemoryComponent.h"
#include "AI/Components/PDAISearchSweepComponent.h"
#include "Tests/AI/PDSearchSweepTestDriver.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDPlayerState.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AIPerceptionComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterBehaviorTest, "PADO.AI.Hunter.Behavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterSightBoundaryTest, "PADO.AI.Hunter.SightBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterMoveRecoveryTest, "PADO.AI.Hunter.MoveRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterStateTreeTransitionTest, "PADO.AI.Hunter.StateTreeTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDHunterTestRules
{
	constexpr float Step = 0.1f;

	/**
	 * 사냥꾼과 전용 AIController. 판단 시험은 ST_Hunter를 시작하지 않는다.
	 * ST_Hunter의 실행 문맥은 BP_PDHunter라서 C++ 사냥꾼으로 시작하면 문맥 오류만 남고 트리는 돌지 않는다.
	 * 자동 빙의를 끄고 시험용 컨트롤러로 직접 빙의시킨다(공격 시험과 같은 방식).
	 */
	APDHunterAIController* SpawnHunter(UWorld& World, const FActorSpawnParameters& Spawn, APDHunter*& OutHunter)
	{
		OutHunter = World.SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform::Identity, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!OutHunter) return nullptr;
		OutHunter->AutoPossessAI = EAutoPossessAI::Disabled;
		OutHunter->FinishSpawning(FTransform::Identity);
		APDHunterAIController* AI = World.SpawnActorDeferred<APDHunterAIController>(APDHunterAIController::StaticClass(),
			FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!AI) return nullptr;
		AI->SetSkipStateTreeStartForTests(true);
		AI->FinishSpawning(FTransform::Identity);
		AI->Possess(OutHunter);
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

/**
 * StateTree 실행기 대신 ST_Hunter의 전환 표와 순서(판단 → 전환 조건 평가 → 상태 진입)를 따라 한다.
 * 같은 상태 안에서는 위에 있는 전환이 먼저다. 전환 표가 바뀌면 ST_Hunter와 함께 고친다.
 */
struct FPDHunterTestDriver
{
	using ESignal = EPDHunterTransitionSignal;
	using EState = EPDHunterBehavior;

	static void Transition(APDHunterAIController& AI)
	{
		switch (AI.GetBehavior())
		{
		case EState::Idle:
			if (AI.HasTransitionSignal(ESignal::CombatRequested)) AI.EnterStateTreeBehavior(EState::Chase);
			break;
		case EState::Chase:
			if (AI.HasTransitionSignal(ESignal::TargetLost)) AI.EnterStateTreeBehavior(EState::Search);
			break;
		case EState::Search:
			if (AI.HasTransitionSignal(ESignal::CombatRequested)) AI.EnterStateTreeBehavior(EState::Chase);
			else if (AI.HasTransitionSignal(ESignal::SearchFinished)) AI.EnterStateTreeBehavior(EState::Return);
			break;
		case EState::Return:
			if (AI.HasTransitionSignal(ESignal::CombatRequested)) AI.EnterStateTreeBehavior(EState::Chase);
			else if (AI.HasTransitionSignal(ESignal::ArrivedHome)) AI.EnterStateTreeBehavior(EState::Idle);
			break;
		default:
			break;
		}
	}

	/** 보이는 대상 목록을 직접 넣어 한 번 판단하고 전환한다. */
	static void Step(APDHunterAIController& AI, const TArray<AActor*>& Visible, const float DeltaSeconds)
	{
		AI.UpdateBehavior(Visible, DeltaSeconds);
		Transition(AI);
	}

	/** 감지 컴포넌트의 실제 수집 경로로 한 번 판단하고 전환한다. */
	static void Refresh(APDHunterAIController& AI, const float DeltaSeconds)
	{
		AI.RefreshBehavior(DeltaSeconds);
		Transition(AI);
	}
};

/**
 * 지각·NavMesh 없이 보이는 대상 목록과 시간만 넣어 대기→발견→추격→수색→귀환→재교전 판단을 검증한다.
 * 전환은 FPDHunterTestDriver가 판단마다 ST_Hunter 전환 표로 적용한다.
 */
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
		APDHunter* Sample = nullptr;
		APDHunterAIController* SampleAI = PDHunterTestRules::SpawnHunter(*World, Spawn, Sample);
		UPDAbilitySystemComponent* SampleASC = Sample ? Sample->GetPDAbilitySystemComponent() : nullptr;
		if (!SampleAI || !SampleASC || !Sample->InitializeForRaid(Count))
		{
			AddError(FString::Printf(TEXT("%d인 사냥꾼 초기화 실패"), Count));
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		TestEqual(FString::Printf(TEXT("%d인 최대 체력"), Count),
			SampleASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()), ExpectedMaxHealth[Count - 1]);
		Sample->Destroy();
		SampleAI->Destroy();
	}

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = PDHunterTestRules::SpawnHunter(*World, Spawn, Hunter);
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
		for (int32 Index = 0; Index < Steps; ++Index) FPDHunterTestDriver::Step(*AI, Visible, PDHunterTestRules::Step);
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

	// 더 가까운 플레이어(3m, 근접 위협)가 생겨도 교전 시작 후 최소 유지시간(2초)은 유지하고, 그 뒤 재평가에서 바꾼다.
	Run(Both, 1.8f);
	TestTrue(TEXT("최소 유지시간 안에는 같은 표적"), AI->GetCurrentTarget() == PlayerA);
	Run(Both, 1.0f);
	TestTrue(TEXT("유지시간 뒤 점수가 충분히 높은 근접 플레이어로 전환"), AI->GetCurrentTarget() == PlayerB);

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

	// 귀환 중 유효 피격은 교전 요청을 남기고, 다음 전환에서 공격자와 재교전한다.
	UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(PlayerA->GetPlayerState())->GetPDAbilitySystemComponent();
	UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 10.0f, PlayerA);
	FPDHunterTestDriver::Transition(*AI);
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

	// 대기에서 다시 발견하면 남은 체력으로 재교전한다. 덫 반응용 우선 표적 전환은 일반 유지시간을 세지 않는다.
	Run(OnlyA, 0.5f);
	TestEqual(TEXT("재발견으로 재교전"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	// 시험용 PlayerController에는 PlayerState가 없어 재빙의가 몸의 PlayerState를 비운다. 실제 접속처럼 되돌린다.
	ControllerB->Possess(PlayerB);
	PlayerB->SetPlayerState(PlayerStateB);
	TestTrue(TEXT("우선 표적 전환"), AI->SetPriorityTarget(PlayerB));
	TestTrue(TEXT("우선 표적이 현재 표적"), AI->GetCurrentTarget() == PlayerB);
	TestFalse(TEXT("우선 표적 전환은 일반 유지시간을 세지 않음"), AI->IsTargetLocked());
	Run(Both, 3.0f);
	TestTrue(TEXT("재평가에서도 점수가 높은 우선 표적 유지"), AI->GetCurrentTarget() == PlayerB);

	// 처치되면 행동을 멈춘다.
	UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 5000.0f, PlayerA);
	PDTestWorldUtils::AdvanceTimers(*World, 0.1f);
	TestEqual(TEXT("처치 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Dead);
	TestEqual(TEXT("처치 후 행동 정지"), AI->GetBehavior(), EPDHunterBehavior::Stopped);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 실제 수집 경로(RefreshBehavior → UPDAIThreatMemoryComponent::SenseUpdate)로 시야 경계를 검증한다.
 * 전환은 FPDHunterTestDriver가 판단마다 적용한다.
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
		for (int32 Index = 0; Index < Steps; ++Index) FPDHunterTestDriver::Refresh(*AI, Step);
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
		AI->ThreatMemory->GetLastSeenLocation(PlayerA).Equals(FVector(8000, 0, 0), 1.0f));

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
	for (int32 Index = 0; Index < 10; ++Index) FPDHunterTestDriver::Refresh(*UnassignedAI, Step);
	TestEqual(TEXT("공원 미지정이면 시야 교전 없음"), UnassignedAI->GetBehavior(), EPDHunterBehavior::Idle);
	UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(PlayerB->GetPlayerState())->GetPDAbilitySystemComponent();
	UPDGE_Damage::ApplyDamage(*PlayerASC, *Unassigned->GetPDAbilitySystemComponent(), 10.0f, PlayerB);
	FPDHunterTestDriver::Transition(*UnassignedAI);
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
		for (int32 Index = 0; Index < Steps; ++Index) FPDHunterTestDriver::Step(*AI, Visible, Step);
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
		FPDHunterTestDriver::Step(*AI, None, Step);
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

/**
 * 상태별 태스크의 전환 시점. StateTree가 프레임마다 하는 순서(현재 상태 태스크 갱신 → 전환 조건 평가 → 상태 진입)를
 * TickStateTreeBehavior·FPDHunterTestDriver::Transition으로 따라 한다. 감지는 실제 수집 경로(시야 반경·시야각·선 검사)다.
 * 한 프레임은 0.05초라 판단(0.1초)은 두 프레임마다 한 번 일어나고, 그 사이 프레임에도 전환 조건을 평가한다.
 * 한계: StateTree 에셋과 실행기는 쓰지 않는다. 실제 트리의 연결·트리거 설정은 PIE로 확인한다.
 * NavMesh가 없어 이동 요청은 모두 즉시 실패한다.
 * 시험 무기를 들지 않으므로 공격은 공격 단계가 대기로 남는지만 확인한다.
 */
bool FPDHunterStateTreeTransitionTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	using ESignal = EPDHunterTransitionSignal;
	using EState = EPDHunterBehavior;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("StateTree 전환 시험 월드"), World)) return false;
	// 감지 컴포넌트가 시야 설정을 쓰려면 AI 지각 시스템이 있어야 한다. 컨트롤러 생성 전에 만든다.
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* PlayerA = SpawnPossessedPlayer(*World, Spawn, FVector(-1000, 0, 0));
	ATPSCharacterBase* PlayerB = SpawnPossessedPlayer(*World, Spawn, FVector(-1000, 300, 0));
	if (!AI || !Park || !PlayerA || !PlayerB)
	{
		AddError(TEXT("StateTree 전환 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	// 기본 Box 5000의 1/4: 가로·세로 ±12.5m 공원.
	Park->SetActorScale3D(FVector(0.25f, 0.25f, 1.0f));
	Hunter->Park = Park;
	Hunter->DispatchBeginPlay();
	UPDAbilitySystemComponent* HunterASC = Hunter->GetPDAbilitySystemComponent();
	UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(PlayerA->GetPlayerState())->GetPDAbilitySystemComponent();
	const UPDHunterCombatComponent* Combat = Hunter->GetCombatComponent();

	// 사냥꾼은 +X를 본다. 앞은 시야 안, 뒤(-X)는 시야각 밖이다. 플레이어는 사냥꾼 기준으로 둔다.
	auto Place = [Hunter](AActor* Player, const float Forward, const float Side)
	{
		Player->SetActorLocation(Hunter->GetActorLocation() + FVector(Forward, Side, 0.0f));
	};
	auto Transition = [AI]() { FPDHunterTestDriver::Transition(*AI); };
	// StateTree 한 프레임. 판단이 일어났으면 참. bEvaluate가 거짓이면 전환을 보류한다(전환 지연·다른 조건 대기와 같은 상황).
	// 중복 판단 방지는 시험의 프레임 번호로 확인한다. 엔진 전역 프레임 번호는 건드리지 않는다.
	constexpr float Frame = 0.05f;
	uint64 FrameNumber = 1;
	auto Tick = [AI, &Transition, &FrameNumber](const bool bEvaluate)
	{
		const float Before = AI->BehaviorTime;
		AI->TickStateTreeBehaviorAtFrame(AI->GetBehavior(), Frame, ++FrameNumber);
		if (bEvaluate) Transition();
		return AI->BehaviorTime != Before;
	};
	auto RunSteps = [&Tick](const int32 Steps, const bool bEvaluate)
	{
		for (int32 Done = 0, Guard = 0; Done < Steps && Guard < Steps * 4; ++Guard)
		{
			if (Tick(bEvaluate)) ++Done;
		}
	};

	// 시작 상태 진입. 이미 대기라 시작 동작은 다시 하지 않는다.
	TestTrue(TEXT("대기 상태 진입"), AI->EnterStateTreeBehavior(EState::Idle));
	TestEqual(TEXT("대기 상태"), AI->GetBehavior(), EState::Idle);

	// 갱신 주기와 중복 방지: 같은 프레임의 두 번째 호출과 다른 상태 태스크(부모 상태 등)의 호출은 판단하지 않는다.
	{
		const float Before = AI->BehaviorTime;
		++FrameNumber;
		AI->TickStateTreeBehaviorAtFrame(EState::Idle, 0.1f, FrameNumber);
		AI->TickStateTreeBehaviorAtFrame(EState::Idle, 0.1f, FrameNumber);
		AI->TickStateTreeBehaviorAtFrame(EState::Search, 0.1f, ++FrameNumber);
		TestEqual(TEXT("한 프레임에 한 번, 현재 상태 태스크만 판단"), AI->BehaviorTime, Before + 0.1f);
	}

	// 레이드 초기화 전에는 공원 안 발견도 교전 신호가 없다.
	Place(PlayerA, 1000, 0);
	RunSteps(10, true);
	TestEqual(TEXT("초기화 전 대기"), AI->GetBehavior(), EState::Idle);
	TestFalse(TEXT("초기화 전 교전 신호 없음"), AI->HasTransitionSignal(ESignal::CombatRequested));
	TestTrue(TEXT("1인 레이드 초기화"), Hunter->InitializeForRaid(1));
	// 공원 밖으로 한 번 벗어나 연속 목격 시간을 처음부터 센다.
	Place(PlayerA, 2000, 0);
	RunSteps(2, true);
	TestEqual(TEXT("공원 밖 목격은 대기"), AI->GetBehavior(), EState::Idle);
	Place(PlayerA, 1000, 0);
	RunSteps(4, true);
	TestEqual(TEXT("0.4초 목격은 대기"), AI->GetBehavior(), EState::Idle);

	// 대기 → 교전: 판단은 신호만 내고, 교전 단계 전환과 표적 결정은 교전 상태 진입이 한다.
	RunSteps(1, false);
	TestTrue(TEXT("0.5초 목격으로 교전 신호"), AI->HasTransitionSignal(ESignal::CombatRequested));
	TestEqual(TEXT("C++은 상태를 바꾸지 않음"), AI->GetBehavior(), EState::Idle);
	TestEqual(TEXT("진입 전에는 대기 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Dormant);
	TestNull(TEXT("진입 전에는 표적 없음"), AI->GetCurrentTarget());
	Transition();
	TestEqual(TEXT("교전 상태 진입"), AI->GetBehavior(), EState::Chase);
	TestEqual(TEXT("교전 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Engaged);
	TestTrue(TEXT("요청 표적으로 교전"), AI->GetCurrentTarget() == PlayerA);
	TestFalse(TEXT("진입하면 신호를 지움"), AI->HasTransitionSignal(ESignal::CombatRequested));
	// 교전 중 피격은 상태를 바꾸지 않고 피해 참여만 남긴다. 이후 귀환 정리 확인에 쓴다.
	UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 10.0f, PlayerA);
	TestEqual(TEXT("교전 중 피해 참여"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 10.0f);

	// 교전 → 수색: 시야를 잃은 판단에서 신호만 내고, 수색 진입이 마지막 목격 위치로 간다.
	Place(PlayerA, -1000, 0);
	RunSteps(1, false);
	TestTrue(TEXT("시야 상실 신호"), AI->HasTransitionSignal(ESignal::TargetLost));
	TestEqual(TEXT("신호만으로는 교전 유지"), AI->GetBehavior(), EState::Chase);
	Transition();
	TestEqual(TEXT("수색 상태 진입"), AI->GetBehavior(), EState::Search);

	// 수색 중 재발견: 전환을 보류하는 동안 표적을 바꾸거나 쫓거나 공격하지 않는다.
	Place(PlayerA, 4000, 0);
	RunSteps(1, false);
	TestTrue(TEXT("수색 중 재발견 신호"), AI->HasTransitionSignal(ESignal::CombatRequested));
	RunSteps(3, false);
	TestEqual(TEXT("보류 중 수색 유지"), AI->GetBehavior(), EState::Search);
	TestTrue(TEXT("보류 중 표적 유지"), AI->GetCurrentTarget() == PlayerA);
	TestFalse(TEXT("보류 중 추격 이동 없음"), AI->MoveGoalActor.Get() == PlayerA);
	TestEqual(TEXT("보류 중 공격 없음"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	TestFalse(TEXT("보류 중 수색 완료 없음"), AI->HasTransitionSignal(ESignal::SearchFinished));

	// 시야로 생긴 요청은 판단마다 다시 확인한다. 보류 중에 가려지면 다음 판단에서 사라진다.
	Place(PlayerA, -1000, 0);
	RunSteps(1, false);
	TestFalse(TEXT("가려진 뒤에는 이전 발견 요청이 남지 않음"), AI->HasTransitionSignal(ESignal::CombatRequested));
	TestEqual(TEXT("요청이 사라져도 수색 유지"), AI->GetBehavior(), EState::Search);

	// 요청 표적과 교전 표적은 같은 규칙: 우선 표적이 앞선 요청을 바꾸면 진입이 그 표적을 적용한다.
	Place(PlayerB, 4000, 300);
	TestTrue(TEXT("수색 중 우선 표적 요청"), AI->SetPriorityTarget(PlayerB));
	TestTrue(TEXT("진입 전에는 현재 표적 유지"), AI->GetCurrentTarget() == PlayerA);
	TestTrue(TEXT("우선 표적 교전 신호"), AI->HasTransitionSignal(ESignal::CombatRequested));
	Transition();
	TestEqual(TEXT("수색 → 교전"), AI->GetBehavior(), EState::Chase);
	TestTrue(TEXT("진입이 요청 표적을 적용"), AI->GetCurrentTarget() == PlayerB);
	TestFalse(TEXT("우선 표적 요청은 일반 유지시간을 세지 않음"), AI->IsTargetLocked());
	RunSteps(1, true);
	TestTrue(TEXT("교전 진입 뒤에 추격"), AI->MoveGoalActor.Get() == PlayerB);

	// 교전 → 수색 → 귀환. 귀환 도착을 보려고 시작 위치에서 떨어뜨린다.
	Hunter->SetActorLocation(FVector(-2000, 0, 0));
	Place(PlayerA, -1000, 0);
	Place(PlayerB, -1000, 300);
	RunSteps(1, true);
	TestEqual(TEXT("다시 수색"), AI->GetBehavior(), EState::Search);
	RunSteps(38, true);
	TestEqual(TEXT("수색 시간 동안 수색"), AI->GetBehavior(), EState::Search);
	RunSteps(3, true);
	TestEqual(TEXT("수색을 마치면 귀환"), AI->GetBehavior(), EState::Return);
	TestEqual(TEXT("귀환 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Returning);

	// 판단 사이에 시작 위치에 도착해도 다음 판단 전에는 대기로 가지 않는다. 같은 판단에서는 재발견이 먼저다.
	Place(PlayerA, 1000, 0);
	RunSteps(4, true);
	TestEqual(TEXT("귀환 중 0.4초 목격은 귀환"), AI->GetBehavior(), EState::Return);
	Hunter->SetActorLocation(FVector::ZeroVector);
	Place(PlayerA, 1000, 0);
	TestFalse(TEXT("판단 사이 프레임"), Tick(true));
	TestEqual(TEXT("판단 사이 도착으로는 대기로 가지 않음"), AI->GetBehavior(), EState::Return);
	TestFalse(TEXT("판단 전에는 도착 신호 없음"), AI->HasTransitionSignal(ESignal::ArrivedHome));
	TestTrue(TEXT("다음 판단 프레임"), Tick(true));
	TestEqual(TEXT("같은 판단의 재발견이 귀환 완료보다 먼저"), AI->GetBehavior(), EState::Chase);
	TestEqual(TEXT("재교전 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Engaged);
	TestTrue(TEXT("재발견한 플레이어가 표적"), AI->GetCurrentTarget() == PlayerA);
	TestEqual(TEXT("재교전 시 피해 참여 유지"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 10.0f);

	// 귀환 → 대기: 도착 신호를 낸 판단 뒤에만 진입하고, 진입이 체력 유지·피해 참여 정리를 한다.
	Place(PlayerA, -1000, 0);
	Place(PlayerB, -1000, 300);
	RunSteps(1, true);
	TestEqual(TEXT("시작 위치에서 수색"), AI->GetBehavior(), EState::Search);
	for (int32 Guard = 0; Guard < 200 && AI->GetBehavior() == EState::Search; ++Guard) Tick(true);
	TestEqual(TEXT("수색 후 귀환"), AI->GetBehavior(), EState::Return);
	TestFalse(TEXT("귀환 진입 직후에는 도착 신호 없음"), AI->HasTransitionSignal(ESignal::ArrivedHome));
	TestEqual(TEXT("귀환 진입 직후 피해 참여 유지"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 10.0f);
	TestFalse(TEXT("귀환 뒤 판단 사이 프레임"), Tick(true));
	TestEqual(TEXT("판단 전에는 귀환 유지"), AI->GetBehavior(), EState::Return);
	TestTrue(TEXT("귀환 뒤 판단 프레임"), Tick(true));
	TestEqual(TEXT("도착 판단으로 대기"), AI->GetBehavior(), EState::Idle);
	TestEqual(TEXT("대기 단계"), Hunter->GetEncounterPhase(), EPDBossEncounterPhase::Dormant);
	TestEqual(TEXT("귀환 후 남은 체력 유지"), HunterASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 1590.0f);
	TestEqual(TEXT("귀환 후 피해 참여 정리"), Hunter->GetDamageContribution(PlayerA->GetPlayerState()), 0.0f);

	// 피격 요청은 공격자가 보이지 않아도 교전 진입이 소비할 때까지 유지한다.
	UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 10.0f, PlayerA);
	RunSteps(2, false);
	TestTrue(TEXT("피격 요청은 판단 뒤에도 유지"), AI->HasTransitionSignal(ESignal::CombatRequested));
	TestEqual(TEXT("보류 중에는 대기 유지"), AI->GetBehavior(), EState::Idle);
	Transition();
	TestEqual(TEXT("피격으로 교전"), AI->GetBehavior(), EState::Chase);
	TestTrue(TEXT("공격자가 표적"), AI->GetCurrentTarget() == PlayerA);

	// 처치되면 기존 정지 경로가 멈추고 더는 판단·전환하지 않는다.
	UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 5000.0f, PlayerA);
	PDTestWorldUtils::AdvanceTimers(*World, 0.1f);
	TestEqual(TEXT("처치 후 행동 정지"), AI->GetBehavior(), EState::Stopped);
	TestFalse(TEXT("처치 후 교전 신호 없음"), AI->HasTransitionSignal(ESignal::CombatRequested));
	TestFalse(TEXT("처치 후 상태 진입 거부"), AI->EnterStateTreeBehavior(EState::Chase));
	TestFalse(TEXT("처치 후 판단 없음"), Tick(true));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterTargetPriorityTest, "PADO.AI.Hunter.TargetPriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 다인전 표적 우선순위: 점수(거리·최근 공격·근접 위협·현재 표적 유지), 최소 유지시간, 왕복 방지,
 * 시야 상실 유예, 고정 사격·후딜·덫 반응 요청과의 순서, 무효화, 귀환 완료 정리.
 * 판단은 보이는 대상 목록을 직접 넣고 FPDHunterTestDriver로 전환한다. 피해는 실제 피해 GE 경로로 준다.
 * 한계: 무기를 들지 않아 고정 사격·후딜은 공격 단계 값만 직접 넣어 흉내 내고, 덫은 붙잡은 플레이어만 바꾼다(속박 효과 없음).
 * 실제 고정 사격·덫 고정 취소의 무기 경로는 PADO.AI.Hunter.Combat·PADO.AI.Hunter.TrapShot에서 본다. NavMesh가 없어 이동은 즉시 실패한다.
 */
bool FPDHunterTargetPriorityTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("표적 우선순위 시험 월드"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* A = SpawnPossessedPlayer(*World, Spawn, FVector(2000, 0, 0));
	ATPSCharacterBase* B = SpawnPossessedPlayer(*World, Spawn, FVector(2000, 500, 0));
	ATPSCharacterBase* C = SpawnPossessedPlayer(*World, Spawn, FVector(2500, -2000, 0));
	APDHunterTrap* TrapA = World->SpawnActor<APDHunterTrap>(FVector(0, 0, -1000), FRotator::ZeroRotator, Spawn);
	APDHunterTrap* TrapB = World->SpawnActor<APDHunterTrap>(FVector(0, 0, -1000), FRotator::ZeroRotator, Spawn);
	APDHunterTrap* TrapC = World->SpawnActor<APDHunterTrap>(FVector(0, 0, -1000), FRotator::ZeroRotator, Spawn);
	if (!AI || !Park || !A || !B || !C || !TrapA || !TrapB || !TrapC)
	{
		AddError(TEXT("표적 우선순위 시험 액터 생성 실패"));
		return false;
	}
	// 월드 정리 때 덫이 속박 해제 경로를 타지 않게 먼저 비운다.
	ON_SCOPE_EXIT { for (APDHunterTrap* Trap : {TrapA, TrapB, TrapC}) if (IsValid(Trap)) Trap->CapturedPlayer = nullptr; };
	// 기본 Box: 가로·세로 ±50m 공원. 사냥꾼은 원점이다.
	Hunter->Park = Park;
	Hunter->DispatchBeginPlay();
	TestTrue(TEXT("3인 레이드 초기화"), Hunter->InitializeForRaid(3));
	UPDAbilitySystemComponent* HunterASC = Hunter->GetPDAbilitySystemComponent();
	UPDHunterCombatComponent* Combat = Hunter->GetCombatComponent();

	auto Run = [AI](const TArray<AActor*>& Visible, const float Seconds)
	{
		const int32 Steps = FMath::RoundToInt(Seconds / Step);
		for (int32 Index = 0; Index < Steps; ++Index) FPDHunterTestDriver::Step(*AI, Visible, Step);
	};
	auto RunCountingSwitches = [AI](const TArray<AActor*>& Visible, const float Seconds)
	{
		int32 Switches = 0;
		const AActor* Last = AI->GetCurrentTarget();
		const int32 Steps = FMath::RoundToInt(Seconds / Step);
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			FPDHunterTestDriver::Step(*AI, Visible, Step);
			if (AI->GetCurrentTarget() != Last) { ++Switches; Last = AI->GetCurrentTarget(); }
		}
		return Switches;
	};
	// 실제 피해 GE 경로. 같은 판단 사이에 여러 번 주면 펠릿·같은 프레임 피해와 같다.
	auto Hit = [HunterASC](ATPSCharacterBase* Player, const int32 Times)
	{
		UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(Player->GetPlayerState())->GetPDAbilitySystemComponent();
		for (int32 Index = 0; Index < Times; ++Index) UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 1.0f, Player);
	};
	auto IsTarget = [AI](const AActor* Player) { return AI->GetCurrentTarget() == Player; };
	const TArray<AActor*> OnlyA = {A};
	const TArray<AActor*> AB = {A, B};
	const TArray<AActor*> ABC = {A, B, C};
	const TArray<AActor*> None;

	// 교전 시작(A 발견)은 실제 전환이라 최소 유지시간을 센다.
	Run(OnlyA, 0.5f);
	TestEqual(TEXT("교전 시작"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	TestTrue(TEXT("발견한 A가 표적"), IsTarget(A));
	TestTrue(TEXT("교전 시작 표적의 최소 유지"), AI->IsTargetLocked());
	const float HoldEnd = AI->TargetHoldEndTime;

	// 같은 표적을 다시 고르거나 우선 표적으로 다시 지정해도 유지시간을 연장하지 않는다.
	Run(AB, 1.0f);
	TestTrue(TEXT("비슷한 거리의 B가 보여도 A 유지"), IsTarget(A));
	TestTrue(TEXT("같은 표적 우선 지정"), AI->SetPriorityTarget(A));
	TestEqual(TEXT("같은 표적 재선정은 유지시간을 연장하지 않음"), AI->TargetHoldEndTime, HoldEnd);

	// 최근 공격은 마지막 시각만 남는다. 펠릿 여러 발·같은 프레임 여러 피해도 한 번과 같은 점수다.
	Hit(B, 1);
	const float OneHit = AI->ScoreTarget(*B).RecentAttack;
	TestEqual(TEXT("직후 공격 가산점은 가중치 전부"), OneHit, AI->RecentAttackScoreWeight);
	Hit(B, 8);
	TestEqual(TEXT("공격자당 이력 하나"), AI->LastAttackTimes.Num(), 1);
	TestEqual(TEXT("펠릿·같은 프레임 피해는 점수가 쌓이지 않음"), AI->ScoreTarget(*B).RecentAttack, OneHit);

	// 최근 공격자라도 최소 유지시간 안에는 바꾸지 않는다. 유지시간 뒤 재평가에서 점수 차이가 임계값 이상이면 바꾼다.
	Run(AB, 0.5f);
	TestTrue(TEXT("최소 유지시간 안에는 최근 공격자로 바꾸지 않음"), IsTarget(A));
	Run(AB, 1.5f);
	TestTrue(TEXT("현재 표적이 아닌 최근 공격자로 전환"), IsTarget(B));
	TestTrue(TEXT("실제 전환은 최소 유지시간을 새로 셈"), AI->IsTargetLocked());

	// 공격 가산점은 5초에 걸쳐 선형으로 줄고 이후 사라진다. 비슷한 위협 사이에서는 그동안 왕복하지 않는다.
	const float HitTime = AI->LastAttackTimes.FindRef(B);
	const float Age = AI->BehaviorTime - HitTime;
	TestEqual(TEXT("공격 가산점 선형 감소"), AI->ScoreTarget(*B).RecentAttack,
		AI->RecentAttackScoreWeight * (1.0f - Age / AI->RecentAttackSeconds), 0.01f);
	TestTrue(TEXT("시간이 지나면 공격 가산점이 줄어듦"), AI->ScoreTarget(*B).RecentAttack < OneHit);
	TestEqual(TEXT("비슷한 위협 사이 왕복 없음"), RunCountingSwitches(AB, 4.6f), 0);
	TestEqual(TEXT("5초 뒤 공격 가산점 없음"), AI->ScoreTarget(*B).RecentAttack, 0.0f);
	TestFalse(TEXT("만료된 이력은 재평가에서 지움"), AI->LastAttackTimes.Contains(B));

	// 두 사람이 1초마다 번갈아 쏴도 직전 공격자에게 매번 넘어가지 않는다.
	int32 Switches = 0;
	for (int32 Round = 0; Round < 6; ++Round)
	{
		Hit(Round % 2 == 0 ? A : B, 1);
		Switches += RunCountingSwitches(AB, 1.0f);
	}
	TestTrue(TEXT("번갈아 공격해도 왕복 전환 없음(최대 1회)"), Switches <= 1);

	// 공격 이력이 사라진 뒤 근접 위협: 9m는 점수 차이가 임계값보다 작아 유지하고, 6m는 바꾼다.
	Run(AB, 5.5f);
	AActor* BeforeThreat = AI->GetCurrentTarget();
	C->SetActorLocation(FVector(900, 0, 0));
	Run(ABC, 1.0f);
	TestTrue(TEXT("점수 차이가 작은 근접 플레이어로는 바꾸지 않음"), IsTarget(BeforeThreat));
	C->SetActorLocation(FVector(600, 0, 0));
	Run(ABC, 1.0f);
	TestTrue(TEXT("충분히 가까운 위협으로 전환"), IsTarget(C));

	// 같은 후보 구성이면 배열 순서와 관계없다. 동점이면 현재 표적 → 가까운 쪽 → 고유 번호 순이다.
	TestTrue(TEXT("후보 배열 순서와 무관"), AI->SelectBestTarget({A, B, C}) == AI->SelectBestTarget({C, B, A}));
	A->SetActorLocation(FVector(2000, 0, 0));
	B->SetActorLocation(FVector(0, 2000, 0));
	TestTrue(TEXT("동점 후보도 배열 순서와 무관"), AI->SelectBestTarget({A, B}) == AI->SelectBestTarget({B, A}));
	C->SetActorLocation(FVector(0, -2000, 0));
	const float Bonus = AI->CurrentTargetScoreBonus;
	AI->CurrentTargetScoreBonus = 0.0f;
	TestTrue(TEXT("동점이면 현재 표적 우선"), AI->SelectBestTarget({A, C}) == C && AI->SelectBestTarget({C, A}) == C);
	AI->CurrentTargetScoreBonus = Bonus;
	B->SetActorLocation(FVector(2000, 500, 0));
	C->SetActorLocation(FVector(600, 0, 0));

	// 현재 표적(C)이 가려지고 다른 플레이어가 보이면 수색하지 않고 유예(1초) 뒤 보이는 후보 중 최고 점수로 바꾼다.
	Run(AB, 0.5f);
	TestEqual(TEXT("유예 중에는 수색하지 않음"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	TestTrue(TEXT("유예 중에는 가려진 표적 유지"), IsTarget(C));
	Run(AB, 1.5f);
	TestTrue(TEXT("유예 뒤 보이는 후보 중 최고 점수"), IsTarget(A));
	// 보이는 다른 플레이어가 없으면 기존처럼 바로 수색하고, 다시 보이면 같은 표적으로 교전을 재개한다.
	Run(None, 0.1f);
	TestEqual(TEXT("다른 플레이어가 없으면 수색"), AI->GetBehavior(), EPDHunterBehavior::Search);
	Run(OnlyA, 0.1f);
	TestEqual(TEXT("다시 보이면 교전 재개"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	TestTrue(TEXT("재개 표적 유지"), IsTarget(A));

	// 진행 중인 고정 사격은 최근 공격자·근접 위협이 있어도 표적·조준점을 바꾸지 않고, 공격 이력은 계속 남긴다.
	const FVector LockedAim(1, 2, 3);
	Combat->AimPoint = LockedAim;
	Combat->Phase = EPDHunterAttackPhase::Locked;
	Combat->PhaseEndServerTime = 1.0e9f;
	C->SetActorLocation(FVector(300, 0, 0));
	Hit(C, 1);
	Run(ABC, 2.5f);
	TestTrue(TEXT("고정 사격 중 표적 유지"), IsTarget(A));
	TestEqual(TEXT("고정 사격 유지"), Combat->GetPhase(), EPDHunterAttackPhase::Locked);
	TestEqual(TEXT("고정 사격 조준점 유지"), Combat->GetAimPoint(), LockedAim);
	TestTrue(TEXT("고정 사격 중에도 공격 이력 기록"), AI->LastAttackTimes.Contains(C));
	Combat->Phase = EPDHunterAttackPhase::Idle;
	Run(ABC, 0.6f);
	TestTrue(TEXT("고정 사격이 끝난 뒤 재평가로 전환"), IsTarget(C));

	// 표적 변경으로 후딜을 줄이거나 다시 시작하지 않는다.
	const float Now = Combat->ServerTime();
	Combat->Phase = EPDHunterAttackPhase::Recovery;
	Combat->PhaseEndServerTime = Combat->RecoveryEndServerTime = Now + 100.0f;
	A->SetActorLocation(FVector(300, 0, 0));
	C->SetActorLocation(FVector(2500, 0, 0));
	Hit(A, 1);
	Run(ABC, 3.0f);
	TestTrue(TEXT("후딜 중 표적 전환"), IsTarget(A));
	TestEqual(TEXT("표적 변경 후에도 후딜 유지"), Combat->GetPhase(), EPDHunterAttackPhase::Recovery);
	TestEqual(TEXT("후딜 종료 시각 유지"), Combat->RecoveryEndServerTime, Now + 100.0f);
	TestEqual(TEXT("후딜 단계 종료 시각 유지"), Combat->PhaseEndServerTime, Now + 100.0f);
	Combat->Phase = EPDHunterAttackPhase::Idle;
	Combat->PhaseEndServerTime = Combat->RecoveryEndServerTime = 0.0f;

	// 덫 반응 요청은 점수·최소 유지시간보다 먼저이고, 발동 순서대로, 풀린 요청은 건너뛴다.
	TestTrue(TEXT("덫 전 표적은 최소 유지 중"), AI->IsTargetLocked());
	TrapB->CapturedPlayer = B;
	Combat->QueueTrapShot(*TrapB);
	TestTrue(TEXT("덫 요청은 최소 유지시간·점수보다 먼저"), IsTarget(B));
	TestFalse(TEXT("덫 전환은 일반 유지시간을 세지 않음"), AI->IsTargetLocked());
	TrapC->CapturedPlayer = C;
	Combat->QueueTrapShot(*TrapC);
	Run(ABC, 1.0f);
	TestTrue(TEXT("먼저 발동한 덫의 플레이어부터"), IsTarget(B));
	TrapB->CapturedPlayer = nullptr;
	Run(ABC, 0.1f);
	TestTrue(TEXT("풀린 덫 요청은 건너뛰고 다음 덫"), IsTarget(C));
	// 덫 처리가 끝나면 덫 전 일반 표적(A)으로 무조건 돌아가지 않고 현재 상황으로 다시 고른다.
	A->SetActorLocation(FVector(2500, 0, 0));
	B->SetActorLocation(FVector(300, 0, 0));
	TrapC->CapturedPlayer = nullptr;
	Run(ABC, 1.0f);
	TestTrue(TEXT("덫 처리 뒤 현재 상황으로 재평가"), IsTarget(B));

	// 아직 쏘지 않은 일반 고정 사격은 덫 발동이 끊는다(덫에 걸리기 전 위치를 겨눈 사격). 덫 표적으로 바로 바꾼다.
	Combat->Phase = EPDHunterAttackPhase::Locked;
	Combat->PhaseEndServerTime = 1.0e9f;
	TrapA->CapturedPlayer = A;
	Combat->QueueTrapShot(*TrapA);
	Run(ABC, 0.2f);
	TestTrue(TEXT("고정 사격 중 덫 발동으로 덫 표적 전환"), IsTarget(A));
	TestFalse(TEXT("덫 발동이 일반 고정 사격을 취소"), Combat->GetPhase() == EPDHunterAttackPhase::Locked && !Combat->bTrapShot);
	TrapA->CapturedPlayer = nullptr;
	Combat->StopAttack();
	Combat->PhaseEndServerTime = Combat->RecoveryEndServerTime = 0.0f;

	// 표적 무효화는 최소 유지시간을 기다리지 않는다. 고정 사격 중이면 기존 규칙대로 사격을 취소한다.
	AI->TargetHoldEndTime = AI->BehaviorTime + 10.0f;
	Combat->Phase = EPDHunterAttackPhase::Locked;
	Combat->PhaseEndServerTime = 1.0e9f;
	A->GetController()->UnPossess();
	Run(ABC, 0.1f);
	TestFalse(TEXT("무효 표적은 유지시간과 관계없이 즉시 재선정"), IsTarget(A));
	TestNotNull(TEXT("남은 플레이어로 재선정"), AI->GetCurrentTarget());
	TestEqual(TEXT("무효 표적의 고정 사격은 취소"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);

	// 귀환을 시작할 때는 공격 이력을 남기고, 귀환을 마치면 지운다.
	Hit(B, 1);
	Run(None, 0.1f);
	TestEqual(TEXT("모두 가려지면 수색"), AI->GetBehavior(), EPDHunterBehavior::Search);
	for (int32 Guard = 0; Guard < 60 && AI->GetBehavior() == EPDHunterBehavior::Search; ++Guard)
	{
		FPDHunterTestDriver::Step(*AI, None, Step);
	}
	TestEqual(TEXT("수색 후 귀환"), AI->GetBehavior(), EPDHunterBehavior::Return);
	TestTrue(TEXT("귀환 시작 시 공격 이력 유지"), AI->LastAttackTimes.Contains(B));
	FPDHunterTestDriver::Step(*AI, None, Step);
	TestEqual(TEXT("귀환 완료"), AI->GetBehavior(), EPDHunterBehavior::Idle);
	TestEqual(TEXT("귀환 완료 시 공격 이력 정리"), AI->LastAttackTimes.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterSearchSweepTest, "PADO.AI.Hunter.SearchSweep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 마지막 목격 위치 접근 뒤 주변 이동 수색(UPDAISearchSweepComponent)과 사냥꾼 행동의 연결.
 * 한계: NavMesh가 없어 후보는 시험 대역이 넣고, 수색 이동의 요청 ID·진행 상태·정지·완료 알림도 대역(FPDSearchSweepTestDriver)이 흉내 낸다.
 * 사냥꾼 자신의 이동(추격·접근·귀환)은 경로가 없어 즉시 끝난다. 실제 경로 이동·도착, 경로 추종 컴포넌트의 요청 교체,
 * 이동 방향 회전은 확인하지 못한다.
 */
bool FPDHunterSearchSweepTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("수색 이동 시험 월드"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* PlayerA = SpawnPossessedPlayer(*World, Spawn, FVector(1000, 0, 0));
	if (!AI || !Park || !PlayerA)
	{
		AddError(TEXT("수색 이동 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Hunter->Park = Park;
	Hunter->DispatchBeginPlay();
	TestTrue(TEXT("1인 레이드 초기화"), Hunter->InitializeForRaid(1));
	UPDAISearchSweepComponent* Sweep = AI->SearchSweep;
	FPDSearchSweepTestDriver Driver;
	Driver.Install(*Sweep);
	int32 StepCount = 0;
	auto Run = [AI, &StepCount](const TArray<AActor*>& Visible, const float Seconds)
	{
		const int32 Steps = FMath::RoundToInt(Seconds / Step);
		for (int32 Index = 0; Index < Steps; ++Index, ++StepCount) FPDHunterTestDriver::Step(*AI, Visible, Step);
	};
	const TArray<AActor*> None;
	const TArray<AActor*> OnlyA = {PlayerA};
	const FPathFollowingResult Aborted(EPathFollowingResult::Aborted, FPathFollowingResultFlags::UserAbort);

	Run(OnlyA, 0.5f);
	TestEqual(TEXT("교전 시작"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	UCharacterMovementComponent* Movement = Hunter->GetCharacterMovement();
	const float ChaseSpeed = Movement->MaxWalkSpeed;

	// 시야 상실 → 수색 진입은 마지막 목격 위치 접근부터 한다(주변 이동 아님).
	Hunter->SetActorLocation(FVector(2000, 0, 0));
	Run(None, 0.1f);
	TestEqual(TEXT("시야 상실 시 수색"), AI->GetBehavior(), EPDHunterBehavior::Search);
	TestFalse(TEXT("진입 판단에서는 접근 단계"), Sweep->IsSearching());
	// 시험 월드에는 경로가 없어 접근 이동이 즉시 끝나므로 다음 판단에서 그 자리부터 주변 이동 수색을 시작한다.
	StepCount = 0;
	Run(None, 0.1f);
	TestTrue(TEXT("접근을 마치면 주변 이동 수색 시작"), Sweep->IsSearching());
	const FVector Center = Hunter->GetNavAgentLocation();
	TestTrue(TEXT("수색 중심은 접근을 마친 발밑"), Sweep->GetCenter().Equals(Center, 1.0f));
	TestEqual(TEXT("수색 속도 적용(배율 한 번)"), Movement->MaxWalkSpeed, Sweep->Speed * Hunter->GetMoveSpeedScale(), 0.01f);
	TestEqual(TEXT("후보가 없으면 제한된 횟수만 시도"), Driver.SourceCalls, UPDAISearchSweepComponent::MaxCandidateAttempts);
	TestTrue(TEXT("후보가 없으면 재시도 대기"), Driver.WaitSeconds() > 0.0f);
	TestEqual(TEXT("후보가 없으면 이동 요청 없음"), Driver.Requests.Num(), 0);

	// 후보 규칙: 고정 중심 반경 안, 같은 층(사냥꾼은 캡슐 반 높이 기준), 현재 위치·직전 목적지에서 충분히 떨어짐.
	TestTrue(TEXT("사냥꾼은 캡슐 반 높이로 같은 층 판단"), Sweep->bUseCapsuleHalfHeightAsMaxHeight);
	const float OtherFloor = Hunter->GetSimpleCollisionHalfHeight() + 100.0f;
	TestFalse(TEXT("반경 밖 제외"), Driver.IsCandidateValid(Center + FVector(400, 0, 0), Center));
	TestFalse(TEXT("다른 층 제외"), Driver.IsCandidateValid(Center + FVector(200, 0, OtherFloor), Center));
	TestFalse(TEXT("현재 위치와 너무 가까운 지점 제외"), Driver.IsCandidateValid(Center + FVector(60, 0, 0), Center));
	TestTrue(TEXT("반경 안 떨어진 지점 허용"), Driver.IsCandidateValid(Center + FVector(0, 250, 0), Center));
	Driver.SetPreviousGoal(Center + FVector(0, 250, 0));
	TestFalse(TEXT("직전 목적지 반복 제외"), Driver.IsCandidateValid(Center + FVector(30, 240, 0), Center));
	Driver.SetPreviousGoal(NullOpt);

	// 재시도 간격 뒤 첫 이동을 요청한다. 진행 중인 자기 이동은 다시 요청하지 않고, 그동안에도 수색 시간이 흐른다.
	Driver.Candidates = {Center + FVector(0, 250, 0), Center + FVector(0, -250, 0)};
	Driver.SourceCalls = 0;
	Run(None, Sweep->RetrySeconds);
	TestEqual(TEXT("재시도 간격 뒤 이동 요청"), Driver.Requests.Num(), 1);
	const FAIRequestID FirstMove = Driver.MoveRequestID();
	TestTrue(TEXT("자기 요청 ID 기록"), FirstMove.IsValid() && FirstMove == Driver.Active);
	const int32 CallsAfterRequest = Driver.SourceCalls;
	const float ElapsedBeforeMove = AI->SearchElapsed;
	Run(None, 0.5f);
	TestEqual(TEXT("이동 중에는 새 지점을 고르지 않음"), Driver.SourceCalls, CallsAfterRequest);
	TestEqual(TEXT("이동 중에는 다시 요청하지 않음"), Driver.Requests.Num(), 1);
	TestTrue(TEXT("이동 중 목적지 유지"), Sweep->GetGoal().IsSet());
	TestEqual(TEXT("이동 중에도 수색 시간이 흐름"), AI->SearchElapsed, ElapsedBeforeMove + 0.5f, 0.01f);

	// 사냥꾼의 OnMoveCompleted는 자기 이동(ActiveMoveRequestID)만 처리하므로 수색 이동 알림이 사냥꾼 이동 상태를 바꾸지 않는다.
	const bool bHunterMoveEndedBefore = AI->bMoveEnded;
	AI->OnMoveCompleted(FirstMove, Aborted);
	TestEqual(TEXT("수색 이동 알림은 사냥꾼 이동 상태를 바꾸지 않음"), AI->bMoveEnded, bHunterMoveEndedBefore);
	// 늦게 온 이전 요청의 완료 알림은 현재 수색 이동을 끝내지 않는다.
	Driver.Finish(FAIRequestID(90), Aborted);
	TestTrue(TEXT("이전 요청의 완료는 수색 이동을 끝내지 않음"), Sweep->GetGoal().IsSet() && Driver.MoveRequestID() == FirstMove);

	// 다른 행동의 이동으로 교체되면 재시도 시간이 지나도 그 이동이 끝날 때까지 새 수색 이동을 요청하지 않는다.
	const FAIRequestID OtherMove(500);
	Driver.ReplaceWithOtherMove(OtherMove);
	TestTrue(TEXT("교체된 수색 이동 기록"), Sweep->GetLastMoveEnd() == EPDAISearchSweepMoveEnd::Replaced && !Sweep->GetGoal().IsSet());
	Run(None, Sweep->RetrySeconds + 0.2f);
	TestEqual(TEXT("다른 이동이 진행 중이면 수색 이동을 요청하지 않음"), Driver.Requests.Num(), 1);
	TestEqual(TEXT("다른 이동을 멈추지 않음"), Driver.Stops, 0);
	TestTrue(TEXT("다른 이동 유지"), Driver.Active == OtherMove);
	// 그 이동이 끝나면 다음 판단에서 다른 지점을 고른다.
	Driver.Finish(OtherMove, FPathFollowingResult(EPathFollowingResult::Success, FPathFollowingResultFlags::None));
	Run(None, 0.1f);
	TestEqual(TEXT("다른 이동이 끝나면 수색 이동 재개"), Driver.Requests.Num(), 2);

	// 후보와 관계없이 수색 시간(접근을 마친 판단부터 SearchSeconds)이 끝나면 귀환하고, 자기 이동만 멈추고 속도를 되돌린다.
	int32 Guard = 0;
	for (; Guard < 100 && AI->GetBehavior() == EPDHunterBehavior::Search; ++Guard) Run(None, Step);
	TestEqual(TEXT("수색 시간이 끝나면 귀환"), AI->GetBehavior(), EPDHunterBehavior::Return);
	const int32 SearchSteps = FMath::RoundToInt(AI->SearchSeconds / Step);
	TestTrue(TEXT("수색 시간은 접근을 마친 판단부터 SearchSeconds"), StepCount >= SearchSteps && StepCount <= SearchSteps + 1);
	TestFalse(TEXT("귀환하면 수색 이동 정리"), Sweep->IsSearching());
	TestEqual(TEXT("귀환하면 진행 중이던 자기 수색 이동만 멈춤"), Driver.Stops, 1);
	TestEqual(TEXT("귀환하면 수색 속도 복원"), Movement->MaxWalkSpeed, ChaseSpeed, 0.01f);

	// 수색 중 재발견은 기존 교전 요청 경로로 돌아가고, 수색 이동·속도를 남기지 않는다.
	Run(OnlyA, 0.5f);
	TestEqual(TEXT("귀환 중 재발견으로 교전"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	Run(None, 0.2f);
	TestTrue(TEXT("다시 주변 이동 수색"), AI->GetBehavior() == EPDHunterBehavior::Search && Sweep->IsSearching());
	Run(OnlyA, 0.1f);
	TestEqual(TEXT("수색 중 재발견으로 교전 복귀"), AI->GetBehavior(), EPDHunterBehavior::Chase);
	TestFalse(TEXT("교전 복귀 시 수색 이동 정리"), Sweep->IsSearching());
	TestFalse(TEXT("교전 복귀 시 수색 목적지 없음"), Sweep->GetGoal().IsSet());
	TestEqual(TEXT("교전 복귀 시 수색 속도 복원"), Movement->MaxWalkSpeed, ChaseSpeed, 0.01f);

	// 정지(사망·레이드 종료·빙의 해제·EndPlay 경로)도 수색 이동·속도를 정리한다.
	Run(None, 0.2f);
	TestTrue(TEXT("정지 전 주변 이동 수색"), Sweep->IsSearching());
	AI->StopBehavior();
	TestFalse(TEXT("정지하면 수색 이동 정리"), Sweep->IsSearching());
	TestEqual(TEXT("정지하면 수색 속도 복원"), Movement->MaxWalkSpeed, ChaseSpeed, 0.01f);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 저격 후 돌진: 시작 조건(교전·보임·현재 표적·8m 밖 25m 안·덫 반응 없음), 끝 조건(시간·8m·표적 놓침·덫 반응·다음 고정),
 * 속도 배율과 복원, 발사 신호 소비.
 * 한계: NavMesh가 없어 경로 확인과 실제 돌진 이동은 시작하지 못한다(신호가 와도 돌진하지 않음을 본다). 실제 돌진은 PIE로 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterChargeTest, "PADO.AI.Hunter.Charge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterChargeTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("돌진 시험 월드"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* A = SpawnPossessedPlayer(*World, Spawn, FVector(2000, 0, 0));
	if (!AI || !Park || !A)
	{
		AddError(TEXT("돌진 시험 액터 생성 실패"));
		return false;
	}
	Hunter->Park = Park;
	Hunter->DispatchBeginPlay();
	TestTrue(TEXT("1인 레이드 초기화"), Hunter->InitializeForRaid(1));
	// 투척이 끼어들지 않게 쿨타임을 길게 둔다.
	Hunter->GetTrapComponent()->NextThrowTime = World->GetTimeSeconds() + 1000.0f;
	for (int32 Index = 0; Index < 5; ++Index) FPDHunterTestDriver::Step(*AI, {A}, Step);
	if (!TestEqual(TEXT("교전 상태"), AI->GetBehavior(), EPDHunterBehavior::Chase)
		|| !TestTrue(TEXT("A가 표적"), AI->GetCurrentTarget() == A)) return false;
	AI->bTargetVisible = true;

	// 시작 조건: 8m 밖 25m 안의 보이는 현재 표적.
	TestTrue(TEXT("20m 표적에게 돌진할 수 있다"), AI->CanCharge(*A));
	A->SetActorLocation(FVector(3000, 0, 0));
	TestFalse(TEXT("25m 밖은 돌진하지 않는다"), AI->CanCharge(*A));
	A->SetActorLocation(FVector(500, 0, 0));
	TestFalse(TEXT("8m 안은 돌진하지 않는다(샷건 거리)"), AI->CanCharge(*A));
	A->SetActorLocation(FVector(2000, 0, 0));
	AI->bTargetVisible = false;
	TestFalse(TEXT("보이지 않으면 돌진하지 않는다"), AI->CanCharge(*A));
	AI->bTargetVisible = true;
	AI->bDisengaging = true;
	TestFalse(TEXT("이탈 중에는 돌진하지 않는다"), AI->CanCharge(*A));
	AI->bDisengaging = false;

	// 신호 소비: 경로가 없으면 돌진하지 않고 신호는 한 번만 쓴다.
	UPDHunterCombatComponent* Combat = Hunter->GetCombatComponent();
	Combat->bSniperShotSignal = true;
	AI->UpdateCharge();
	TestFalse(TEXT("경로가 없으면 돌진하지 않는다"), AI->bCharging);
	TestFalse(TEXT("발사 신호는 한 번만 쓴다"), Combat->ConsumeSniperShotFired());

	// 속도 배율과 복원.
	UCharacterMovementComponent* Movement = Hunter->GetCharacterMovement();
	const float BaseSpeed = Movement->MaxWalkSpeed;
	AI->SetChargeSpeed(true);
	TestEqual(TEXT("돌진 속도"), Movement->MaxWalkSpeed, BaseSpeed * AI->ChargeSpeedMultiplier, 0.01f);
	AI->SetChargeSpeed(true);
	TestEqual(TEXT("배율은 겹쳐 곱하지 않는다"), Movement->MaxWalkSpeed, BaseSpeed * AI->ChargeSpeedMultiplier, 0.01f);
	AI->bCharging = true;
	AI->ChargeTarget = A;
	AI->EndCharge();
	TestEqual(TEXT("돌진이 끝나면 속도를 돌린다"), Movement->MaxWalkSpeed, BaseSpeed, 0.01f);
	TestFalse(TEXT("돌진 종료"), AI->bCharging);

	// 끝 조건.
	AI->ChargeTarget = A;
	AI->ChargeEndTime = AI->BehaviorTime + AI->ChargeMaxSeconds;
	TestFalse(TEXT("20m에서 시간 안이면 계속 돌진한다"), AI->ShouldEndCharge());
	A->SetActorLocation(FVector(700, 0, 0));
	TestTrue(TEXT("8m 안에 들어오면 끝낸다"), AI->ShouldEndCharge());
	A->SetActorLocation(FVector(2000, 0, 0));
	AI->ChargeEndTime = AI->BehaviorTime;
	TestTrue(TEXT("시간이 지나면 끝낸다"), AI->ShouldEndCharge());
	AI->ChargeEndTime = AI->BehaviorTime + AI->ChargeMaxSeconds;
	AI->bTargetVisible = false;
	TestTrue(TEXT("표적을 놓치면 끝낸다"), AI->ShouldEndCharge());
	AI->bTargetVisible = true;
	Combat->Phase = EPDHunterAttackPhase::Locked;
	TestTrue(TEXT("다음 저격 고정을 시작하면 끝낸다"), AI->ShouldEndCharge());
	Combat->Phase = EPDHunterAttackPhase::Idle;
	AI->ChargeTarget.Reset();
	return true;
}
/**
 * 샷건 원형 횡이동: 원 위 다음 점(반경 맞춤·한 걸음 호 길이·좌우 방향)과 샷건 단계가 아닐 때 정리, 재배치 기본값.
 * 한계: NavMesh가 없어 실제 원형 이동은 시작하지 못한다(이동 요청이 없음을 본다). 실제 이동·사격 수는 PIE로 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterShotgunStrafeTest, "PADO.AI.Hunter.ShotgunStrafe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterShotgunStrafeTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("원형 횡이동 시험 월드"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	if (!AI)
	{
		AddError(TEXT("원형 횡이동 시험 사냥꾼 생성 실패"));
		return false;
	}

	// 재배치 기본값(7단계): 500~900cm, 60~90°.
	TestEqual(TEXT("재배치 최소 걸음"), AI->RepositionStepMin, 500.0f);
	TestEqual(TEXT("재배치 최대 걸음"), AI->RepositionStepMax, 900.0f);
	TestEqual(TEXT("재배치 최소 각도"), AI->RepositionAngleMin, 60.0f);
	TestEqual(TEXT("재배치 최대 각도"), AI->RepositionAngleMax, 90.0f);

	const FVector Center(0, 0, 0);
	// 반경 안(6m): 반경을 유지하고 한 걸음(3m) 호만큼 돈다.
	const FVector Feet(600, 0, 50);
	const FVector Left = AI->GetStrafePoint(Feet, Center, 1.0f);
	const FVector Right = AI->GetStrafePoint(Feet, Center, -1.0f);
	TestEqual(TEXT("반경 안이면 거리를 유지한다"), FVector::Dist2D(Left, Center), 600.0, 1.0);
	TestEqual(TEXT("호 길이만큼 돈다"), FVector::Dist2D(Left, Feet), 2.0 * 600.0 * FMath::Sin(300.0 / 600.0 / 2.0), 1.0);
	TestEqual(TEXT("높이는 발 높이"), Left.Z, Feet.Z, 0.01);
	TestTrue(TEXT("좌우는 서로 반대쪽"), Left.Y * Right.Y < 0.0);
	TestEqual(TEXT("좌우는 대칭"), FMath::Abs(Left.Y), FMath::Abs(Right.Y), 1.0);
	// 반경 밖(10m)은 8m로, 너무 가까우면(2m) 5m로 맞춘다.
	TestEqual(TEXT("멀면 최대 반경으로"), FVector::Dist2D(AI->GetStrafePoint(FVector(1000, 0, 0), Center, 1.0f), Center), 800.0, 1.0);
	TestEqual(TEXT("가까우면 최소 반경으로"), FVector::Dist2D(AI->GetStrafePoint(FVector(200, 0, 0), Center, 1.0f), Center), 500.0, 1.0);

	// 샷건 단계가 아니면 원형 이동 상태를 비운다(다른 이동은 건드리지 않는다).
	AI->StrafeMoveRequestID = FAIRequestID(12345);
	AI->NextStrafeTurnTime = 10.0f;
	AI->UpdateShotgunStrafe();
	TestFalse(TEXT("샷건 단계가 아니면 원형 이동을 끝낸다"), AI->StrafeMoveRequestID.IsValid());
	TestEqual(TEXT("방향 타이머도 비운다"), AI->NextStrafeTurnTime, 0.0f);
	return true;
}
/**
 * 피격 인지(9단계): 보이지 않는 공격자에게 맞으면 잠깐 전방위 시야, 공격자를 발견하거나 시간이 지나면 되돌림,
 * 수색 중 피격이면 공격자 위치부터 다시 수색(같은 자리 중복 피격은 무시).
 * 한계: 판단은 보이는 목록을 직접 넣는다(시야 설정 값만 확인). 실제 전방위 발견은 PIE로 본다. NavMesh가 없어 이동은 즉시 실패한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterHitAwarenessTest, "PADO.AI.Hunter.HitAwareness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterHitAwarenessTest::RunTest(const FString& Parameters)
{
	using namespace PDHunterTestRules;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("피격 인지 시험 월드"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDHunter* Hunter = nullptr;
	APDHunterAIController* AI = SpawnHunter(*World, Spawn, Hunter);
	APDBossArena* Park = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* A = SpawnPossessedPlayer(*World, Spawn, FVector(2000, 0, 0));
	ATPSCharacterBase* B = SpawnPossessedPlayer(*World, Spawn, FVector(-2000, 0, 0));
	if (!AI || !Park || !A || !B)
	{
		AddError(TEXT("피격 인지 시험 액터 생성 실패"));
		return false;
	}
	Hunter->Park = Park;
	Hunter->DispatchBeginPlay();
	TestTrue(TEXT("2인 레이드 초기화"), Hunter->InitializeForRaid(2));
	Hunter->GetTrapComponent()->NextThrowTime = World->GetTimeSeconds() + 1000.0f;
	UPDAbilitySystemComponent* HunterASC = Hunter->GetPDAbilitySystemComponent();
	auto Hit = [HunterASC](ATPSCharacterBase* Player)
	{
		UPDAbilitySystemComponent* PlayerASC = CastChecked<APDPlayerState>(Player->GetPlayerState())->GetPDAbilitySystemComponent();
		UPDGE_Damage::ApplyDamage(*PlayerASC, *HunterASC, 1.0f, Player);
	};
	auto Run = [AI](const TArray<AActor*>& Visible, const float Seconds)
	{
		const int32 Steps = FMath::RoundToInt(Seconds / Step);
		for (int32 Index = 0; Index < Steps; ++Index) FPDHunterTestDriver::Step(*AI, Visible, Step);
	};
	auto SightAngle = [AI]()
	{
		const UAISenseConfig_Sight* Sight = Cast<UAISenseConfig_Sight>(
			AI->Perception->GetSenseConfig(UAISense::GetSenseID<UAISense_Sight>()));
		return Sight ? Sight->PeripheralVisionAngleDegrees : -1.0f;
	};
	const float NormalAngle = SightAngle();
	TestEqual(TEXT("평소 시야각"), NormalAngle, 75.0f);

	// 교전 중 뒤에서 보이지 않는 B에게 맞으면 전방위로 넓히고, B를 발견하면 되돌린다.
	Run({A}, 0.5f);
	if (!TestEqual(TEXT("A와 교전"), AI->GetBehavior(), EPDHunterBehavior::Chase)) return false;
	Hit(B);
	TestTrue(TEXT("보이지 않는 공격자에게 맞으면 전방위"), AI->bAllAroundSight);
	TestEqual(TEXT("전방위 시야각"), SightAngle(), 180.0f);
	Run({A, B}, Step);
	TestFalse(TEXT("공격자를 발견하면 되돌린다"), AI->bAllAroundSight);
	TestEqual(TEXT("원래 시야각"), SightAngle(), NormalAngle);

	// 끝내 보이지 않으면 시간이 지나 되돌린다.
	Hit(B);
	TestTrue(TEXT("다시 전방위"), AI->bAllAroundSight);
	Run({A}, AI->HitAllAroundSightSeconds + 0.2f);
	TestFalse(TEXT("시간이 지나면 되돌린다"), AI->bAllAroundSight);
	TestEqual(TEXT("시간이 지나 원래 시야각"), SightAngle(), NormalAngle);

	// 수색 중(표적 A) 숨은 B에게 맞으면 B를 표적으로 B가 있던 곳부터 다시 수색한다.
	Run({}, 1.5f);
	if (!TestEqual(TEXT("A를 놓쳐 수색"), AI->GetBehavior(), EPDHunterBehavior::Search)) return false;
	AI->SearchElapsed = 1.0f;
	Hit(B);
	TestTrue(TEXT("수색 중 공격자가 표적"), AI->GetCurrentTarget() == B);
	TestTrue(TEXT("공격자 위치부터 수색"), AI->ThreatMemory->GetLastSeenLocation(B).Equals(B->GetActorLocation(), 1.0f));
	TestEqual(TEXT("수색 시간을 다시 센다"), AI->SearchElapsed, 0.0f);
	TestEqual(TEXT("수색 상태 유지"), AI->GetBehavior(), EPDHunterBehavior::Search);
	// 같은 자리에서 다시 맞으면(펠릿·연사) 수색을 처음부터 하지 않는다.
	AI->SearchElapsed = 1.0f;
	Hit(B);
	TestEqual(TEXT("같은 자리 중복 피격은 무시"), AI->SearchElapsed, 1.0f);
	// 자리를 옮겨 쏘면 새 위치로 다시 수색한다.
	B->SetActorLocation(FVector(-2000, 1500, 0));
	Hit(B);
	TestTrue(TEXT("옮긴 위치부터 수색"), AI->ThreatMemory->GetLastSeenLocation(B).Equals(B->GetActorLocation(), 1.0f));
	TestEqual(TEXT("옮긴 뒤 수색 시간을 다시 센다"), AI->SearchElapsed, 0.0f);
	return true;
}
#endif
