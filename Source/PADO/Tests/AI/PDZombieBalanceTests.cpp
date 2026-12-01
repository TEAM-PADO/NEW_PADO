#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"
#include "AI/Zombie/Dispatch/PDZombieDispatchSubsystem.h"
#include "AI/Zombie/Noise/PDZombieNoiseSubsystem.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/Zombie/PDZombieBalanceData.h"
#include "AI/Zombie/PDZombieController.h"
#include "AI/Zombie/PDZombieStatsData.h"
#include "AI/Zombie/PDZombieCorpseComponent.h"
#include "Interaction/Struct/PDInteractionContextStruct.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Tests/PDTestWorldUtils.h"

namespace PDZombieBalanceTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	struct FOverrideScope
	{
		UPDZombieBalanceData* Data = NewObject<UPDZombieBalanceData>(GetTransientPackage());
		FOverrideScope() { Data->AddToRoot(); UPDZombieBalanceData::SetOverride(Data); }
		~FOverrideScope() { UPDZombieBalanceData::SetOverride(nullptr); Data->RemoveFromRoot(); }
	};

	const UPDZombieStatsData* GetBlueprintStats(const TCHAR* Name)
	{
		const UClass* Class = LoadClass<APDZombie>(nullptr, *FString::Printf(TEXT("/Game/PADO/AI/BluePrints/Zombie/%s.%s_C"), Name, Name));
		return Class ? &Class->GetDefaultObject<APDZombie>()->GetStats() : nullptr;
	}

	/** 에디터에서 에셋 값을 고친 것처럼 알린다. */
	void NotifyEdited(UPDZombieStatsData& Data)
	{
		FPropertyChangedEvent Event(nullptr);
		Data.PostEditChangeProperty(Event);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieBalanceTest,
	"PADO.AI.Zombie.Balance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieBalanceTest::RunTest(const FString& Parameters)
{
	using namespace PDZombieBalanceTests;
	TestNotNull(TEXT("공용 에셋 DA_ZombieBalance가 있음"), LoadObject<UPDZombieBalanceData>(nullptr, UPDZombieBalanceData::AssetPath));

	// 코드 기본값은 기존 고정값과 같다.
	const UPDZombieBalanceData* Defaults = GetDefault<UPDZombieBalanceData>();
	TestTrue(TEXT("소음 점수 기본값"), Defaults->GunshotPoints == 1 && Defaults->ExplosionPoints == 3 && Defaults->SpawnScore == 10);
	TestTrue(TEXT("소음 시간 기본값"), Defaults->ScoreDecayInterval == 2.0f && Defaults->ZoneReuseSeconds == 45.0f);
	TestTrue(TEXT("생성 수 기본값"), Defaults->MinSpawnCount == 1 && Defaults->MaxSpawnCount == 2);
	TestTrue(TEXT("생성 금지 기본값"), Defaults->SpawnVisibleDistance == 3000.0f && Defaults->SpawnViewHalfAngleDegrees == 60.0f &&
		Defaults->SpawnNearBlockDistance == 1000.0f);
	TestTrue(TEXT("예산 기본값 4/6/8/10"), Defaults->RaidSpawnBudget.Get(1) == 4 && Defaults->RaidSpawnBudget.Get(2) == 6 &&
		Defaults->RaidSpawnBudget.Get(3) == 8 && Defaults->RaidSpawnBudget.Get(4) == 10);
	TestTrue(TEXT("파견 시간 기본값"), Defaults->FirstDispatchDelay == 60.0f && Defaults->DispatchInterval == 30.0f &&
		Defaults->GetWarningLeadSeconds() == 3.0f);
	TestTrue(TEXT("회차당 1~4마리"), Defaults->DispatchWaveCount.Get(1) == 1 && Defaults->DispatchWaveCount.Get(4) == 4);
	TestTrue(TEXT("생존 상한 4/6/8/10"), Defaults->DispatchAliveCap.Get(1) == 4 && Defaults->DispatchAliveCap.Get(2) == 6 &&
		Defaults->DispatchAliveCap.Get(3) == 8 && Defaults->DispatchAliveCap.Get(4) == 10);
	TestTrue(TEXT("포위 기본값(옛 고정값)"), Defaults->SurroundRadius == 150.0f && Defaults->SurroundEngageDistance == 500.0f &&
		Defaults->SurroundMaxArcDegrees == 180.0f && Defaults->SurroundMaxStepDegrees == 45.0f);
	TestTrue(TEXT("판단 주기 기본값(옛 고정값)"), Defaults->DecisionRefreshInterval == 0.25f && Defaults->QuietDistance == 3000.0f &&
		Defaults->QuietDecisionRefreshInterval == 1.0f && Defaults->FootstepCheckInterval == 0.5f);
	TestTrue(TEXT("성능 기본값"), Defaults->QuietStateTreeTickInterval == 0.2f && Defaults->QuietMovementTickInterval == 0.05f && Defaults->OffscreenAnimationDistance == 3000.0f);

	// 좀비 BP 2종은 종류별 수치 에셋을 쓰고, 값은 이전(BP·StateTree에 있던 값)과 같다.
	const UPDZombieStatsData* Normal = GetBlueprintStats(TEXT("BP_PDZombie"));
	const UPDZombieStatsData* Disruptor = GetBlueprintStats(TEXT("BP_PDZombie_Disruptor"));
	if (TestNotNull(TEXT("일반 좀비 수치 에셋"), Normal) && TestNotNull(TEXT("방해 좀비 수치 에셋"), Disruptor))
	{
		TestEqual(TEXT("일반 BP는 DA_ZombieStats_Normal"), Normal->GetName(), FString(TEXT("DA_ZombieStats_Normal")));
		TestEqual(TEXT("방해 BP는 DA_ZombieStats_Disruptor"), Disruptor->GetName(), FString(TEXT("DA_ZombieStats_Disruptor")));
		TestTrue(TEXT("일반 좀비 값"), Normal->MaxHealth == 120.0f && Normal->ChaseSpeed == 550.0f && Normal->AttackDamage == 15.0f &&
			Normal->AttackMoveSpeedScale == 1.0f && Normal->FootstepRehearSeconds == 3.0f);
		TestTrue(TEXT("방해 좀비 값"), Disruptor->MaxHealth == 80.0f && Disruptor->ChaseSpeed == 600.0f && Disruptor->AttackDamage == 10.0f &&
			FMath::IsNearlyEqual(Disruptor->WindupSeconds, 0.6f));
		TestTrue(TEXT("StateTree에 있던 배회·조사·수색 값"), Normal->WanderRadius == 300.0f && Normal->MinWanderWaitSeconds == 3.0f &&
			Normal->MaxWanderWaitSeconds == 6.0f && Normal->InvestigateLookSeconds == 4.0f && Normal->InvestigateSweepRadius == 400.0f &&
			Normal->LoudNoiseScale == 1.5f && Normal->SearchSeconds == 4.0f && Normal->SearchRadius == 600.0f);
	}
	TestTrue(TEXT("에셋이 없으면 코드 기본값"), &GetDefault<APDZombie>()->GetStats() == GetDefault<UPDZombieStatsData>());

	// 인원 범위 밖은 가까운 값, 음수는 0.
	const FPDZombiePlayerCountValues Values(5, 6, 7, -1);
	TestEqual(TEXT("0명은 1인 값"), Values.Get(0), 5);
	TestEqual(TEXT("5명은 4인 값"), Values.Get(5), 0);

	// 덮어쓴 값이 규칙에 그대로 쓰이고, 맞지 않는 값은 보정한다.
	{
		FOverrideScope Override;
		Override.Data->FirstDispatchDelay = 90.0f;
		Override.Data->DispatchInterval = 20.0f;
		Override.Data->WarningLeadSeconds = 50.0f;
		Override.Data->DispatchWaveCount = FPDZombiePlayerCountValues(2, 2, 3, 5);
		Override.Data->RaidSpawnBudget = FPDZombiePlayerCountValues(7, 0, 0, 0);
		Override.Data->GunshotPoints = 4;
		Override.Data->MinSpawnCount = 3;
		Override.Data->MaxSpawnCount = 1;
		TestEqual(TEXT("첫 파견 시간 반영"), PDZombieDispatchRules::GetFirstDispatchDelay(), 90.0f);
		TestEqual(TEXT("포효 시간은 간격보다 길지 않게"), PDZombieDispatchRules::GetWarningLeadSeconds(), 20.0f);
		TestEqual(TEXT("회차당 마리 수 반영"), PDZombieDispatchRules::GetWaveCount(1), 2);
		TestEqual(TEXT("예산 반영"), PDZombieNoiseRules::GetRaidBudget(1), 7);
		TestEqual(TEXT("총성 점수 반영"), PDZombieNoiseRules::GetPoints(TEXT("Gunshot")), 4);
		TestEqual(TEXT("최대 생성 수는 최소보다 작지 않게"), Override.Data->GetMaxSpawnCount(), 3);
	}

	// 수치 에셋의 시야·청각 값이 빙의할 때 인지 설정에 들어간다.
	UPDZombieStatsData* Stats = NewObject<UPDZombieStatsData>(GetTransientPackage());
	Stats->AddToRoot();
	ON_SCOPE_EXIT { Stats->RemoveFromRoot(); };
	Stats->SightRadius = 2000.0f;
	Stats->LoseSightRadius = 1000.0f;
	Stats->PeripheralVisionAngleDegrees = 45.0f;
	Stats->HearingRange = 2500.0f;
	FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	const FTransform Transform(FRotator::ZeroRotator, FVector(0.0f, 0.0f, 100.0f));
	APDZombie* Zombie = Scope.World->SpawnActorDeferred<APDZombie>(APDZombie::StaticClass(), Transform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("좀비"), Zombie)) return false;
	Zombie->AutoPossessAI = EAutoPossessAI::Disabled;
	Zombie->Stats = Stats;
	Zombie->FinishSpawning(Transform);
	Zombie->DispatchBeginPlay();
	APDZombieController* AI = Scope.World->SpawnActor<APDZombieController>();
	if (!TestNotNull(TEXT("좀비 AI"), AI)) return false;
	AI->Possess(Zombie);
	TestEqual(TEXT("시야 거리 적용"), AI->SightConfig->SightRadius, 2000.0f);
	TestEqual(TEXT("놓치는 거리는 시야 거리보다 작지 않게"), AI->SightConfig->LoseSightRadius, 2000.0f);
	TestEqual(TEXT("시야 반각 적용"), AI->SightConfig->PeripheralVisionAngleDegrees, 45.0f);
	TestEqual(TEXT("기타 소리 청각 거리 적용"), AI->HearingConfig->HearingRange, 2500.0f);

	// PIE 중 기획 조정: 에셋 값을 고치면 살아 있는 좀비에 바로 반영된다.
	UPDAbilitySystemComponent* ASC = Zombie->GetPDAbilitySystemComponent();
	auto GetAttribute = [ASC](const FGameplayAttribute& Attribute) { return ASC ? ASC->GetNumericAttribute(Attribute) : -1.0f; };
	TestEqual(TEXT("시작 체력은 에셋 최대 체력"), GetAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 200.0f);
	Stats->SightRadius = 2600.0f;
	Stats->WalkSpeed = 90.0f;
	Stats->MaxHealth = 300.0f;
	NotifyEdited(*Stats);
	TestEqual(TEXT("고친 시야 거리 바로 반영"), AI->SightConfig->SightRadius, 2600.0f);
	TestEqual(TEXT("고친 보행 속도 바로 반영"), Zombie->GetCharacterMovement()->MaxWalkSpeed, 90.0f);
	TestEqual(TEXT("최대 체력을 바꾸면 체력 비율 유지"), GetAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 300.0f);
	UPDZombieStatsData* Other = NewObject<UPDZombieStatsData>(GetTransientPackage());
	Other->WalkSpeed = 10.0f;
	NotifyEdited(*Other);
	TestEqual(TEXT("다른 에셋을 고치면 영향 없음"), Zombie->GetCharacterMovement()->MaxWalkSpeed, 90.0f);

	// 성능: 화면 밖 좀비는 듣는 위치에서 가까울 때만 자세(발소리 알림)까지 갱신한다.
	Zombie->ApplyOffscreenAnimation(Zombie->GetActorLocation() + FVector(2000.0f, 0.0f, 0.0f));
	TestTrue(TEXT("가까운 화면 밖 좀비는 자세 갱신"), Zombie->GetMesh()->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::AlwaysTickPose);
	Zombie->ApplyOffscreenAnimation(Zombie->GetActorLocation() + FVector(3500.0f, 0.0f, 0.0f));
	TestTrue(TEXT("먼 화면 밖 좀비는 몽타주만 갱신"), Zombie->GetMesh()->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered);
	TestTrue(TEXT("URO 보간 프레임에는 물리 뼈·경계 갱신 생략"), Zombie->GetMesh()->bSkipKinematicUpdateWhenInterpolating &&
		Zombie->GetMesh()->bSkipBoundsUpdateWhenInterpolating);
	TestFalse(TEXT("공격하지 않을 때는 좀비 액터 틱 꺼짐"), Zombie->IsActorTickEnabled());

	// 성능: 할 일 없이 먼(플레이어 없음) 좀비는 StateTree를 덜 자주 돌리고, 할 일이 생기면 바로 매 프레임으로 되돌린다.
	AI->ScheduleRefresh(APDZombieController::FDecision());
	TestEqual(TEXT("먼 대기 좀비는 행동 갱신 간격 0.2초"), AI->StateTreeAI->GetComponentTickInterval(), 0.2f);
	TestEqual(TEXT("먼 대기 좀비는 이동 갱신 간격 0.05초"), Zombie->GetCharacterMovement()->GetComponentTickInterval(), 0.05f);
	APDZombieController::FDecision Busy;
	Busy.bHasNoise = true;
	AI->ScheduleRefresh(Busy);
	TestEqual(TEXT("할 일이 생기면 매 프레임"), AI->StateTreeAI->GetComponentTickInterval(), 0.0f);
	TestEqual(TEXT("할 일이 생기면 이동도 매 프레임"), Zombie->GetCharacterMovement()->GetComponentTickInterval(), 0.0f);
	TestFalse(TEXT("서 있을 때는 바닥을 매 프레임 찾지 않음"), Zombie->GetCharacterMovement()->bAlwaysCheckFloor);

	// 좀비는 아이템이 없다: 시체를 열 수 없고, 죽으면 시체 사라지는 시간(기본 10초) 뒤 사라진다.
	TestEqual(TEXT("시체 사라지는 시간 기본 10초"), GetDefault<UPDZombieStatsData>()->CorpseLifeSeconds, 10.0f);
	// 코드 고정값에서 옮긴 밸런스 데이터 값(승인안 §29): 기본값은 옮기기 전과 같다.
	const UPDZombieStatsData* StatDefaults = GetDefault<UPDZombieStatsData>();
	TestEqual(TEXT("이동 중 회전 속도 540"), StatDefaults->MoveTurnRateDegrees, 540.0f);
	TestEqual(TEXT("제자리 회전 완료 각도 3"), StatDefaults->TurnInPlaceFacingTolerance, 3.0f);
	TestEqual(TEXT("공격 동작 끝 섞기 0.3"), StatDefaults->AttackEndBlendSeconds, 0.3f);
	TestEqual(TEXT("던지기 전 회전 최소 0.3"), StatDefaults->ThrowTurnMinSeconds, 0.3f);
	TestTrue(TEXT("둘레 돌기 200/300/10"), StatDefaults->ThrowOrbitStep == 200.0f && StatDefaults->ThrowOrbitMinRadius == 300.0f && StatDefaults->ThrowOrbitStartAngle == 10.0f);
	TestTrue(TEXT("숨기 6/2/1/0.5"), StatDefaults->PounceHoldSeconds == 6.0f && StatDefaults->HideRepickSeconds == 2.0f &&
		StatDefaults->HidePathCheckSeconds == 1.0f && StatDefaults->HideCoverCheckSeconds == 0.5f);
	TestEqual(TEXT("복귀 재시도 5"), StatDefaults->ReturnRetrySeconds, 5.0f);
	Zombie->SetMovementPace(true);
	TestEqual(TEXT("이동 회전 속도가 데이터 값으로 적용"), static_cast<float>(Zombie->GetCharacterMovement()->RotationRate.Yaw), Zombie->GetStats().MoveTurnRateDegrees);
	UPDZombieCorpseComponent* Corpse = Cast<UPDZombieCorpseComponent>(Zombie->GetCorpseLootComponent());
	if (TestNotNull(TEXT("좀비 시체 컴포넌트"), Corpse))
	{
		TestFalse(TEXT("시체 상호작용 불가"), Corpse->CanInteract_Implementation(FPDInteractionContextStruct()));
	}
	Stats->CorpseLifeSeconds = 10.0f;
	Zombie->HandleLifeStateChanged(EPDLifeState::Alive, EPDLifeState::Dead);
	TestEqual(TEXT("죽으면 10초 뒤 사라짐"), Zombie->GetLifeSpan(), 10.0f, 0.1f);

	const APDZombie* ZombieDefaults = GetDefault<APDZombie>();
	TestTrue(TEXT("좀비 시야 기본값은 기존 고정값과 같음"), ZombieDefaults->GetSightRadius() == 1500.0f &&
		ZombieDefaults->GetLoseSightRadius() == 1800.0f && ZombieDefaults->GetPeripheralVisionAngleDegrees() == 70.0f &&
		ZombieDefaults->GetHearingRange() == 3000.0f);
	return true;
}

#endif
