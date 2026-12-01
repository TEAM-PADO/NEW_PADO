#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AI/Raider/PDRaiderFlameAbility.h"
#include "AI/Raider/PDRaiderAwarenessSubsystem.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AI/Raider/PDRaiderStatsComponent.h"
#include "AI/Raider/PDRaiderStatsData.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AI/Zombie/PDZombie.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "AI/Noise/PDNoiseMessage.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AIPerceptionComponent.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "TPSCharacterBase.h"

namespace PDRaiderTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	/** 위치만 있는 시험용 대상(플레이어 자리). */
	AActor* SpawnMarker(UWorld& World, const FVector& Location)
	{
		AActor* Actor = World.SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Root->SetMobility(EComponentMobility::Movable);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLocation(Location);
		return Actor;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderFaceTattooTest,
	"PADO.AI.Raider.FaceTattoo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderFaceTattooTest::RunTest(const FString& Parameters)
{
	// 무작위 선택 규칙: 목록이 비거나 '문신 없음' 확률 1이면 없음, 0이면 모든 번호가 고르게 나온다.
	const FRandomStream Random(1234);
	TestEqual(TEXT("No tattoos means no tattoo"), UPDRaiderStatsComponent::PickFaceTattoo(0, 0.0f, Random), INDEX_NONE);
	TestEqual(TEXT("No-tattoo chance 1 always gives none"), UPDRaiderStatsComponent::PickFaceTattoo(6, 1.0f, Random), INDEX_NONE);
	TSet<int32> Seen;
	bool bInRange = true;
	for (int32 Draw = 0; Draw < 300; ++Draw)
	{
		const int32 Pick = UPDRaiderStatsComponent::PickFaceTattoo(6, 0.0f, Random);
		bInRange &= Pick >= 0 && Pick < 6;
		Seen.Add(Pick);
	}
	TestTrue(TEXT("No-tattoo chance 0 always picks a listed tattoo"), bInRange);
	TestEqual(TEXT("Every tattoo can be picked"), Seen.Num(), 6);
	int32 NoTattooCount = 0;
	for (int32 Draw = 0; Draw < 1000; ++Draw)
	{
		NoTattooCount += UPDRaiderStatsComponent::PickFaceTattoo(6, 0.2f, Random) == INDEX_NONE;
	}
	TestTrue(TEXT("No-tattoo chance 0.2 gives about one in five"), NoTattooCount > 140 && NoTattooCount < 260);

	// 일반 약탈자 데이터의 문신 슬롯이 실제 얼굴 메시에 있고 재질이 비어 있지 않은지(재조립·재질 재생성 뒤 확인용).
	const UPDRaiderStatsData* Grunt = LoadObject<UPDRaiderStatsData>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Grunt.DA_RaiderStats_Grunt"));
	const UPDRaiderStatsData* Boss = LoadObject<UPDRaiderStatsData>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Boss.DA_RaiderStats_Boss"));
	USkeletalMesh* FaceMesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/PADO/MHC/Raider/Grunt/RaiderGrunt/Face/SKM_MHC_RaiderGrunt_FaceMesh.SKM_MHC_RaiderGrunt_FaceMesh"));
	if (!TestNotNull(TEXT("Grunt stats"), Grunt) || !TestNotNull(TEXT("Boss stats"), Boss) ||
		!TestNotNull(TEXT("Grunt face mesh"), FaceMesh)) return false;
	TestEqual(TEXT("The boss keeps its own face"), Boss->FaceTattoos.Num(), 0);
	TestEqual(TEXT("Grunts have six tattoos"), Grunt->FaceTattoos.Num(), 6);
	USkeletalMeshComponent* Face = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	Face->SetSkeletalMeshAsset(FaceMesh);
	for (int32 Index = 0; Index < Grunt->FaceTattoos.Num(); ++Index)
	{
		const FPDRaiderFaceTattoo& Tattoo = Grunt->FaceTattoos[Index];
		TestEqual(FString::Printf(TEXT("Tattoo %d covers the three skin slots"), Index + 1), Tattoo.SlotMaterials.Num(), 3);
		TestEqual(FString::Printf(TEXT("Tattoo %d changes every listed slot"), Index + 1),
			UPDRaiderStatsComponent::ApplyFaceTattoo(*Face, Tattoo), Tattoo.SlotMaterials.Num());
		for (const TPair<FName, TObjectPtr<UMaterialInterface>>& Slot : Tattoo.SlotMaterials)
		{
			TestTrue(FString::Printf(TEXT("Tattoo %d slot %s shows its material"), Index + 1, *Slot.Key.ToString()),
				Slot.Value && Face->GetMaterial(Face->GetMaterialIndex(Slot.Key)) == Slot.Value);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderFlamePulseTest,
	"PADO.AI.Raider.FlamePulse", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderFlamePulseTest::RunTest(const FString& Parameters)
{
	// 0.1초 판단 주기가 프레임만큼 늦게 와도 0.2초 간격 피해는 5초에 26번(시작 포함)이어야 한다(예전엔 약 20번).
	FRandomStream Random(7);
	double NextPulse = 0.2;
	int32 Pulses = 1;
	for (int32 Step = 1; Step <= 50; ++Step)
	{
		const double Now = Step * 0.1 + Random.FRandRange(0.0f, 0.03f);
		if (Now + 0.05 >= NextPulse)
		{
			NextPulse = UPDRaiderFlameAbility::GetNextPulseTime(NextPulse, Now, 0.2f, 0.1f);
			++Pulses;
		}
	}
	TestEqual(TEXT("Pulses keep the data interval despite a late update timer"), Pulses, 26);
	TestTrue(TEXT("The next pulse follows the schedule"), FMath::IsNearlyEqual(UPDRaiderFlameAbility::GetNextPulseTime(1.0, 1.05, 0.2f, 0.1f), 1.2));
	TestTrue(TEXT("After a long hitch the schedule restarts instead of catching up"),
		FMath::IsNearlyEqual(UPDRaiderFlameAbility::GetNextPulseTime(1.0, 2.5, 0.2f, 0.1f), 2.7));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderAllyDamageTest,
	"PADO.AI.Raider.AllyDamage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderAllyDamageTest::RunTest(const FString& Parameters)
{
	// 약탈자가 쏜 피해는 약탈자에게 막고(빗나간 소총탄이 보스를 맞히던 문제), 플레이어가 준 피해·피해가 아닌 효과는 그대로 둔다.
	PDRaiderTests::FWorldScope Scope;
	if (!TestNotNull(TEXT("World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	const FTransform Spawn(FRotator::ZeroRotator, FVector(0.0, 0.0, 100.0));
	APDRangedEnemy* Raider = World.SpawnActorDeferred<APDRangedEnemy>(APDRangedEnemy::StaticClass(), Spawn,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	APDRangedEnemyController* AI = World.SpawnActor<APDRangedEnemyController>();
	ATPSCharacterBase* Shooter = PDCharacterTestUtils::SpawnPlayerCharacter(&World, FVector(500.0, 0.0, 100.0));
	if (!Raider || !AI || !Shooter) return false;
	Raider->AutoPossessAI = EAutoPossessAI::Disabled;
	Raider->FinishSpawning(Spawn);
	NewObject<UPDRaiderStatsComponent>(Raider, TEXT("RaiderStats"))->RegisterComponent();   // 약탈자 = 스탯 컴포넌트가 있는 것
	AI->Possess(Raider);
	const auto MakeSpec = [](const UGameplayEffect* Effect, AActor* Instigator)
	{
		FGameplayEffectContextHandle Context(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());
		Context.AddInstigator(Instigator, Instigator);
		return FGameplayEffectSpec(Effect, Context, 1.0f);
	};
	const UGameplayEffect* Damage = GetDefault<UPDGE_Damage>();
	TestTrue(TEXT("Damage from a raider is ally damage"), UPDRaiderStatsComponent::IsDamageFromRaider(MakeSpec(Damage, Raider)));
	TestFalse(TEXT("Damage from a player is not"), UPDRaiderStatsComponent::IsDamageFromRaider(MakeSpec(Damage, Shooter)));
	const UGameplayEffect* NotDamage = NewObject<UGameplayEffect>(GetTransientPackage());
	TestFalse(TEXT("A non-damage effect from a raider is not blocked"), UPDRaiderStatsComponent::IsDamageFromRaider(MakeSpec(NotDamage, Raider)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderZombieHostilityTest,
	"PADO.AI.Raider.ZombieHostility", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderZombieHostilityTest::RunTest(const FString& Parameters)
{
	// 약탈자 컨트롤러 BP는 원본 BP_PDRangedEnemyController의 자식이고, IsHostile에 좀비만 더한다(약탈자 승인안 §41).
	PDRaiderTests::FWorldScope Scope;
	if (!TestNotNull(TEXT("World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	for (const TCHAR* Path : {TEXT("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderController.BP_PDRaiderController_C"),
		TEXT("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderBossController.BP_PDRaiderBossController_C")})
	{
		UClass* ControllerClass = LoadClass<APDRangedEnemyController>(nullptr, Path);
		if (!TestNotNull(Path, ControllerClass)) continue;
		const UClass* BaseBP = LoadClass<APDRangedEnemyController>(nullptr,
			TEXT("/Game/PADO/AI/BluePrints/RangedEnemy/BP_PDRangedEnemyController.BP_PDRangedEnemyController_C"));
		TestTrue(TEXT("The raider controller is a child of the base ranged enemy controller BP"), BaseBP && ControllerClass->IsChildOf(BaseBP));
		APDRangedEnemyController* AI = World.SpawnActor<APDRangedEnemyController>(ControllerClass);
		APDZombie* Zombie = World.SpawnActor<APDZombie>(FVector(600.0, 0.0, 100.0), FRotator::ZeroRotator);
		if (!AI || !Zombie) return false;
		TestTrue(TEXT("Raiders treat a live zombie as hostile"), AI->IsHostile(Zombie));
		TestFalse(TEXT("A plain actor is not hostile"), AI->IsHostile(PDRaiderTests::SpawnMarker(World, FVector(300.0, 0.0, 100.0))));
	}
	TestFalse(TEXT("A zombie is not a raider"), UPDRaiderStatsComponent::IsRaider(World.SpawnActor<APDZombie>()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderBossShoutTest,
	"PADO.AI.Raider.BossShout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderBossShoutTest::RunTest(const FString& Parameters)
{
	// 보스 외침: 플레이어를 처음 볼 때만(좀비는 세지 않음), 교전이 끝나고 리셋 시간이 지나야 다시.
	TestTrue(TEXT("First player target shouts"), UPDRaiderFlameState::ShouldShoutForBackup(true, false, 10.0, -1.0, 20.0f));
	TestFalse(TEXT("A zombie target does not shout"), UPDRaiderFlameState::ShouldShoutForBackup(false, false, 10.0, -1.0, 20.0f));
	TestFalse(TEXT("No second shout while still engaged"), UPDRaiderFlameState::ShouldShoutForBackup(true, true, 12.0, 11.9, 20.0f));
	TestFalse(TEXT("No shout when the player comes back within the reset time"), UPDRaiderFlameState::ShouldShoutForBackup(true, false, 25.0, 11.0, 20.0f));
	TestTrue(TEXT("Shouts again after the reset time"), UPDRaiderFlameState::ShouldShoutForBackup(true, false, 40.0, 11.0, 20.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderPeekPatternTest,
	"PADO.AI.Raider.PeekPattern", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderPeekPatternTest::RunTest(const FString& Parameters)
{
	// §54 엿보기 패턴: 창(15초) 안에 짧게 나와 맞힌 횟수가 3회 이상일 때만, 오래된 기록은 지운다.
	TArray<double> Peeks = {1.0, 5.0};
	TestFalse(TEXT("Two peeks are not a pattern"), UPDRaiderFlameAbility::HasPeekPattern(Peeks, 6.0, 15.0f, 3));
	Peeks.Add(9.0);
	TestTrue(TEXT("Three peeks in the window are a pattern"), UPDRaiderFlameAbility::HasPeekPattern(Peeks, 10.0, 15.0f, 3));
	TestFalse(TEXT("Old peeks fall out of the window"), UPDRaiderFlameAbility::HasPeekPattern(Peeks, 18.0, 15.0f, 3));
	TestEqual(TEXT("Only peeks inside the window are kept"), Peeks.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderCirclingTest,
	"PADO.AI.Raider.Circling", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderCirclingTest::RunTest(const FString& Parameters)
{
	// §55 건물 돌기: 놓칠 때마다 표적의 진행 방향이 같은 쪽으로 합쳐 150° 이상 꺾였으면 돌기, 방향도 맞게.
	auto OnRing = [](const float Degrees) { return FVector(FMath::Cos(FMath::DegreesToRadians(Degrees)) * 800.0f, FMath::Sin(FMath::DegreesToRadians(Degrees)) * 800.0f, 0.0f); };
	// 원을 따라 도는 속도(Sign +1 = 각이 커지는 쪽).
	auto Along = [](const float Degrees, const float Sign) { return FVector(-FMath::Sin(FMath::DegreesToRadians(Degrees)), FMath::Cos(FMath::DegreesToRadians(Degrees)), 0.0f) * 400.0f * Sign; };
	FVector Center;
	float Radius = 0.0f;
	int32 Direction = 0;
	TestTrue(TEXT("0-90-180 is circling"), UPDRaiderFlameAbility::DetectCircling({OnRing(0), OnRing(90), OnRing(180)},
		{Along(0, 1), Along(90, 1), Along(180, 1)}, 3, 150.0f, Center, Radius, Direction));
	TestEqual(TEXT("Growing yaw = +1"), Direction, 1);
	TestTrue(TEXT("The other way round"), UPDRaiderFlameAbility::DetectCircling({OnRing(180), OnRing(90), OnRing(0), OnRing(-90)},
		{Along(180, -1), Along(90, -1), Along(0, -1), Along(-90, -1)}, 3, 150.0f, Center, Radius, Direction));
	TestEqual(TEXT("Shrinking yaw = -1"), Direction, -1);
	TestFalse(TEXT("A short arc is not circling"), UPDRaiderFlameAbility::DetectCircling({OnRing(0), OnRing(30), OnRing(60)},
		{Along(0, 1), Along(30, 1), Along(60, 1)}, 3, 150.0f, Center, Radius, Direction));
	TestFalse(TEXT("Going back and forth is not circling"), UPDRaiderFlameAbility::DetectCircling(
		{FVector(0, 0, 0), FVector(300, 0, 0), FVector(0, 0, 0), FVector(300, 0, 0)},
		{FVector(400, 0, 0), FVector(-400, 0, 0), FVector(400, 0, 0), FVector(-400, 0, 0)}, 3, 150.0f, Center, Radius, Direction));
	// §56: 얇은 벽(Y축 방향) 둘레: 양쪽 면에서 반대로 달리며 놓침 = 진행 방향이 180°씩 뒤집혀도 같은 쪽으로 도는 것.
	TestTrue(TEXT("Round a thin wall is circling"), UPDRaiderFlameAbility::DetectCircling(
		{FVector(150, 0, 0), FVector(-150, 0, 0), FVector(150, 0, 0)},
		{FVector(0, 400, 0), FVector(0, -400, 0), FVector(0, 400, 0)}, 3, 150.0f, Center, Radius, Direction));
	TestEqual(TEXT("Thin wall way round"), Direction, 1);
	TestFalse(TEXT("Two places are too few"), UPDRaiderFlameAbility::DetectCircling({OnRing(0), OnRing(170)},
		{Along(0, 1), Along(170, 1)}, 3, 150.0f, Center, Radius, Direction));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderShotAwarenessTest,
	"PADO.AI.Raider.ShotAwareness", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderShotAwarenessTest::RunTest(const FString& Parameters)
{
	// 멀리서 쏜 총알이 맞거나 근처로 지나가면 시야를 넓혀 사수를 찾고, 대상 없이 시간이 지나면 원래 시야로 돌아간다.
	const FVector Start(0.0, 0.0, 0.0);
	const FVector Impact(5000.0, 0.0, 0.0);
	TestTrue(TEXT("Near the impact point"), UPDRaiderStatsComponent::IsNearShot(FVector(5200.0, 0.0, 0.0), Start, Impact, 300.0f, 0.0f));
	TestTrue(TEXT("Near the path the shot flew"), UPDRaiderStatsComponent::IsNearShot(FVector(2500.0, 250.0, 0.0), Start, Impact, 300.0f, 0.0f));
	TestFalse(TEXT("Far from the shot"), UPDRaiderStatsComponent::IsNearShot(FVector(2500.0, 800.0, 0.0), Start, Impact, 300.0f, 0.0f));
	TestTrue(TEXT("Spread widens the near range with distance"),
		UPDRaiderStatsComponent::IsNearShot(FVector(2500.0, 800.0, 0.0), Start, Impact, 300.0f, FMath::Tan(FMath::DegreesToRadians(15.0f))));

	PDRaiderTests::FWorldScope Scope;
	if (!TestNotNull(TEXT("World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	UClass* ControllerClass = LoadClass<APDRangedEnemyController>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderController.BP_PDRaiderController_C"));
	UPDRaiderStatsData* Data = LoadObject<UPDRaiderStatsData>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Grunt.DA_RaiderStats_Grunt"));
	if (!TestNotNull(TEXT("Raider controller"), ControllerClass) || !TestNotNull(TEXT("Grunt stats"), Data)) return false;
	// The controller's StateTree expects the BP pawn; only its perception is used here.
	AddExpectedError(TEXT("Could not find context actor"), EAutomationExpectedErrorFlags::Contains, 0);
	AddExpectedError(TEXT("Missing external data requirements"), EAutomationExpectedErrorFlags::Contains, 0);
	const FTransform Spawn(FRotator::ZeroRotator, FVector(0.0, 0.0, 100.0));
	APDRangedEnemy* Raider = World.SpawnActorDeferred<APDRangedEnemy>(APDRangedEnemy::StaticClass(), Spawn,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	APDRangedEnemyController* AI = World.SpawnActor<APDRangedEnemyController>(ControllerClass);
	ATPSCharacterBase* Shooter = PDCharacterTestUtils::SpawnPlayerCharacter(&World, FVector(5000.0, 0.0, 100.0));
	if (!Raider || !AI || !Shooter) return false;
	Raider->AutoPossessAI = EAutoPossessAI::Disabled;
	Raider->FinishSpawning(Spawn);
	AI->Possess(Raider);
	UPDRaiderStatsComponent* Stats = NewObject<UPDRaiderStatsComponent>(Raider, TEXT("RaiderStats"));
	if (FObjectProperty* StatsProperty = FindFProperty<FObjectProperty>(UPDRaiderStatsComponent::StaticClass(), TEXT("Stats")))
	{
		StatsProperty->SetObjectPropertyValue_InContainer(Stats, Data);
	}
	Stats->RegisterComponent();
	const UAISenseConfig_Sight* Sight = AI->GetPerceptionComponent()->GetSenseConfig<UAISenseConfig_Sight>();
	if (!TestNotNull(TEXT("Sight config"), Sight)) return false;
	const float NormalSight = Sight->SightRadius;
	const float NormalAngle = Sight->PeripheralVisionAngleDegrees;
	Stats->NotifyShooter(Shooter);
	TestTrue(TEXT("Aware after the shot"), Stats->IsAwarenessSightActive());
	TestEqual(TEXT("Sight widened to Awareness Sight Radius"), Sight->SightRadius, FMath::Max(NormalSight, Data->AwarenessSightRadius));
	TestTrue(TEXT("Sees all around right after the shot"), Stats->IsAllAroundSightActive());
	TestEqual(TEXT("Sight angle 180 (all around)"), Sight->PeripheralVisionAngleDegrees, 180.0f);
	const double ShotTime = World.GetTimeSeconds();
	Stats->UpdateAwareness(ShotTime + Data->AwarenessAllAroundSeconds + 0.1);
	TestFalse(TEXT("All-around sight ends after Awareness All Around Seconds"), Stats->IsAllAroundSightActive());
	TestEqual(TEXT("Sight angle restored"), Sight->PeripheralVisionAngleDegrees, NormalAngle);
	Stats->UpdateAwareness(ShotTime + Data->AwarenessSeconds * 0.5);
	TestTrue(TEXT("Still aware before Awareness Seconds"), Stats->IsAwarenessSightActive());
	Stats->UpdateAwareness(ShotTime + Data->AwarenessSeconds + 0.1);
	TestFalse(TEXT("Back to normal after Awareness Seconds without a target"), Stats->IsAwarenessSightActive());
	TestEqual(TEXT("Sight restored"), Sight->SightRadius, NormalSight);

	// A gunshot: only raiders within Shot Awareness Radius of the impact or the shot path notice it.
	UPDRaiderAwarenessSubsystem* Awareness = World.GetSubsystem<UPDRaiderAwarenessSubsystem>();
	if (!TestNotNull(TEXT("Awareness subsystem"), Awareness)) return false;
	const FVector From = Shooter->GetActorLocation();
	TestEqual(TEXT("A shot far to the side alerts nobody"),
		Awareness->ReceiveShot(*Shooter, From, Raider->GetActorLocation() + FVector(0.0, Data->ShotAwarenessRadius + 500.0, 0.0), 0.0f), 0);
	TestFalse(TEXT("Not aware after a far shot"), Stats->IsAwarenessSightActive());
	TestEqual(TEXT("A shot landing next to the raider alerts it"),
		Awareness->ReceiveShot(*Shooter, From, Raider->GetActorLocation() + FVector(-100.0, Data->ShotAwarenessRadius * 0.5, 0.0), 0.0f), 1);
	TestTrue(TEXT("Aware after a near shot"), Stats->IsAwarenessSightActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderBossTacticTest,
	"PADO.AI.Raider.BossTactic", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderBossTacticTest::RunTest(const FString& Parameters)
{
	// §50 보스 전술 점수: 기본값 기준으로 상황별 선택이 의도대로인지.
	const FPDRaiderBossTactics T;
	using ETactic = EPDRaiderBossTactic;
	FPDRaiderBossTacticInput In;
	In.Distance = 1200.0f;
	In.bFlankSpot = true;
	TestEqual(TEXT("Unseen and not under fire: straight in"), UPDRaiderFlameAbility::ChooseTactic(In, T, ETactic::Direct), ETactic::Direct);
	In.bTargetAimingAtBoss = true;
	TestEqual(TEXT("Aimed at: flank"), UPDRaiderFlameAbility::ChooseTactic(In, T, ETactic::Direct), ETactic::Flank);
	In.bFlankSpot = false;
	TestEqual(TEXT("Aimed at, no flank spot: straight in"), UPDRaiderFlameAbility::ChooseTactic(In, T, ETactic::Direct), ETactic::Direct);
	In.RecentDamage = T.HitReactDamage;
	In.bCoverSpot = true;
	In.HealthRatio = 0.3f;
	TestEqual(TEXT("Under fire, hurt, cover found: cover"), UPDRaiderFlameAbility::ChooseTactic(In, T, ETactic::Direct), ETactic::Cover);
	In.CoverStreak = T.MaxCoverStreak;
	TestNotEqual(TEXT("Cover streak used up: comes out"), UPDRaiderFlameAbility::ChooseTactic(In, T, ETactic::Cover), ETactic::Cover);
	In = FPDRaiderBossTacticInput();
	In.bTargetAimingAtBoss = true;
	In.bTargetReloading = true;
	In.bOpeningReady = true;
	In.bFlankSpot = true;
	TestEqual(TEXT("Target reloading: opening run"), UPDRaiderFlameAbility::ChooseTactic(In, T, ETactic::Flank), ETactic::Opening);
	In.bOpeningReady = false;
	TestEqual(TEXT("Opening run on cooldown: no opening"), UPDRaiderFlameAbility::ChooseTactic(In, T, ETactic::Flank), ETactic::Flank);

	// 피격 기록: 창 안의 피해만, 출처별, 가장 많이 준 플레이어(플레이어가 아니면 제외).
	UPDRaiderStatsComponent* Stats = NewObject<UPDRaiderStatsComponent>();
	AActor* SourceA = NewObject<AActor>();
	Stats->RecordDamage(SourceA, 10.0f, 1.0);
	Stats->RecordDamage(SourceA, 5.0f, 2.5);
	Stats->RecordDamage(nullptr, 7.0f, 2.6);
	TestEqual(TEXT("Damage in the last 1.5 s"), Stats->GetRecentDamage(3.0, 1.5f), 12.0f);
	TestEqual(TEXT("Damage from A in the last 5 s"), Stats->GetRecentDamage(3.0, 5.0f, SourceA), 15.0f);
	float Top = 0.0f;
	TestNull(TEXT("No player attacker"), Stats->GetTopAttacker(3.0, 5.0f, Top));
	return true;
}

#endif
