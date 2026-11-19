#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoAIController.h"
#include "AI/Boss/Octo/PDOctoConfigData.h"
#include "AI/Boss/Octo/PDOctoStateTreeTasks.h"
#include "AI/Boss/PDBossArena.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerState.h"
#include "GameFramework/PlayerController.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoLifecycleTest, "PADO.AI.Octo.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoSightViewPointTest, "PADO.AI.Octo.SightViewPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDOctoLifecycleTests
{
	constexpr float Step = 0.1f;

	enum class EState : uint8 { Idle, Chase, Search, Return };

	/**
	 * StateTree 실행기 대신 ST_Octo의 전환 표를 따라 한다(태스크 판단 → 전환 → 다음 상태 진입).
	 * Idle·Search·Return: Octo Has Target이면 Chase. 완료: Chase → Search, Search → Return, Return → Idle.
	 * 에셋 전환 표를 바꾸면 이 대역도 함께 고친다.
	 */
	struct FDriver
	{
		APDOctoAIController& AI;
		EState State = EState::Idle;
		FPDOctoIdleTaskData Idle;
		FPDOctoChaseTaskData Chase;
		FPDOctoSearchTaskData Search;
		FPDOctoReturnTaskData Return;

		explicit FDriver(APDOctoAIController& InAI) : AI(InAI) { FPDOctoIdleTask::Begin(AI, Idle); }

		void Enter(const EState Next)
		{
			if (State == EState::Search) FPDOctoSearchTask::End(AI);
			State = Next;
			switch (Next)
			{
			case EState::Idle: FPDOctoIdleTask::Begin(AI, Idle); break;
			case EState::Chase:
				FPDOctoChaseTask::Begin(AI, Chase);
				if (FPDOctoChaseTask::Step(AI, Chase, 0.0f) == EStateTreeRunStatus::Succeeded) Enter(EState::Search);
				break;
			case EState::Search: FPDOctoSearchTask::Begin(AI, Search); break;
			case EState::Return: FPDOctoReturnTask::Begin(AI, Return); break;
			}
		}

		void Tick(const TArray<AActor*>& Visible)
		{
			++GFrameCounter;
			AI.SetVisibleActorsForTests(Visible);
			if (!AI.CanAct()) return;
			EStateTreeRunStatus Result = EStateTreeRunStatus::Running;
			switch (State)
			{
			case EState::Idle: Result = FPDOctoIdleTask::Step(AI, Idle, Step); break;
			case EState::Chase: Result = FPDOctoChaseTask::Step(AI, Chase, Step); break;
			case EState::Search: Result = FPDOctoSearchTask::Step(AI, Search, Step); break;
			case EState::Return: Result = FPDOctoReturnTask::Step(AI, Return, Step); break;
			}
			if (State != EState::Chase && AI.HasCombatTarget()) { Enter(EState::Chase); return; }
			if (Result != EStateTreeRunStatus::Succeeded) return;
			if (State == EState::Chase) Enter(EState::Search);
			else if (State == EState::Search) Enter(EState::Return);
			else if (State == EState::Return) Enter(EState::Idle);
		}

		void Run(const TArray<AActor*>& Visible, const float Seconds)
		{
			const int32 Steps = FMath::RoundToInt(Seconds / Step);
			for (int32 Index = 0; Index < Steps; ++Index) Tick(Visible);
		}
	};

	APDOctoAIController* SpawnOcto(UWorld& World, APDOcto*& OutOcto)
	{
		OutOcto = World.SpawnActorDeferred<APDOcto>(APDOcto::StaticClass(), FTransform::Identity, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!OutOcto) return nullptr;
		OutOcto->AutoPossessAI = EAutoPossessAI::Disabled;
		OutOcto->FinishSpawning(FTransform::Identity);
		APDOctoAIController* AI = World.SpawnActorDeferred<APDOctoAIController>(APDOctoAIController::StaticClass(),
			FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!AI) return nullptr;
		AI->SetSkipStateTreeStartForTests(true);
		AI->FinishSpawning(FTransform::Identity);
		AI->Possess(OutOcto);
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

	UPDAbilitySystemComponent* GetPlayerASC(const ATPSCharacterBase& Player)
	{
		const APDPlayerState* State = Cast<APDPlayerState>(Player.GetPlayerState());
		return State ? State->GetPDAbilitySystemComponent() : nullptr;
	}
}

/**
 * 옥토 1단계(공격 없음): 레이드 초기화 → 구역 안 시야·피격 교전 → 추격 → 수색 → 귀환·초기화 → 사망·레이드 종료 정지.
 * 대역: 지각 대신 보이는 대상 목록을 넣고(유효 표적·구역 검사는 실제 코드), StateTree 대신 위 전환 표로 태스크를 직접 부른다.
 * 범위 밖: 실제 지각·NavMesh 이동(시험 월드에 NavMesh가 없어 이동 요청은 즉시 실패로 끝난다), ST_Octo 에셋 연결, 애니메이션.
 */
bool FPDOctoLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace PDOctoLifecycleTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = SpawnOcto(*World, Octo);
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	// 구역 밖 플레이어(20m)와 구역 안 플레이어.
	ATPSCharacterBase* Outside = SpawnPossessedPlayer(*World, Spawn, FVector(2000, 0, 0));
	ATPSCharacterBase* Inside = SpawnPossessedPlayer(*World, Spawn, FVector(800, 0, 0));
	ATPSCharacterBase* Downed = SpawnPossessedPlayer(*World, Spawn, FVector(0, 600, 0));
	UPDAbilitySystemComponent* OctoASC = Octo ? Octo->GetPDAbilitySystemComponent() : nullptr;
	if (!AI || !Octo || !Arena || !Outside || !Inside || !Downed || !OctoASC || !GetPlayerASC(*Inside) || !GetPlayerASC(*Outside))
	{
		AddError(TEXT("Octo test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	// 기본 Box 5000의 1/4: 가로·세로 ±12.5m 구역.
	Arena->SetActorScale3D(FVector(0.25f, 0.25f, 1.0f));
	Octo->Arena = Arena;
	// 시작 위치 기록과 보스 공통의 피해 참여·사망 구독은 BeginPlay에서 연결된다.
	Octo->DispatchBeginPlay();
	const UPDOctoConfigData& Config = Octo->GetConfig();

	// 기절 플레이어(구역 안): 빈사를 켠 뒤 치명 피해.
	{
		UPDHealthComponent* Health = Downed->GetHealthComponent();
		FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health, true);
		FindFProperty<FFloatProperty>(UPDHealthComponent::StaticClass(), TEXT("MaxDownedHealth"))->SetPropertyValue_InContainer(Health, 60.0f);
		if (UPDAbilitySystemComponent* DownedASC = GetPlayerASC(*Downed)) UPDGE_Damage::ApplyDamage(*DownedASC, *DownedASC, 1000.0f, Downed);
		TestTrue(TEXT("The downed player is downed"), Health->IsDowned());
	}

	FDriver Driver(*AI);
	const TArray<AActor*> None;
	const TArray<AActor*> SeeInside = {Inside};

	// 레이드 초기화 전에는 구역 안 플레이어를 봐도 대기.
	Driver.Run(SeeInside, 0.5f);
	TestTrue(TEXT("Idle before raid init"), Driver.State == EState::Idle);
	TestEqual(TEXT("Dormant before raid init"), Octo->GetEncounterPhase(), EPDBossEncounterPhase::Dormant);
	TestTrue(TEXT("1-player raid init"), Octo->InitializeForRaid(1));
	const float MaxHealth = OctoASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute());

	// 구역 밖 플레이어는 보여도, 구역 밖에서 쏴도 교전하지 않는다. 기절자도 표적이 아니다.
	Driver.Run({Outside, Downed}, 0.5f);
	UPDGE_Damage::ApplyDamage(*GetPlayerASC(*Outside), *OctoASC, 10.0f, Outside);
	Driver.Run(None, 0.2f);
	TestTrue(TEXT("Outside and downed players do not start combat"), Driver.State == EState::Idle);
	TestFalse(TEXT("A downed player is not eligible"), AI->IsEligibleTarget(Downed));

	// 구역 안 시야 → 교전(기본 발견 시간 0초).
	Driver.Run(SeeInside, Step);
	TestTrue(TEXT("Sight inside the arena starts the chase"), Driver.State == EState::Chase);
	TestEqual(TEXT("Engaged phase"), Octo->GetEncounterPhase(), EPDBossEncounterPhase::Engaged);
	TestTrue(TEXT("The seen player is the target"), AI->GetCurrentTarget() == Inside);
	// 시험 월드에는 NavMesh가 없어 이동하지 않는다. 시작 위치에서 떨어진 자리로 옮겨 귀환 도착을 따로 확인한다.
	Octo->SetActorLocation(FVector(500, 0, 0));

	// 시야 상실 → 마지막 목격 위치 수색 → 귀환.
	const FVector SeenAt = Inside->GetActorLocation();
	Inside->SetActorLocation(FVector(1000, 300, 0));
	Driver.Run(None, Step);
	TestTrue(TEXT("Losing sight starts the search"), Driver.State == EState::Search);
	TestTrue(TEXT("The search uses the last seen location"),
		AI->GetTargetSensing()->HasLastSeenLocation() && AI->GetTargetSensing()->GetLastSeenLocation().Equals(SeenAt, 1.0f));
	TestNull(TEXT("No target while searching"), AI->GetCurrentTarget());
	Driver.Run(None, Config.SearchSeconds - 0.3f);
	TestTrue(TEXT("Searching during the search time"), Driver.State == EState::Search);
	Driver.Run(None, 0.5f);
	TestTrue(TEXT("No rediscovery returns home"), Driver.State == EState::Return);
	TestEqual(TEXT("Returning phase"), Octo->GetEncounterPhase(), EPDBossEncounterPhase::Returning);

	// 귀환 중 구역 안 플레이어의 피격(보이지 않음) → 재교전.
	UPDGE_Damage::ApplyDamage(*GetPlayerASC(*Inside), *OctoASC, 10.0f, Inside);
	Driver.Run(None, Step);
	TestTrue(TEXT("A hit while returning re-engages"), Driver.State == EState::Chase || Driver.State == EState::Search);
	TestEqual(TEXT("Re-engaged phase"), Octo->GetEncounterPhase(), EPDBossEncounterPhase::Engaged);
	TestEqual(TEXT("Damage applied"), OctoASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), MaxHealth - 20.0f);

	// 오래된 피격 단서로는 교전하지 않는다(보이지 않는 공격자의 나중 위치를 읽지 않는다).
	Driver.Run(None, Config.SearchSeconds + 0.5f);
	TestTrue(TEXT("Back to returning"), Driver.State == EState::Return);
	UPDGE_Damage::ApplyDamage(*GetPlayerASC(*Inside), *OctoASC, 10.0f, Inside);
	// 판단 없이 월드 시간만 단서 유효 시간보다 길게 보낸다.
	const int32 StaleTicks = FMath::CeilToInt((AI->GetPendingAttackerMaxAge() + 0.1f) / Step);
	for (int32 Index = 0; Index < StaleTicks; ++Index)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_TimeOnly, Step);
	}
	Driver.Run(None, Step);
	TestTrue(TEXT("A stale hit clue does not re-engage"), Driver.State == EState::Return);

	// 시작 위치 도착 → 귀환 초기화(HP 회복, 피해 참여 초기화, 대기).
	Octo->SetActorLocation(FVector::ZeroVector);
	Driver.Run(None, Step);
	TestTrue(TEXT("Arriving home goes idle"), Driver.State == EState::Idle);
	TestEqual(TEXT("Dormant after return"), Octo->GetEncounterPhase(), EPDBossEncounterPhase::Dormant);
	TestEqual(TEXT("Health restored on return"), OctoASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), MaxHealth);
	TestFalse(TEXT("No last seen location after return"), AI->GetTargetSensing()->HasLastSeenLocation());
	TestEqual(TEXT("Damage contribution cleared"), Octo->GetDamageContribution(Inside->GetPlayerState()), 0.0f);

	// 재교전 후 처치 → 정지.
	Driver.Run(SeeInside, Step);
	TestTrue(TEXT("Engages again after return"), Driver.State == EState::Chase);
	UPDGE_Damage::ApplyDamage(*GetPlayerASC(*Inside), *OctoASC, MaxHealth * 10.0f, Inside);
	PDTestWorldUtils::AdvanceTimers(*World, Step);
	TestEqual(TEXT("Dead phase"), Octo->GetEncounterPhase(), EPDBossEncounterPhase::Dead);
	TestTrue(TEXT("The controller stops on death"), AI->IsStopped());
	TestNull(TEXT("No target after death"), AI->GetCurrentTarget());
	Driver.Run(SeeInside, 0.3f);
	TestFalse(TEXT("No engagement after death"), AI->HasCombatTarget());

	// 레이드 종료 → 다음 판단에서 정지.
	APDOcto* Second = nullptr;
	APDOctoAIController* SecondAI = SpawnOcto(*World, Second);
	if (TestNotNull(TEXT("Second Octo"), SecondAI))
	{
		Second->Arena = Arena;
		Second->DispatchBeginPlay();
		Second->InitializeForRaid(1);
		FDriver SecondDriver(*SecondAI);
		SecondDriver.Run(SeeInside, Step);
		TestTrue(TEXT("Second Octo engages"), SecondDriver.State == EState::Chase);
		Second->EndBossRaid();
		SecondDriver.Run(SeeInside, Step);
		TestTrue(TEXT("Raid end stops the controller"), SecondAI->IsStopped());
		TestNull(TEXT("Raid end clears the target"), SecondAI->GetCurrentTarget());
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 감지 시야와 조준·주시 시점 분리. 감지(Pawn·컨트롤러의 GetActorEyesViewPoint)는 캡슐 중심 + 눈 높이와 몸 Yaw만,
 * 조준(컨트롤러의 GetPlayerViewPoint)은 기존처럼 Pawn 시점 위치와 주시로 기운 컨트롤 회전이다.
 * 범위 밖: 실제 Perception 쿼리 결과, 애니메이션 재생 중 값(본을 읽지 않으므로 계산식으로만 확인한다).
 */
bool FPDOctoSightViewPointTest::RunTest(const FString& Parameters)
{
	using namespace PDOctoLifecycleTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo sight world"), World)) return false;
	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = SpawnOcto(*World, Octo);
	if (!TestNotNull(TEXT("Octo controller"), AI))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	const float EyeHeight = Octo->GetConfig().SightEyeHeightOffset;
	Octo->SetActorLocation(FVector(100, 200, 300));
	Octo->SetActorRotation(FRotator(0, 30, 0));
	// 가까운 플레이어를 내려다보는 주시 상태: 컨트롤 회전이 아래로 기울고 몸과 다른 Yaw를 가진다.
	AI->SetControlRotation(FRotator(-40, 50, 0));

	FVector PawnEye;
	FRotator PawnSight;
	Octo->GetActorEyesViewPoint(PawnEye, PawnSight);
	TestTrue(TEXT("Sight location is capsule center plus eye height"), PawnEye.Equals(FVector(100, 200, 300 + EyeHeight), 0.01f));
	TestTrue(TEXT("Sight has no pitch or roll"), FMath::IsNearlyZero(PawnSight.Pitch) && FMath::IsNearlyZero(PawnSight.Roll));
	TestTrue(TEXT("Sight follows the body yaw, not the focus"), FMath::IsNearlyEqual(PawnSight.Yaw, 30.0, 0.01));

	// Perception은 컨트롤러의 GetActorEyesViewPoint(Pawn 위임)를 읽는다. 감지 컴포넌트는 Pawn을 직접 읽는다.
	FVector ControllerEye;
	FRotator ControllerSight;
	AI->GetActorEyesViewPoint(ControllerEye, ControllerSight);
	TestTrue(TEXT("Perception and the sensing component share one sight"),
		ControllerEye.Equals(PawnEye, 0.01f) && ControllerSight.Equals(PawnSight, 0.01f));

	// 몸이 돌면 시야 방향도 따라 돈다.
	Octo->SetActorRotation(FRotator(0, -120, 0));
	Octo->GetActorEyesViewPoint(PawnEye, PawnSight);
	TestTrue(TEXT("Sight turns with the body"), FMath::IsNearlyEqual(FRotator::NormalizeAxis(PawnSight.Yaw), -120.0, 0.01));

	// 조준·주시 시점은 그대로 기운 컨트롤 회전과 Pawn 시점 위치다.
	FVector AimLocation;
	FRotator AimRotation;
	AI->GetPlayerViewPoint(AimLocation, AimRotation);
	TestTrue(TEXT("Aim keeps the focus pitch"), AimRotation.Equals(AI->GetControlRotation(), 0.01f));
	TestTrue(TEXT("Aim keeps the pawn view location"), AimLocation.Equals(Octo->GetPawnViewLocation(), 0.01f));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
